# Karaoke Mic

Trasforma fino a 4 telefoni Android in microfoni senza fili per un PC Windows 11 sulla stessa rete Wi-Fi.
Il PC riceve le voci, le mixa e le riproduce sull'uscita audio scelta, insieme alla base suonata da
qualsiasi altra app (YouTube, Spotify, VLC…). L'obiettivo è un ritardo tra 20 e 50 ms dalla voce alle casse.

I requisiti sono in [`openspec/specs/`](openspec/specs/), il piano di implementazione in
[`openspec/changes/implement-phone-microphones-v1/`](openspec/changes/implement-phone-microphones-v1/).

## Struttura

| Cartella    | Contenuto                                                                   |
| ----------- | --------------------------------------------------------------------------- |
| `protocol/` | Formato dei pacchetti UDP, condiviso da PC e Android                        |
| `pc/`       | App Windows in C++ (WASAPI, Dear ImGui), simulatore di telefono e unit test |
| `android/`  | App Android in Kotlin, con cattura audio nativa in C++ (Oboe)               |
| `scripts/`  | Script degli strumenti del repository                                       |

## Prerequisiti

- **Node.js** (versione in `.nvmrc`), solo per gli hook di Git e la formattazione
- **PC:** Visual Studio 2022 (anche solo Build Tools) con il carico di lavoro "Sviluppo di applicazioni
  desktop con C++" e il componente "Strumenti C++ Clang", CMake 3.25 o successivo,
  [vcpkg](https://github.com/microsoft/vcpkg) con la variabile d'ambiente `VCPKG_ROOT` impostata
- **Android:** Android Studio (o JDK 17 e Android SDK) con piattaforma 35, NDK 27.2.12479018 e CMake 3.22.1

## Build dell'app PC

```powershell
cd pc
cmake --preset debug          # al primo avvio vcpkg scarica e compila le dipendenze
cmake --build --preset debug
ctest --preset debug          # unit test
```

L'eseguibile è in `pc/build/debug/Debug/karaoke_mic.exe`. Per la versione ottimizzata usa il preset `release`.

## Build dell'app Android

```powershell
cd android
.\gradlew.bat assembleDebug   # APK in app/build/outputs/apk/debug/
.\gradlew.bat ktlintCheck     # controllo dello stile Kotlin
```

Se Android Studio non ha creato `android/local.properties`, crealo con il percorso dell'SDK:

```properties
sdk.dir=C:/Users/<utente>/AppData/Local/Android/Sdk
```

Se in `local.properties` c'è `karaoke.buildRoot` (repository dentro OneDrive, vedi
[CONTRIBUTING.md](CONTRIBUTING.md)), l'APK è in `<karaoke.buildRoot>/app/outputs/apk/debug/`.

## Uso

### 1. Avvia l'app sul PC

Avvia `karaoke_mic.exe`. La finestra mostra **indirizzo IP**, **porta** e **PIN**: servono per
collegare i telefoni. Al primo avvio:

- il PIN è generato a caso (si può cambiare dalla finestra);
- Windows chiede se consentire a Karaoke Mic l'accesso alla rete: rispondi **Consenti**, almeno per
  le reti private;
- l'uscita audio è quella predefinita di Windows (si può cambiare dal menu "Uscita audio").

Le impostazioni sono salvate in `%APPDATA%\KaraokeMic\settings.json`, il log in
`%LOCALAPPDATA%\KaraokeMic\karaoke.log`.

### 2. Installa l'app sul telefono

Serve un telefono con Android 10 o successivo, sulla **stessa rete Wi-Fi** del PC.

1. Prendi l'APK: compilalo come descritto sopra (`app-debug.apk`) o fattelo passare da chi lo ha
   compilato.
2. Copialo sul telefono (cavo USB, e-mail, Google Drive…) e aprilo dal gestore file. Android chiede
   di consentire l'installazione da quella app ("Installa app sconosciute"): consenti, poi
   **Installa**.
   In alternativa, con il telefono collegato via USB e il debug USB attivo:
   `adb install app-debug.apk`.
3. Apri **Karaoke Mic** sul telefono e inserisci IP, porta e PIN mostrati dalla finestra del PC.
4. Premi **Connetti**. La prima volta il telefono chiede il permesso del **microfono** (necessario)
   e delle **notifiche** (consigliato: mostra che la trasmissione è attiva).
5. Lo stato diventa "Connesso" e il telefono compare nella lista della finestra del PC, con il nome
   del modello. Da lì si possono cambiare nome, volume, muto e riduzione rumore.

Il telefono continua a trasmettere anche a schermo spento: una notifica fissa ricorda che il
microfono è attivo e permette di disconnettersi. Le volte successive l'app propone IP, porta e PIN
dell'ultima connessione riuscita.

### Se i telefoni non si collegano

Il telefono mostra "PC non raggiungibile: controlla firewall e rete ospiti" se il PC non risponde
entro 3 secondi. Controlla, nell'ordine:

1. **Stessa rete.** Telefono e PC devono essere sulla stessa rete Wi-Fi (o il PC collegato via
   cavo allo stesso router). Le **reti ospiti** e alcune reti aziendali o pubbliche isolano i
   dispositivi tra loro: usa la rete principale di casa. Disattiva i dati mobili se il Wi-Fi non ha
   Internet.
2. **Rete "Pubblica".** Se la finestra del PC mostra l'avviso giallo, Windows considera la rete
   pubblica e blocca le connessioni in arrivo. Impostala come privata: Impostazioni › Rete e
   Internet › Wi-Fi (o Ethernet) › la tua rete › Tipo di profilo di rete › **Rete privata**.
3. **Firewall.** Se al primo avvio hai risposto "Annulla", consenti l'app: Impostazioni › Privacy e
   sicurezza › Sicurezza di Windows › Firewall e protezione rete › Consenti app attraverso il
   firewall › Karaoke Mic (karaoke_mic.exe) › spunta "Privata". In alternativa, da un prompt dei
   comandi come amministratore:
   `netsh advfirewall firewall add rule name="Karaoke Mic" dir=in action=allow protocol=UDP localport=47820`
   (con la porta mostrata nella finestra). Anche un antivirus con firewall proprio può bloccare.
4. **IP, porta e PIN.** Ricontrolla i valori nella finestra del PC: l'IP può cambiare se il router
   lo riassegna. Il messaggio "PIN errato" indica un PIN sbagliato; dopo 5 errori di fila il
   telefono è bloccato per 5 minuti ("Bloccato, riprova tra qualche minuto").
5. **VPN.** Una VPN attiva sul telefono può dirottare il traffico: disattivala. Sul PC la finestra
   mostra comunque l'IP della rete locale.
6. **"Server pieno".** Sono già collegati 4 telefoni: scollegane uno.

### Latenza misurata

Ritardo dalla voce all'uscita del PC, misurato con un battito di mani registrato sia vicino al
telefono sia all'uscita del PC (riduzione rumore spenta, rete domestica non congestionata).
Obiettivo: tra 20 e 50 ms.

| Telefono                  | Android | Preset del microfono | Uscita del PC | Ritardo |
| ------------------------- | ------- | -------------------- | ------------- | ------- |
| _da misurare (task 10.2)_ |         |                      |               |         |

## Strumenti di sviluppo

- [`pc/tools/sim`](pc/tools/sim/README.md): telefono simulato da riga di comando, con perdite,
  jitter e deriva configurabili.
- [`pc/tools/console`](pc/tools/console/README.md): app PC senza finestra, per provare l'uscita audio.

## Contribuire

Vedi [CONTRIBUTING.md](CONTRIBUTING.md).
