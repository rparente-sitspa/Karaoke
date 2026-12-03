# Tasks

## 1. Strumenti del repository

- [x] 1.1 Togliere `express` e lo script `test` fittizio da `package.json` e impostare `"type": "module"` (design N1); verificare che `npx eslint .` termini senza errori e che `echo "fix: prova" | npx --no -- commitlint` passi
- [x] 1.2 Aggiungere a `.nvmrc` l'a capo finale, togliere da `.gitignore` gli spazi finali e i CRLF e aggiungere le cartelle generate (`pc/build/`, `pc/vcpkg_installed/`, `android/**/build/`, `android/.gradle/`, `*.apk`); verificare con `nvm use` e con `git status` dopo aver creato una cartella `pc/build/` di prova
- [x] 1.3 Completare `.gitattributes` (oltre a `* text=auto eol=lf`, `*.bat`/`*.cmd` in CRLF e i binari `*.wav`, `*.png`, `*.jar` come `binary`) e rinormalizzare i fine riga in un commit separato (design, Migration Plan); verificare che `git ls-files --eol` mostri `i/lf` per i file di testo
- [x] 1.4 Aggiungere `.clang-format` alla radice, estendere `.prettierignore` alle cartelle generate e aggiungere a lint-staged `clang-format -i` per `*.{h,hpp,cpp}`, saltato con avviso se `clang-format` manca (design N2); verificare con un commit di prova su un file C++ formattato male

## 2. Struttura e build vuote

- [x] 2.1 Creare `protocol/`, `pc/` (con `src/net`, `src/audio`, `src/ui`, `src/config`, `tools/sim`, `tests`) e `android/` (design D1); verificare che le cartelle esistano
- [x] 2.2 Configurare `pc/` con CMake, `CMakePresets.json` (`debug`, `release`) e `vcpkg.json` con `builtin-baseline` fissato (dear-imgui con backend win32/dx11, speexdsp, rnnoise, nlohmann-json, gtest), C++20 (design N4); verificare che `cmake --preset debug` e la build producano un eseguibile vuoto e che `ctest` esegua un test vuoto
- [x] 2.3 Creare il progetto Android con Gradle wrapper, `gradle/libs.versions.toml`, minSdk 29, modulo NDK con Oboe via prefab e ktlint (design N4); verificare che `./gradlew assembleDebug` produca un APK e che `./gradlew ktlintCheck` passi
- [x] 2.4 Riscrivere `README.md` (oggi descrive un convertitore di unità) con descrizione del prodotto, prerequisiti di build (Visual Studio 2022, CMake, vcpkg, Android Studio con NDK) e comandi di build di PC e Android; aggiornare `CONTRIBUTING.md` e la checklist di `.github/pull_request_template.md` (`npm test` non esiste più; comandi di test per PC e Android; installazione di `clang-format`); verificare eseguendo i comandi documentati su un clone pulito

## 3. Protocollo condiviso

- [x] 3.1 Scrivere `protocol/PROTOCOL.md` con intestazione, tipi `HELLO`/`WELCOME`/`REJECT`/`AUDIO`/`KEEPALIVE`/`BYE`, motivi di rifiuto e tempistiche (design D2); verificare che ogni stato e messaggio della spec `phone-connection` e di `android-mic-client` (PIN errato, server pieno, bloccato, non raggiungibile) abbia un messaggio o un timeout corrispondente
- [x] 3.2 Implementare l'header C++ in `protocol/` con serializzazione e parsing little-endian e controllo di magic, versione e lunghezza; verificare con unit test di andata e ritorno per ogni tipo e di rifiuto dei pacchetti malformati o troppo corti
- [x] 3.3 Includere l'header sia nel target PC sia nel modulo NDK senza copiarlo (design N4); verificare che entrambe le build compilino

## 4. PC – rete e sessioni

- [x] 4.1 Implementare il socket UDP su porta configurabile in un thread dedicato, con errore esplicito se la porta è occupata; verificare con un test che apre due socket sulla stessa porta
- [x] 4.2 Implementare il gestore delle sessioni (PIN, limite di 4 telefoni, `WELCOME`/`REJECT`, `BYE`, spostamento della sessione su un nuovo indirizzo con lo stesso identificativo, cambio PIN che non disconnette i telefoni collegati); verificare con unit test per ogni scenario di `phone-connection` e per lo scenario "Cambio PIN" di `pc-control-panel`
- [x] 4.3 Implementare il blocco per identificativo dopo 5 PIN errati consecutivi, per 5 minuti, con orologio iniettabile; verificare con unit test per "Quinto PIN errato", "Altri telefoni non coinvolti" e "Fine del blocco"
- [x] 4.4 Implementare il timeout di 3 s e la risposta ai `KEEPALIVE`; verificare con unit test (orologio iniettabile) per "Telefono sparito" e "Breve calo di rete"
- [x] 4.5 Implementare lo scarto dei pacchetti duplicati o tardivi tramite numero di sequenza e la scrittura nella coda SPSC del telefono; verificare con unit test su sequenze fuori ordine, duplicate e con salti

## 5. PC – elaborazione audio

- [x] 5.1 Implementare la coda SPSC lock-free per blocchi da 480 campioni e il pre-roll a 15 ms (design D3, D5); verificare con un test concorrente produttore/consumatore senza perdite né corruzioni
- [x] 5.2 Implementare il PLC (design D6); verificare con unit test sulla forma d'onda per "Perdita singola" e "Perdite prolungate" (nessun salto oltre una soglia ai bordi, silenzio dopo 10 ms, rientro in 5 ms)
- [x] 5.3 Implementare il ricampionatore adattivo speexdsp con controllore PI sul riempimento e scarto dell'eccesso (design D5); verificare con un test sintetico a ±200 ppm in cui il riempimento converge entro ±2 ms dall'obiettivo in 60 s simulati, senza reset
- [x] 5.4 Integrare RNNoise per telefono con accumulatore da 480 campioni e dissolvenza incrociata, spento di default (design D7); verificare con un test che lo attiva e disattiva durante il flusso senza discontinuità e che un telefono nuovo parta con RNNoise spento
- [x] 5.5 Implementare volume, muto, picco in dBFS con soglie verde/giallo/rosso e mixer a 48 kHz float senza limitatore; verificare con unit test (muto escluso dal mix, volume che agisce su un solo telefono, somma corretta, soglie del vu-meter)

## 6. Simulatore di telefono

- [x] 6.1 Realizzare `pc/tools/sim`, che si collega come un telefono (`HELLO` con UUID, PIN, nome e preset configurabili) e invia un WAV o un tono con perdite, jitter e deriva configurabili, gestendo `KEEPALIVE` e `BYE`; documentare le opzioni in `pc/tools/sim/README.md`; verificare che il gestore delle sessioni (gruppo 4) lo accetti e che i blocchi arrivino nella coda
- [x] 6.2 Aggiungere un test di integrazione `ctest` che avvia rete e catena audio del PC (con un'uscita fittizia che scrive su file) e uno o più simulatori, per PIN errato e blocco, quinto telefono, timeout e `BYE`; verificare che il test passi

## 7. PC – uscita WASAPI

- [x] 7.1 Implementare l'uscita WASAPI condivisa guidata da eventi con `IAudioClient3` e ripiego su `IAudioClient`, thread in MMCSS "Pro Audio" e periodo effettivo nel log (design D4); verificare con un tono di prova udibile mentre un'altra app suona sulla stessa uscita ("Uscita condivisa con le altre app")
- [x] 7.2 Implementare la conversione dal mix a 48 kHz mono al formato del dispositivo (frequenza e canali); verificare su un dispositivo a 44,1 kHz o stereo che il tono abbia l'altezza corretta
- [x] 7.3 Implementare l'elenco dei dispositivi, il cambio al volo e `IMMNotificationClient` con ripiego sull'uscita predefinita; verificare cambiando uscita durante la riproduzione dal simulatore (passaggio entro 1 s, sessioni intatte) e scollegando delle cuffie USB

## 8. PC – finestra di controllo e impostazioni

- [x] 8.1 Creare la finestra Win32 + DirectX 11 + Dear ImGui in italiano, che con la X disconnette i telefoni, chiude tutto e libera la porta; verificare che dopo la chiusura la porta sia di nuovo utilizzabile
- [ ] 8.2 Implementare il rilevamento dell'IP principale (scheda con gateway, escluse VPN e adattatori virtuali) e l'avviso di rete "Pubblica" (design D8); verificare con una VPN attiva e cambiando il profilo di rete di Windows
- [ ] 8.3 Implementare porta (con errore se occupata e riavvio dell'ascolto), PIN (casuale al primo avvio, validazione a 4 cifre) e menu delle uscite aggiornato al collegamento e scollegamento dei dispositivi; verificare gli scenari "Cambio porta", "Porta occupata", "Primo avvio", "Cambio PIN" ed "Elenco aggiornato"
- [x] 8.4 Implementare la lista dei telefoni con nome rinominabile (predefinito: nome del modello), volume, muto, vu-meter colorato, interruttore della riduzione rumore e preset del microfono; verificare collegando 4 istanze del simulatore con preset diversi e scollegandone una
- [x] 8.5 Implementare la persistenza JSON in `%APPDATA%\KaraokeMic\settings.json` con scrittura atomica e al massimo un salvataggio al secondo (design D9); verificare con un unit test di andata e ritorno e riavviando l'app (porta, PIN e uscita ripristinati; telefono noto con nome, volume, muto e riduzione rumore ripristinati; uscita mancante → predefinita)
- [ ] 8.6 Eseguire con il simulatore il 5% di perdite, 10 ms di jitter e 200 ppm di deriva per 10 minuti sull'app completa; verificare che non ci siano click udibili né crescita del ritardo, controllando il riempimento del buffer nel log, e annotare l'obiettivo di buffer scelto nel design se cambia

## 9. App Android

- [ ] 9.1 Implementare la schermata unica in italiano (IP, Porta precompilata 47820, PIN, Connetti/Disconnetti, tutti gli stati della spec) con validazione dei campi; verificare che IP non valido o PIN non di 4 cifre vengano segnalati senza tentare la connessione
- [ ] 9.2 Implementare la generazione dell'UUID al primo avvio e il salvataggio di IP, porta e PIN solo dopo una connessione riuscita (SharedPreferences); verificare chiudendo e riaprendo l'app dopo un tentativo riuscito e dopo uno fallito, e che reinstallando l'app il PC la tratti come un telefono nuovo
- [ ] 9.3 Implementare la richiesta dei permessi di microfono e notifiche, con messaggio se negati; verificare negando il permesso del microfono e premendo "Connetti"
- [ ] 9.4 Implementare la cattura Oboe nativa (bassa latenza, 48 kHz, mono, int16) con ripiego dei preset Unprocessed → VoicePerformance → Generic (design D10); verificare nel log il preset scelto su almeno un telefono e che il PC lo mostri nella riga del telefono
- [ ] 9.5 Implementare il thread nativo di invio (coda lock-free dalla callback, blocchi da 480 campioni numerati, socket non bloccante) e l'aggancio `HELLO`/`WELCOME`/`REJECT` con i messaggi di stato; verificare la connessione al PC reale e ogni messaggio di errore (PIN errato, server pieno, bloccato, PC non raggiungibile entro 3 s)
- [ ] 9.6 Spostare cattura e invio in un `ForegroundService` di tipo `microphone` con notifica fissa che riporta all'app; verificare che l'audio continui a schermo spento per 5 minuti
- [ ] 9.7 Implementare `KEEPALIVE`, rilevamento del PC sparito, riconnessione automatica (anche tramite `ConnectivityManager`) e `BYE` su "Disconnetti"; verificare spegnendo e riaccendendo il Wi-Fi del telefono e premendo "Disconnetti" (nessun nuovo tentativo)
- [ ] 9.8 Acquisire il `WifiLock` a bassa latenza alla connessione e rilasciarlo alla disconnessione; verificare nel log l'acquisizione e il rilascio
- [ ] 9.9 Aggiungere al `README.md` la sezione per installare l'APK e collegare un telefono; verificare seguendola su un telefono non ancora configurato

## 10. Verifica di sistema

- [ ] 10.1 Collegare 4 telefoni reali e cantare con una base suonata da YouTube sulla stessa uscita; verificare che voci e musica si sentano insieme e che muto e volume agiscano sul singolo telefono
- [ ] 10.2 Misurare la latenza con il battito di mani su almeno un telefono di fascia media (riduzione rumore spenta); verificare che sia al massimo 50 ms e annotare i risultati nel `README.md`
- [ ] 10.3 Eseguire una sessione di 60 minuti con un telefono; verificare che il ritardo finale non superi di più di 10 ms quello iniziale e che non ci siano reset udibili
- [ ] 10.4 Verificare il primo avvio su un PC pulito (prompt del firewall, PIN casuale, uscita predefinita) e documentare nel `README.md` cosa fare se i telefoni non si collegano (rete "Pubblica", firewall, rete ospiti)

## Workflow follow-up

- Archiviare la change con `/opsx:archive` dopo la verifica di sistema: non contiene delta, quindi le spec in `openspec/specs/` restano invariate.
