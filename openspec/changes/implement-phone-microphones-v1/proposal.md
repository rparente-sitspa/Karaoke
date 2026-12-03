# Proposal

## Why

Le specifiche della v1 (fino a 4 telefoni Android usati come microfoni senza fili per un PC Windows 11, con 20–50 ms di ritardo) sono già in `openspec/specs/`, ma nel repository non c'è il codice. La change archiviata `2026-11-26-add-phone-microphones-v1` ha tutti i task segnati come completati, eppure le cartelle `protocol/`, `pc/` e `android/` non esistono. Il repository contiene solo la configurazione degli strumenti (husky, commitlint, ESLint, Prettier) e un `package.json` di partenza Node/Express che non c'entra con il prodotto. Questa change costruisce davvero la v1 a partire da quelle specifiche.

## What Changes

- **Struttura del repository**, come previsto dal design archiviato:
  - `protocol/` con il formato dei pacchetti condiviso;
  - `pc/` per l'app Windows (C++, CMake, vcpkg);
  - `android/` per l'app Android (Kotlin con un modulo NDK).
- **Protocollo UDP condiviso:** documento `PROTOCOL.md` più un header C++ usato sia dal PC sia dal modulo NDK.
- **App PC per Windows 11:**
  - rete e sessioni: PIN, blocco dopo i tentativi errati, limite di 4 telefoni, timeout;
  - catena audio per telefono: buffer, deriva del clock, mascheramento delle perdite, RNNoise, volume e muto;
  - mix e uscita WASAPI condivisa;
  - finestra Dear ImGui in italiano;
  - impostazioni salvate in JSON.
- **Simulatore di telefono** su PC, per provare l'app PC senza un telefono e in modo riproducibile.
- **App Android:**
  - schermata unica di connessione;
  - cattura con Oboe e ripiego tra i preset del microfono;
  - trasmissione in un servizio in primo piano;
  - Wi-Fi a bassa latenza e riconnessione automatica.
- **Pulizia degli strumenti del repository:**
  - il `package.json` alla radice resta solo per gli strumenti (husky, commitlint, Prettier), e si tolgono `express` e lo script `test` fittizio;
  - si completano `.gitignore` (cartelle di build) e `.gitattributes` (file CRLF e binari), già corretti in parte a mano;
  - si riscrive il `README.md`, che oggi descrive un convertitore di unità.
- **Stato della change archiviata:** i suoi task risultano completati ma non lo sono. Questa change ne prende il posto come piano di implementazione, senza modificare l'archivio.

Nessuna modifica di comportamento rispetto alle spec: la change implementa i requisiti esistenti così come sono scritti.

**Fuori dallo scopo** (come nella v1 originale): riproduzione delle basi, protezione dal Larsen e limitatore, rilevamento automatico del PC, iOS, connessioni fuori dalla rete locale, cifratura.

## Capabilities

### New Capabilities

<!-- Nessuna: le capability esistono già in openspec/specs/. -->

### Modified Capabilities

<!-- Nessuna: i requisiti non cambiano. La change implementa phone-connection, voice-mixing, pc-control-panel e android-mic-client così come sono. Per questo .openspec.yaml dichiara skip_specs: true. -->

## Impact

- **Codice nuovo:** `protocol/`, `pc/` (con `tools/sim/` e `tests/`), `android/`.
- **Codice modificato:** `package.json`, `package-lock.json`, `README.md`, `CONTRIBUTING.md`, `.github/pull_request_template.md`, `.gitignore`, `.gitattributes` (riguarda solo gli strumenti).
- **Dipendenze:**
  - PC: dear-imgui, speexdsp, nlohmann-json, gtest (tramite vcpkg) e RNNoise (compilato dai sorgenti, vedi design N4);
  - Android: Oboe;
  - si rimuove `express`.
- **Strumenti di build:** Visual Studio 2022 con CMake e vcpkg; Android Studio con NDK (minSdk 29).
- **Sistemi:**
  - firewall di Windows: serve il permesso per la porta UDP 47820 sulla rete privata;
  - rete Wi-Fi locale: circa 0,77 Mbit/s per telefono;
  - permessi Android: microfono, servizio in primo piano, notifiche.
