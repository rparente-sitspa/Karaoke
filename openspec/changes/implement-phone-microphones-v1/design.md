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

- **PC:** C++20 con MSVC (Visual Studio 2022), vcpkg in modalità manifest (`pc/vcpkg.json`) con `builtin-baseline` fissato, così le dipendenze restano ferme nel tempo. Preset CMake (`CMakePresets.json`) per `debug` e `release`.
- **Android:** Gradle wrapper nel repository, versioni in `gradle/libs.versions.toml`, `minSdk 29` (Android 10, come da spec), `targetSdk` all'ultima versione stabile. Oboe come dipendenza Maven (prefab), non come sottomodulo.
- **Header di protocollo:** incluso dal modulo NDK con un percorso relativo dal `CMakeLists.txt` nativo (`../../../../protocol`). Nessuna copia del file.

_Alternativa scartata:_ Oboe come sottomodulo git. Complica il clone e gli aggiornamenti senza vantaggi rispetto a prefab.

### N5. Stato della change archiviata

La change archiviata non si modifica: l'archivio è storico. Il `README.md` e questa change chiariscono che l'implementazione parte da qui. Alla chiusura di questa change, `/opsx:archive` non tocca le spec, perché non contiene delta.

## Risks / Trade-offs

- [Il lavoro è ampio (due app, un protocollo, una pipeline audio in tempo reale) in una sola change] → I task sono divisi in fasi con verifiche indipendenti; ogni fase si può chiudere con un commit o una PR separata. La change si archivia solo alla fine.
- [`clang-format` può mancare sul PC di chi contribuisce] → L'hook lo salta con un avviso invece di bloccare il commit; `CONTRIBUTING.md` indica come installarlo (incluso in Visual Studio 2022).
- [Le parti WASAPI, finestra e Android si possono verificare solo a mano] → Il simulatore copre rete e audio; le verifiche manuali sono scritte nei task con un criterio osservabile.
- [Rischi tecnici del prodotto (periodo WASAPI minimo, latenza dei telefoni economici, jitter, RNNoise sul canto, isolamento dei client, firewall)] → Invariati rispetto al design archiviato, con le stesse mitigazioni.

## Migration Plan

Non ci sono utenti né dati esistenti. L'unica migrazione riguarda il repository:

1. completare la correzione degli strumenti (`package.json`, `.gitignore`, `.gitattributes`) in un commit dedicato;
2. dopo `.gitattributes`, rinormalizzare i fine riga con `git add --renormalize .` in un commit separato, per non mescolare le modifiche reali con quelle di soli fine riga.

## Open Questions

- Obiettivo di riempimento del buffer (15 ms): da tarare con il simulatore e poi con i telefoni reali. Non cambia spec né task.
- Compose o View classiche per la schermata Android: indifferente ai fini delle spec. Si sceglie all'inizio del gruppo di task Android.
