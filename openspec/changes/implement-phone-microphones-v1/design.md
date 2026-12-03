# Design

## Context

Per la motivazione vedi `proposal.md` (Why). I requisiti sono quelli di `openspec/specs/` (`phone-connection`, `voice-mixing`, `pc-control-panel`, `android-mic-client`) e restano invariati.

Stato attuale del repository:

- c'è solo l'infrastruttura degli strumenti: husky (`pre-commit` → lint-staged, `commit-msg` → commitlint), ESLint, Prettier, i template in `.github/`, `CONTRIBUTING.md` e OpenSpec;
- non esiste codice di prodotto;
- `package.json` è di tipo `commonjs` e dipende da `express`, che non serve;
- `eslint.config.js` e `commitlint.config.js` sono scritti in ESM, quindi oggi non si caricano: ESLint fallisce e l'hook `commit-msg` blocca ogni commit;
- `.nvmrc`, `.gitignore` e `.gitattributes` sono già stati corretti a mano, ma `.gitignore` ha ancora fine riga CRLF e spazi finali e non esclude le cartelle di build, e `.gitattributes` contiene solo `* text=auto eol=lf`.

Il design tecnico del prodotto è già stato fatto nella change archiviata (`openspec/changes/archive/2026-11-26-add-phone-microphones-v1/design.md`). Questa change lo **adotta senza modifiche**. Di seguito sono riassunte solo le decisioni che servono per orientarsi, più quelle nuove sull'organizzazione del repository e sull'ordine di lavoro.

## Goals / Non-Goals

**Goals:**

- Arrivare a una v1 funzionante che soddisfi tutte le spec, con test automatici dove la logica lo permette: protocollo, sessioni, PLC, deriva, mixer, persistenza.
- Rendere l'app PC verificabile senza telefono, tramite il simulatore, prima di scrivere l'app Android.
- Mantenere gli strumenti JS alla radice solo per l'igiene del repository: commit, formattazione di Markdown, JSON e YAML.

**Non-Goals:**

- Riscrivere o modificare le decisioni D1–D11 del design archiviato.
- Una pipeline CI su GitHub Actions: utile, ma non richiesta dalle spec. Può arrivare in una change successiva.
- Pacchetti di installazione (MSI, Play Store). La v1 si distribuisce come eseguibile e APK di debug/release firmato a mano.

## Decisions

### Decisioni adottate dal design archiviato (riepilogo)

| ID  | Decisione                                                                                                                                                                                             |
| --- | ----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| D1  | Repository con `protocol/`, `pc/` (CMake + vcpkg; `src/net`, `src/audio`, `src/ui`, `src/config`, `tools/sim`, `tests`) e `android/` (Gradle, Kotlin + NDK)                                           |
| D2  | Protocollo UDP little-endian con intestazione `"KM"`, versione e tipo; messaggi `HELLO`, `WELCOME`, `REJECT`, `AUDIO` (seq u32 + 480 × int16), `KEEPALIVE`, `BYE`                                     |
| D3  | Tre thread sul PC: rete, audio (MMCSS "Pro Audio", senza allocazioni né lock) e UI; code SPSC e 4 slot preallocati                                                                                    |
| D4  | WASAPI in modalità condivisa con `IAudioClient3` e ripiego su `IAudioClient`; mix a 48 kHz mono float convertito al formato del dispositivo; `IMMNotificationClient` per cambio e ripiego dell'uscita |
| D5  | Pre-roll di 15 ms e controllore PI sul riempimento, che guida il ricampionatore speexdsp entro ±1000 ppm; scarto dell'eccesso oltre 3 volte l'obiettivo                                               |
| D6  | PLC: ripetizione a 0,5, sfumatura entro 10 ms, rientro con dissolvenza di 5 ms                                                                                                                        |
| D7  | Catena: coda → PLC → ricampionatore → RNNoise (opzionale, dissolvenza incrociata di 10 ms) → volume/muto → picco in dBFS → mix                                                                        |
| D8  | IP preso dalla scheda con gateway predefinito; rete "Pubblica" rilevata con `INetworkListManager`; blocco PIN tenuto in memoria                                                                       |
| D9  | Impostazioni in `%APPDATA%\KaraokeMic\settings.json` (nlohmann/json), scrittura atomica, al massimo un salvataggio al secondo                                                                         |
| D10 | Android: Oboe dentro un `ForegroundService` di tipo `microphone`; preset Unprocessed → VoicePerformance → Generic; `WifiLock` a bassa latenza; `SharedPreferences`                                    |
| D11 | Test: GoogleTest con orologio iniettabile, simulatore con perdite/jitter/deriva, prove manuali di latenza e di durata                                                                                 |

I dettagli e le alternative scartate sono nel design archiviato e non si ripetono qui.

Due precisazioni su D2, emerse scrivendo `protocol/PROTOCOL.md`:

- il PC manda `KEEPALIVE` a ogni telefono ogni 500 ms, sempre, invece di rispondere solo ai `KEEPALIVE` del telefono: così il telefono si accorge che il PC è sparito anche mentre trasmette audio;
- `REJECT` ha un motivo in più, "sessione non attiva", inviato a chi manda `AUDIO` o `KEEPALIVE` senza una sessione: il telefono rimanda subito `HELLO` invece di aspettare il proprio timeout.

### N6. Buffer e deriva: precisazioni emerse nell'implementazione (D5)

- **Riempimento continuo.** Misurato solo a pacchetti interi, il riempimento non vede una deriva di 200 ppm per ~50 s e poi la vede tutta insieme, come un pacchetto in più o in meno. Il thread di rete marca ogni pacchetto con l'istante di arrivo; il thread audio somma ai campioni in coda il tempo trascorso dall'ultimo arrivo (al massimo un pacchetto). Il controllore PI lavora su questa misura.
- **Obiettivo di 25 ms, misurato prima di consumare il blocco.** Corrisponde ai ~15 ms di attesa media del design: si tolgono il blocco in consumo (10 ms) e il mezzo pacchetto medio non ancora arrivato. Restano ~5 ms di margine sul jitter. Con un obiettivo di 15 ms misurato così, a certe fasi di arrivo la coda si svuoterebbe anche senza jitter. Il pre-roll aspetta lo stesso obiettivo sulla stessa misura continua (2–3 pacchetti): aspettando 3 pacchetti interi si partiva ~10 ms sopra, e il controllore, a 1000 ppm al massimo, impiegava ~10 s a smaltirli.
- **Coda vuota ≠ pacchetto perso.** Con la coda vuota si maschera un blocco ma non si avanza nella sequenza: se il telefono è solo in ritardo, il pacchetto viene suonato appena arriva. Un buco di sequenza successivo tiene conto dei blocchi già mascherati.
- **Guadagni del PI** (`pc/src/audio/drift_controller.hpp`): Kp = 8 ppm/campione, Ki = 0,013 ppm/campione per blocco, media mobile su ~200 ms, anti-windup. Nei test una deriva di ±200 ppm è assorbita in circa 30 s, con riempimento stabile entro ±0,1 ms e nessun blocco mascherato.
- **Blocchi fissi da 10 ms.** Ogni canale produce blocchi da 480 campioni anche quando RNNoise è spento: RNNoise gira sempre (pronto per la dissolvenza incrociata) e la catena resta unica. Se il periodo del dispositivo non è 10 ms, l'adattatore di uscita aggiunge al massimo un blocco di ritardo.

### N7. Uscita WASAPI: precisazioni emerse nell'implementazione (D4)

- **Riempimento del buffer del dispositivo: due periodi**, non tutto il buffer. Con il ripiego su `IAudioClient` il buffer può essere molto più grande del periodo, e riempirlo tutto aggiungerebbe ritardo senza motivo.
- **Conversione** (`pc/src/output/format_converter`): frequenza con speexdsp (qualità 5, rapporto fisso), mono copiato su tutti i canali, campioni float32, int16, int24 o int32 (con saturazione per gli interi). La deriva tra telefoni e dispositivo resta compito dei canali (N6), che misurano il riempimento rispetto a quando il dispositivo chiede il mix.
- **Cambio e ripiego** (`pc/src/output/output_manager`): le notifiche di Windows alzano solo un flag, letto dal thread dell'interfaccia. Uscita scelta sparita, o errore del dispositivo durante la riproduzione → si riapre la scelta o, se non c'è più, la predefinita, che diventa la scelta. Se non si apre niente, si riprova ogni 2 s. Il cambio ferma e riapre solo il thread di uscita: rete e sessioni non sono toccate.
- **Simulatore: ritmo con timer ad alta risoluzione.** Le attese di Winsock durano un tick di Windows (~15,6 ms) anche con timeout di 1 ms: il simulatore inviava a coppie, con un jitter di ~15 ms non richiesto e blocchi mascherati che non dipendevano dalla catena. Ora invia ogni 10 ms come un telefono vero.
- **Prima misura su un'uscita reale** (cuffie Bluetooth, `IAudioClient3` con periodo minimo di 10 ms): con un telefono simulato senza disturbi il buffer si assesta in ~8 s a 24,5 ms, con deriva entro ±60 ppm e nessun blocco mascherato. La prova di durata con disturbi è il compito 8.6.

### N8. Finestra, impostazioni e app Android: precisazioni emerse nell'implementazione

- **Logica separata dalla grafica.** `PhoneRoster` (righe dei telefoni, impostazioni per UUID,
  controlli del mixer), `SettingsStore` e la scelta della scheda di rete sono senza ImGui e hanno
  unit test; `ui/app.cpp` disegna soltanto. Nome del telefono salvato vuoto = segue il nome del
  modello mandato dal telefono.
- **Impostazioni robuste.** Un `settings.json` rovinato o modificato a mano con tipi sbagliati non
  blocca l'avvio: i campi non validi tornano ai valori predefiniti, un file illeggibile vale come
  primo avvio (PIN casuale).
- **IP principale.** Schede attive, con gateway, Ethernet o Wi-Fi, il cui nome non indica una
  scheda virtuale o una VPN; a parità vince la metrica IPv4 più bassa. La rete "Pubblica" si legge
  da `INetworkListManager` per la scheda scelta. Entrambi si ricontrollano ogni 3 s.
- **Log.** `%LOCALAPPDATA%\KaraokeMic\karaoke.log` (un solo file precedente oltre 2 MB), con una
  riga di statistiche per telefono ogni 5 s (buffer, deriva, blocchi mascherati e scartati).
- **Una sola istanza** dell'app PC: una seconda troverebbe comunque la porta occupata.
- **Lato telefono del protocollo condiviso.** `protocol/include/karaoke/client_session.hpp`
  (header-only, orologio e invio iniettati) è usato dal modulo NDK ed è testato sul PC, anche
  contro il vero `SessionManager`. Il telefono manda `KEEPALIVE` solo se non manda audio da 500 ms.
- **Socket del telefono legato al Wi-Fi** (`android_setsocknetwork`): se il Wi-Fi non ha Internet
  Android preferirebbe la rete mobile, da cui il PC non è raggiungibile. Al ritorno del Wi-Fi
  (`ConnectivityManager`) il socket si riapre sulla nuova rete e si rimanda subito `HELLO`.
- **Schermo spento.** Oltre al `WifiLock` a bassa latenza, il servizio tiene un `PARTIAL_WAKE_LOCK`
  per tutta la connessione (con un limite di sicurezza di 6 ore), così il thread di invio non viene
  sospeso. Pacchetti audio marcati DSCP EF (priorità "voce" del Wi-Fi).
- **Preset.** Si parte da Unprocessed solo se il telefono dichiara
  `PROPERTY_SUPPORT_AUDIO_SOURCE_UNPROCESSED`; altrimenti da VoicePerformance. Se l'apertura
  fallisce si scende al preset successivo; il preset effettivo va al PC nell'`HELLO`.

### N1. Strumenti JS alla radice: solo igiene del repository

Il `package.json` alla radice resta, ma solo per husky, commitlint, Prettier ed ESLint (quest'ultimo per i file di configurazione JS). Si rimuove `express` e si toglie lo script `test` fittizio. Si imposta `"type": "module"`, così `eslint.config.js` e `commitlint.config.js` in ESM tornano a caricarsi.

_Alternative scartate:_

- Rinominare i file in `.mjs`: funziona, ma due nomi fuori dallo standard per un repository che non ha altro JS.
- Eliminare del tutto gli strumenti Node: si perderebbero gli hook di commit già in uso e documentati in `CONTRIBUTING.md`.

### N2. Formattazione e lint per linguaggio

| Linguaggio                                   | Strumento                                       | Hook pre-commit                                                          |
| -------------------------------------------- | ----------------------------------------------- | ------------------------------------------------------------------------ |
| Markdown, JSON, YAML                         | Prettier (già presente)                         | sì                                                                       |
| JS (config)                                  | ESLint + Prettier (già presenti)                | sì                                                                       |
| C/C++ (`protocol/`, `pc/`, `android/**/cpp`) | `clang-format` con `.clang-format` alla radice  | sì, solo se `clang-format` è nel PATH, altrimenti si salta con un avviso |
| Kotlin                                       | ktlint tramite Gradle (`./gradlew ktlintCheck`) | no: troppo lento per un hook, si lancia prima della PR                   |

`.prettierignore` esclude le cartelle generate: `pc/build/`, `pc/vcpkg_installed/`, `android/**/build/`, `android/.gradle/`. `.gitignore` le esclude dal repository.

_Alternativa scartata:_ lanciare ktlint nell'hook. Avviare Gradle a ogni commit costa decine di secondi.

### N3. Ordine di implementazione: prima PC e simulatore

L'ordine è: protocollo → logica PC testabile (rete, sessioni, audio) → simulatore → uscita WASAPI e finestra → app Android → verifica di sistema.

La logica difficile (deriva, PLC, sessioni) si verifica con unit test e con il simulatore prima che entri in gioco un telefono reale. Quando si arriva all'app Android, il PC è già un riferimento affidabile e ogni problema si può attribuire al lato Android.

_Alternativa scartata:_ sviluppare PC e Android in parallelo. Con un solo sviluppatore raddoppia le variabili da indagare quando qualcosa non funziona.

### N4. Versioni e riproducibilità della build

- **PC:** C++20 con MSVC (Visual Studio 2022), vcpkg in modalità manifest (`pc/vcpkg.json`) con `builtin-baseline` fissato, così le dipendenze restano ferme nel tempo. Triplet `x64-windows-static-md` (un solo eseguibile, senza DLL da distribuire). Preset CMake (`CMakePresets.json`) per `debug` e `release`, con il generatore di Visual Studio, così la build funziona anche fuori dal prompt degli sviluppatori.
- **RNNoise dai sorgenti:** la porta vcpkg di RNNoise non supporta Windows e la build forzata fallisce. `pc/cmake/rnnoise.cmake` scarica con FetchContent il tarball di rilascio 0.2 (hash SHA-256 fissato, pesi del modello inclusi) e lo compila con un target CMake nostro. Con MSVC si definisce `__SSE2__`, che MSVC non definisce su x64: senza, RNNoise ripiega su un percorso generico che include un header assente dal tarball.
- **Android:** Gradle wrapper nel repository, versioni in `gradle/libs.versions.toml`, `minSdk 29` (Android 10, come da spec), `targetSdk 35` (ultima piattaforma installata). Oboe come dipendenza Maven (prefab), non come sottomodulo. Il motore di ktlint è fissato a una versione esplicita, perché quella predefinita del plugin Gradle non analizza i sorgenti con Kotlin 2.x.
- **Header di protocollo:** incluso dal modulo NDK con un percorso relativo dal `CMakeLists.txt` nativo (`../../../../../protocol/include`). Nessuna copia del file.

_Alternative scartate:_

- Oboe come sottomodulo git. Complica il clone e gli aggiornamenti senza vantaggi rispetto a prefab.
- Denoiser di speexdsp al posto di RNNoise: già disponibile su Windows, ma di qualità inferiore. Scartato su decisione dell'utente.

### N5. Stato della change archiviata

La change archiviata non si modifica: l'archivio è storico. Il `README.md` e questa change chiariscono che l'implementazione parte da qui. Alla chiusura di questa change, `/opsx:archive` non tocca le spec, perché non contiene delta.

## Risks / Trade-offs

- [Il lavoro è ampio (due app, un protocollo, una pipeline audio in tempo reale) in una sola change] → I task sono divisi in fasi con verifiche indipendenti; ogni fase si può chiudere con un commit o una PR separata. La change si archivia solo alla fine.
- [`clang-format` può mancare sul PC di chi contribuisce] → L'hook lo salta con un avviso invece di bloccare il commit; `CONTRIBUTING.md` indica come installarlo (incluso in Visual Studio 2022).
- [Il repository sta in una cartella sincronizzata da OneDrive, che blocca le cartelle di build di Gradle durante la sincronizzazione (`Unable to delete directory`)] → Fermare il daemon (`gradlew --stop`) e cancellare `app/build`; `CONTRIBUTING.md` lo documenta e consiglia di clonare il repository fuori da OneDrive.
- [Le parti WASAPI, finestra e Android si possono verificare solo a mano] → Il simulatore copre rete e audio; le verifiche manuali sono scritte nei task con un criterio osservabile.
- [Rischi tecnici del prodotto (periodo WASAPI minimo, latenza dei telefoni economici, jitter, RNNoise sul canto, isolamento dei client, firewall)] → Invariati rispetto al design archiviato, con le stesse mitigazioni.

## Migration Plan

Non ci sono utenti né dati esistenti. L'unica migrazione riguarda il repository:

1. completare la correzione degli strumenti (`package.json`, `.gitignore`, `.gitattributes`) in un commit dedicato;
2. dopo `.gitattributes`, rinormalizzare i fine riga con `git add --renormalize .` in un commit separato, per non mescolare le modifiche reali con quelle di soli fine riga.

## Open Questions

- Obiettivo di riempimento del buffer (15 ms): da tarare con il simulatore e poi con i telefoni reali. Non cambia spec né task.
- Compose o View classiche per la schermata Android: indifferente ai fini delle spec. Si sceglie all'inizio del gruppo di task Android.
