# Design

## Context

Il progetto parte da zero: la cartella contiene solo la configurazione di OpenSpec. Motivazione e perimetro sono in `proposal.md`, il comportamento richiesto nelle spec (`phone-connection`, `voice-mixing`, `pc-control-panel`, `android-mic-client`).

Vincoli che guidano il design:

- il criterio unico è la latenza: 20–50 ms dalla voce alle casse;
- il PC deve condividere l'uscita con l'app che suona la base (YouTube, Spotify…), quindi la modalità esclusiva di WASAPI è esclusa;
- tecnologie già scelte: C++ con WASAPI e Dear ImGui sul PC; Kotlin più C++ (NDK) con Oboe su Android; trasporto UDP.

## Goals / Non-Goals

**Goals:**

- Pipeline audio senza allocazioni né lock nel percorso in tempo reale, su entrambi i lati.
- Un protocollo piccolo, versionato e documentato, che si possa testare senza telefono.
- Un simulatore di telefono su PC per provare perdite, jitter e deriva in modo riproducibile.

**Non-Goals:**

- Supporto multipiattaforma del PC (solo Windows 11).
- Cifratura o autenticazione forte: il PIN serve a evitare connessioni accidentali sulla LAN.
- Rilevamento automatico del PC (mDNS/broadcast): rimandato a una versione successiva.

## Decisions

### D1. Struttura del repository

```
Karaoke/
  protocol/        PROTOCOL.md + header C++ condiviso (formato pacchetti), usato da PC e NDK
  pc/              app Windows (CMake + vcpkg)
    src/net/       socket UDP, sessioni, PIN/blocco
    src/audio/     jitter buffer, ricampionatore, PLC, RNNoise, mixer, WASAPI
    src/ui/        Dear ImGui (backend Win32 + DirectX 11)
    src/config/    persistenza JSON
    tools/sim/     simulatore di telefono (invia WAV o tono, con perdite/jitter/deriva)
    tests/         unit test (GoogleTest)
  android/         progetto Gradle: app Kotlin + modulo NDK (Oboe)
```

L'header di protocollo condiviso evita che PC e telefono divergano. _Alternativa scartata:_ due implementazioni separate del formato, più facili da disallineare.

### D2. Protocollo UDP

Tutti i pacchetti sono little-endian e hanno un'intestazione comune: magic `"KM"` (2 byte), versione (1), tipo (1).

| Tipo        | Direzione | Contenuto                                                                                                             |
| ----------- | --------- | --------------------------------------------------------------------------------------------------------------------- |
| `HELLO`     | tel → PC  | identificativo (UUID 16 byte), PIN (4 cifre), nome del modello, preset del microfono                                  |
| `WELCOME`   | PC → tel  | conferma, numero di slot                                                                                              |
| `REJECT`    | PC → tel  | motivo: PIN errato / server pieno / bloccato (con secondi rimanenti) / versione non compatibile                       |
| `AUDIO`     | tel → PC  | numero di sequenza (u32), 480 campioni int16 (960 byte)                                                               |
| `KEEPALIVE` | entrambi  | — (il telefono lo invia ogni 500 ms se non sta mandando audio; il PC risponde, così il telefono rileva il PC sparito) |
| `BYE`       | tel → PC  | disconnessione volontaria                                                                                             |

Un pacchetto `AUDIO` pesa circa 970 byte: niente frammentazione IP. Finché la trasmissione è attiva, i pacchetti audio valgono anche come segnale di vita. Il PC associa ogni sessione alla coppia indirizzo:porta del mittente; se un identificativo già collegato arriva da un nuovo indirizzo (cambio di IP dopo la riconnessione), la sessione viene spostata sul nuovo indirizzo.

Il telefono, alla connessione, invia `HELLO` ogni 500 ms fino a 3 s. Senza risposta mostra "PC non raggiungibile…".

### D3. Thread e priorità sul PC

```
[thread rete] --(SPSC ring per telefono)--> [thread audio WASAPI, MMCSS "Pro Audio"] --> uscita
      |                                            ^
      +-- eventi di sessione --> [thread UI ImGui] -+-- parametri atomici (volume, muto, NR)
```

- **Thread rete:** `recvfrom` bloccante. Valida i pacchetti, gestisce le sessioni e scrive i blocchi audio in una coda lock-free (SPSC) per ogni telefono.
- **Thread audio:** WASAPI condiviso, guidato da eventi, registrato in MMCSS come "Pro Audio". A ogni periodo legge da ogni coda, elabora e mixa. Niente allocazioni, lock o I/O.
- **Thread UI:** legge i livelli e lo stato tramite atomici e scrive i parametri tramite atomici. Aggiungere o rimuovere un telefono avviene con slot preallocati (4) e un flag atomico di attivazione.

### D4. Uscita WASAPI condivisa a bassa latenza

- Si usa `IAudioClient3::InitializeSharedAudioStream` con il periodo minimo supportato dal driver (tipicamente 10 ms, a volte meno). Se `IAudioClient3` non è disponibile o fallisce, si ripiega su `IAudioClient` condiviso standard.
- Il mixer lavora sempre a 48 kHz mono float. Se il formato di mix del dispositivo è diverso (es. 44,1 kHz o stereo), un unico ricampionatore/convertitore in uscita adatta il segnale; il mono viene duplicato su tutti i canali.
- Il cambio di dispositivo (scelta dell'utente o scollegamento) usa `IMMNotificationClient`: si ricrea il client audio sul nuovo dispositivo senza toccare le sessioni di rete. Se il dispositivo scelto sparisce, si passa all'uscita predefinita (`eConsole`).

_Alternativa scartata:_ modalità esclusiva. Ha latenza minore, ma zittirebbe l'app che suona la base.

### D5. Buffer di compensazione e deriva del clock

- Per ogni telefono: una coda di blocchi da 10 ms più un buffer di campioni a monte del ricampionatore. Obiettivo di riempimento iniziale di **15 ms**, da regolare nei test.
- **Avvio:** la riproduzione di un telefono parte solo quando il buffer raggiunge l'obiettivo (pre-roll).
- **Deriva:** il livello di riempimento, filtrato con una media mobile su circa 1 s, guida un controllore PI. Il controllore regola il rapporto del ricampionatore (speexdsp resampler, qualità bassa o media) entro ±1000 ppm. Correzioni così piccole sono inudibili.
- **Salvaguardia:** se il riempimento supera 3 volte l'obiettivo (es. dopo un blocco della rete), si scarta l'eccesso con una breve dissolvenza, invece di accumulare ritardo.

_Alternative scartate:_ scartare o duplicare singoli campioni (micro-artefatti); svuotare il buffer a soglia (salti udibili).

### D6. Mascheramento delle perdite (PLC)

Con il numero di sequenza il PC distingue i pacchetti mancanti, duplicati e tardivi. Se al momento di leggere manca il blocco atteso:

1. ripete l'ultimo blocco con guadagno 0,5;
2. dal secondo blocco mancante consecutivo sfuma a 0 entro 10 ms;
3. resta in silenzio fino al pacchetto successivo, poi rientra con una dissolvenza di 5 ms.

I pacchetti tardivi (sequenza già superata) vengono scartati.

### D7. Ordine dell'elaborazione per telefono

```
coda -> PLC -> ricampionatore (deriva) -> RNNoise (opz.) -> volume/muto -> misura livello -> mix
```

- RNNoise lavora a blocchi da 480 campioni a 48 kHz: coincide con il pacchetto. Il ricampionatore però non produce blocchi esatti, quindi un piccolo accumulatore riallinea a 480 campioni. Il ritardo aggiunto quando RNNoise è attivo (circa 10 ms) è accettato dalle spec.
- Ogni telefono ha un'istanza RNNoise sempre allocata. L'interruttore cambia solo un flag atomico; al passaggio c'è una dissolvenza incrociata di 10 ms per evitare click.
- Il livello del vu-meter è il picco del blocco dopo il volume, in dBFS. Soglie: verde < −12 dBFS, giallo < −3 dBFS, rosso oltre.

### D8. Rete, PIN e blocco sul PC

- IP mostrato: scheda attiva con gateway IPv4 predefinito, trovata con `GetAdaptersAddresses`, escludendo VPN, loopback e adattatori virtuali.
- Rete "Pubblica": rilevata tramite `INetworkListManager` (categoria della rete connessa).
- Il blocco dopo 5 PIN errati è una mappa identificativo → (tentativi, scadenza) tenuta in memoria e non salvata. Il contatore si azzera dopo una connessione riuscita o allo scadere del blocco.
- **PIN iniziale:** generato a caso alla prima esecuzione, poi fisso finché l'utente non lo cambia. Il documento originale parla di "PIN fisso": la generazione casuale riguarda solo il valore iniziale.

### D9. Persistenza sul PC

File JSON in `%APPDATA%\KaraokeMic\settings.json` (libreria nlohmann/json), con scrittura atomica: file temporaneo, poi rinomina. Contiene porta, PIN, ID del dispositivo di uscita e una mappa identificativo telefono → {nome, volume, muto, riduzione rumore}. Si salva a ogni modifica, al massimo una volta al secondo, e alla chiusura.

### D10. App Android

- **UI in Kotlin** (una sola Activity, View classiche o Compose).
- **Cattura:** con Oboe, in un `ForegroundService` di tipo `microphone`, obbligatorio da Android 14 per usare il microfono in background.
  - Flusso Oboe: `PerformanceMode::LowLatency`, `SharingMode::Exclusive` con ripiego su `Shared`, 48 kHz, mono, int16.
  - Preset in ordine di tentativo: `Unprocessed` (se `AudioManager.PROPERTY_SUPPORT_AUDIO_SOURCE_UNPROCESSED` è vero), poi `VoicePerformance`, poi `Generic`. Il preset effettivo viene inviato nell'`HELLO`.
- **Invio:**
  - la callback Oboe accumula i campioni in una coda lock-free;
  - un thread nativo ad alta priorità preleva blocchi da 480 campioni e li invia con un socket UDP non bloccante;
  - nella callback audio non si fanno chiamate di sistema.
- **Wi-Fi:** `WifiLock` in modalità `WIFI_MODE_FULL_LOW_LATENCY` (API 29+), acquisito alla connessione e rilasciato alla disconnessione.
- **Riconnessione:** in caso di timeout o di errore del socket, nuovo `HELLO` ogni secondo finché l'utente non preme "Disconnetti". Si ascolta anche `ConnectivityManager` per ritentare appena torna il Wi-Fi.
- **Persistenza:** `SharedPreferences` per UUID, IP, porta e PIN. L'UUID viene generato al primo avvio.

### D11. Strategia di test

- **Unit test PC (GoogleTest):** parsing e validazione dei pacchetti, sessioni (PIN, blocco, limite di 4, timeout con orologio iniettabile), PLC, mixer, controllore della deriva (segnale sintetico con clock sbilanciato di ±200 ppm, verifica che il riempimento converga).
- **Simulatore `tools/sim`:** invia audio come un telefono, con percentuali configurabili di perdita, jitter e deriva. Serve per i test di integrazione e per provare il PC senza telefono.
- **Test manuali con telefono:** misura della latenza col battito di mani (registrazione contemporanea di telefono e uscita), sessione di 60 minuti per la deriva, prova con schermo spento.

## Risks / Trade-offs

- [Il periodo WASAPI condiviso minimo dipende dal driver: alcuni ne supportano solo 10 ms] → Accettato: rientra nel budget. Il periodo effettivo va mostrato nei log per la diagnosi.
- [Latenza di cattura alta sui telefoni economici (30–50 ms)] → Non risolvibile lato software. Il preset in uso è visibile sul PC per capire le differenze tra telefoni.
- [Jitter del Wi-Fi superiore ai 15 ms del buffer in reti congestionate] → La PLC copre le perdite brevi. L'obiettivo del buffer è una costante interna, regolabile nei test; un buffer adattivo può arrivare in una versione successiva.
- [RNNoise è addestrato sul parlato e può degradare il canto] → Spento di default, attivabile per telefono.
- [Router con isolamento dei client (reti ospiti)] → Non rilevabile in modo certo: il telefono mostra un messaggio che lo indica tra le cause possibili.
- [Firewall: il prompt di Windows compare solo al primo `bind`; se l'utente nega, la porta resta chiusa] → Avviso di rete "Pubblica" e indicazione nel messaggio del telefono. Un'eventuale regola firewall automatica (che richiede i privilegi di amministratore) è rimandata.
- [Nessuna protezione dalla saturazione del mix] → Scelta voluta dalle spec. Il vu-meter rosso aiuta a regolare a mano.
- [Larsen con telefono vicino alle casse] → Fuori dallo scopo, gestito da chi usa l'app.

## Open Questions

- Valore ottimale dell'obiettivo di riempimento del buffer (15 ms iniziali): da tarare nei test reali. Non cambia spec né task.
- Scelta tra Compose e View classiche per l'unica schermata Android: indifferente ai fini del comportamento.
