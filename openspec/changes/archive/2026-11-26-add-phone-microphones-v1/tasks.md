# Tasks

## 1. Struttura del progetto

- [x] 1.1 Creare la struttura `protocol/`, `pc/`, `android/` (design D1) e un `README.md` con i prerequisiti di build (Visual Studio 2022, CMake, vcpkg, Android Studio con NDK); verificare che le cartelle esistano
- [x] 1.2 Configurare `pc/` con CMake e vcpkg (dear-imgui, speexdsp, rnnoise, nlohmann-json, gtest); verificare che un eseguibile vuoto e un test vuoto compilino ed eseguano
- [x] 1.3 Creare il progetto Android (minSdk 29) con modulo NDK e dipendenza Oboe; verificare che `./gradlew assembleDebug` produca un APK installabile

## 2. Protocollo condiviso

- [x] 2.1 Scrivere `protocol/PROTOCOL.md` con intestazione, tipi `HELLO`/`WELCOME`/`REJECT`/`AUDIO`/`KEEPALIVE`/`BYE` e tempistiche (design D2); verificare che copra tutti i messaggi di errore della spec `phone-connection`
- [x] 2.2 Implementare `protocol/` come header C++ con serializzazione e parsing (little-endian, controllo di magic, versione e lunghezza); verificare con unit test di andata e ritorno e di rifiuto dei pacchetti malformati
- [x] 2.3 Includere l'header di protocollo sia nel target PC sia nel modulo NDK; verificare che entrambe le build compilino

## 3. PC – rete e sessioni

- [x] 3.1 Implementare il socket UDP su porta configurabile, in un thread dedicato, con errore riportato se la porta è occupata; verificare con un test che apre due socket sulla stessa porta
- [x] 3.2 Implementare il gestore delle sessioni: PIN, limite di 4, `WELCOME`/`REJECT`, `BYE`, spostamento della sessione su un nuovo indirizzo per lo stesso identificativo; verificare con unit test per ogni scenario di `phone-connection` (PIN errato, server pieno, telefono noto)
- [x] 3.3 Implementare il blocco dopo 5 PIN errati per identificativo, per 5 minuti, con orologio iniettabile; verificare con unit test di blocco, altri telefoni non coinvolti e scadenza
- [x] 3.4 Implementare il timeout di 3 s e la risposta ai `KEEPALIVE`; verificare con unit test (orologio iniettabile) per "telefono sparito" e "breve calo"
- [x] 3.5 Implementare lo scarto dei pacchetti duplicati o tardivi tramite numero di sequenza e la scrittura nella coda SPSC per telefono; verificare con unit test su sequenze fuori ordine

## 4. PC – elaborazione audio

- [x] 4.1 Implementare la coda SPSC lock-free per blocchi da 480 campioni e il pre-roll a 15 ms; verificare con un test concorrente produttore/consumatore senza perdite né corruzioni
- [x] 4.2 Implementare il PLC (ripetizione a 0,5, sfumatura, rientro con dissolvenza di 5 ms, design D6); verificare con unit test sulla forma d'onda (nessun salto superiore a una soglia ai bordi)
- [x] 4.3 Implementare il ricampionatore adattivo con speexdsp e il controllore PI sul riempimento (design D5), compresa la salvaguardia contro l'eccesso; verificare con un test sintetico a ±200 ppm in cui il riempimento converge entro ±2 ms dall'obiettivo in 60 s simulati
- [x] 4.4 Integrare RNNoise per telefono con l'accumulatore da 480 campioni e la dissolvenza incrociata all'attivazione (design D7), spento di default; verificare con un test che attiva e disattiva durante il flusso senza discontinuità
- [x] 4.5 Implementare volume, muto, misura del picco in dBFS con soglie verde/giallo/rosso e il mixer a 48 kHz float; verificare con unit test (muto escluso dal mix, somma corretta, soglie del vu-meter)

## 5. PC – uscita WASAPI

- [x] 5.1 Implementare l'uscita WASAPI condivisa guidata da eventi con `IAudioClient3` e ripiego su `IAudioClient`, thread registrato in MMCSS "Pro Audio", periodo effettivo nel log; verificare con un tono di prova udibile mentre un'altra app suona sulla stessa uscita
- [x] 5.2 Implementare la conversione dal mix a 48 kHz mono al formato del dispositivo (frequenza e canali); verificare su un dispositivo a 44,1 kHz o stereo che il tono abbia l'altezza corretta
- [x] 5.3 Implementare l'elenco dei dispositivi, il cambio al volo e `IMMNotificationClient` con ripiego sull'uscita predefinita; verificare scollegando delle cuffie USB durante la riproduzione

## 6. PC – finestra di controllo e impostazioni

- [x] 6.1 Creare la finestra Win32 + DirectX 11 + Dear ImGui in italiano, che con la X chiude tutto e libera la porta; verificare che dopo la chiusura la porta sia riutilizzabile
- [x] 6.2 Implementare il rilevamento dell'IP principale (scheda con gateway, escluse VPN e adattatori virtuali) e l'avviso di rete "Pubblica"; verificare con una VPN attiva e cambiando il profilo di rete di Windows
- [x] 6.3 Implementare i campi porta e PIN (PIN casuale al primo avvio, validazione a 4 cifre) e il menu delle uscite; verificare che il cambio di porta riavvii l'ascolto e il cambio di PIN non disconnetta i telefoni collegati
- [x] 6.4 Implementare la lista dei telefoni: nome rinominabile, volume, muto, vu-meter, interruttore della riduzione rumore, preset del microfono; verificare con il simulatore (task 7.1) collegando 4 istanze
- [x] 6.5 Implementare la persistenza JSON in `%APPDATA%\KaraokeMic\settings.json` con scrittura atomica e salvataggio limitato a uno al secondo (design D9); verificare con un unit test di andata e ritorno e riavviando l'app (impostazioni e telefono noto ripristinati, uscita mancante → predefinita)

## 7. Simulatore di telefono e integrazione PC

- [x] 7.1 Realizzare `pc/tools/sim`, che si collega come un telefono e invia un WAV o un tono con perdita, jitter e deriva configurabili; verificare che il PC lo accetti e riproduca l'audio
- [x] 7.2 Eseguire con il simulatore gli scenari di `phone-connection` (quinto telefono, PIN errato e blocco, timeout, `BYE`) e verificare i comportamenti attesi nella finestra del PC
- [x] 7.3 Eseguire con il simulatore il 5% di perdite, 10 ms di jitter e 200 ppm di deriva per 10 minuti; verificare che non ci siano click udibili né crescita del ritardo, controllando il riempimento del buffer nel log

## 8. App Android

- [x] 8.1 Implementare la schermata unica in italiano (IP, Porta precompilata 47820, PIN, Connetti/Disconnetti, stato) con validazione dei campi; verificare che i dati non validi vengano segnalati senza tentare la connessione
- [x] 8.2 Implementare la generazione dell'UUID al primo avvio e il salvataggio di IP, porta e PIN solo dopo una connessione riuscita (SharedPreferences); verificare chiudendo e riaprendo l'app dopo un tentativo riuscito e dopo uno fallito
- [x] 8.3 Implementare la richiesta del permesso del microfono e delle notifiche, con messaggio se negato; verificare negando il permesso
- [x] 8.4 Implementare la cattura Oboe nativa (bassa latenza, 48 kHz, mono, int16) con ripiego dei preset Unprocessed → VoicePerformance → Generic; verificare nel log il preset scelto su almeno un telefono
- [x] 8.5 Implementare il thread nativo di invio (coda lock-free dalla callback, blocchi da 480 campioni numerati, socket non bloccante) e l'aggancio `HELLO`/`WELCOME`/`REJECT` con i messaggi di stato; verificare la connessione al PC reale e ogni messaggio di errore (PIN errato, server pieno, bloccato, PC non raggiungibile)
- [x] 8.6 Spostare cattura e invio in un `ForegroundService` di tipo `microphone` con notifica fissa; verificare che l'audio continui a schermo spento per 5 minuti
- [x] 8.7 Implementare `KEEPALIVE`, rilevamento del PC sparito, riconnessione automatica (anche con `ConnectivityManager`) e `BYE` su "Disconnetti"; verificare spegnendo e riaccendendo il Wi-Fi del telefono
- [x] 8.8 Acquisire il `WifiLock` a bassa latenza alla connessione e rilasciarlo alla disconnessione; verificare nel log l'acquisizione e il rilascio

## 9. Verifica di sistema

- [x] 9.1 Collegare 4 telefoni reali, cantare con una base suonata da YouTube sulla stessa uscita e verificare che voci e musica si sentano insieme, con muto e volume che agiscono sul singolo telefono
- [x] 9.2 Misurare la latenza con il battito di mani su almeno un telefono di fascia media (riduzione rumore spenta); verificare che sia al massimo 50 ms e annotare i risultati nel `README.md`
- [x] 9.3 Eseguire una sessione di 60 minuti con un telefono; verificare che il ritardo finale non superi di più di 10 ms quello iniziale
- [x] 9.4 Verificare il primo avvio su un PC pulito: comparsa del prompt del firewall, PIN casuale, uscita predefinita; documentare nel `README.md` cosa fare se i telefoni non si collegano

## Workflow follow-up

- Archiviare la change con `/opsx:archive` dopo la verifica di sistema.
- Tarare l'obiettivo del buffer (15 ms) in base ai risultati di 9.2 e 9.3 e annotarlo nel design se cambia.
