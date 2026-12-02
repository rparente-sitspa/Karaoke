# Proposal

## Why

Per fare karaoke serve un microfono per ogni persona che canta, ma i microfoni dedicati costano e vanno collegati al PC. Quasi tutti hanno già in tasca un telefono Android: la v1 trasforma fino a 4 telefoni in microfoni senza fili per un PC Windows 11 sulla stessa rete Wi-Fi. Il criterio guida è il **ritardo minimo possibile** (obiettivo 20–50 ms dalla voce alle casse) senza rinunciare troppo alla qualità.

## What Changes

- Nuova **app PC per Windows 11** (finestra in italiano) che fa da server:
  - riceve l'audio dai telefoni, lo mixa e lo riproduce sull'uscita audio scelta;
  - convive con l'app che suona la base (YouTube, Spotify, VLC…) sulla stessa uscita.
- Nuova **app Android** (10 o superiore, in italiano), con una schermata unica:
  - si collega al PC con IP, porta e PIN e trasmette la voce, anche a schermo spento.
- **Protocollo di rete su UDP** tra telefono e PC:
  - audio PCM 48 kHz, 16 bit, mono, non compresso, in pacchetti da 10 ms numerati;
  - aggancio con PIN, segnale di vita periodico, timeout di 3 s, massimo 4 telefoni, blocco dopo 5 PIN errati.
- **Elaborazione audio sul PC, per ogni telefono:**
  - buffer di compensazione con ricampionamento adattivo per la deriva del clock;
  - mascheramento dei pacchetti persi;
  - riduzione rumore RNNoise opzionale (spenta di default);
  - volume e muto.
- **Memoria delle impostazioni:**
  - il PC ricorda ogni telefono (nome, volume, muto, riduzione rumore) e la propria configurazione (porta, PIN, uscita);
  - il telefono ricorda l'ultima connessione riuscita.
- **Diagnostica minima:**
  - avviso sul PC se la rete Windows è "Pubblica";
  - messaggio sul telefono se il PC non è raggiungibile.

Decisioni prese in esplorazione che modificano il documento di specifica originale:

- RNNoise passa da "attivo di default" a **spento di default**.
- Uscita in modalità condivisa, non esclusiva.
- Aggiunti la gestione della deriva del clock, il mascheramento delle perdite, il ripiego automatico del preset del microfono e gli avvisi di diagnostica.

**Fuori dallo scopo della v1:**

- riproduzione delle basi da parte dell'app;
- protezione dal Larsen e limitatore sul mix;
- rilevamento automatico del PC in rete;
- iOS e connessioni fuori dalla rete locale;
- cifratura.

## Capabilities

### New Capabilities

- `phone-connection`: sessione tra telefono e PC su rete locale: aggancio con PIN, limite di 4 telefoni, blocco dopo PIN errati, identificativo univoco, segnale di vita, timeout, riconnessione automatica e messaggi di errore.
- `voice-mixing`: elaborazione e riproduzione dell'audio sul PC: buffer di compensazione, compensazione della deriva, mascheramento delle perdite, riduzione rumore opzionale, volume e muto, mix e uscita condivisa con cambio e ripiego del dispositivo.
- `pc-control-panel`: finestra di controllo del PC: dati di connessione (IP, porta, PIN), scelta dell'uscita, lista dei telefoni con controlli e indicatori, persistenza delle impostazioni, avvisi di rete.
- `android-mic-client`: app Android: schermata di connessione, memoria dell'ultima connessione, cattura audio senza filtri con preset di ripiego, trasmissione in background, Wi-Fi a bassa latenza.

### Modified Capabilities

<!-- Nessuna: il progetto non ha ancora spec esistenti. -->

## Impact

- **Codice:** progetto nuovo (cartella attualmente vuota). Due applicazioni:
  - PC: C++ con WASAPI e Dear ImGui;
  - Android: Kotlin per l'interfaccia, C++ con NDK e Oboe per la cattura.
- **Dipendenze esterne:** Oboe, Dear ImGui, RNNoise e una libreria di ricampionamento (es. speexdsp).
- **Sistemi:**
  - firewall di Windows: serve il permesso per la porta UDP sulla rete privata;
  - rete Wi-Fi locale: circa 0,77 Mbit/s per telefono;
  - permessi Android: microfono, servizio in primo piano, notifiche.
