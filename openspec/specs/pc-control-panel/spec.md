# pc-control-panel Specification

## Purpose

Finestra dell'app PC da cui si vedono i dati per collegare i telefoni e si controllano i telefoni collegati e l'uscita audio, con impostazioni ricordate tra un avvio e l'altro.

## Requirements

### Requirement: Finestra in italiano

L'app PC SHALL presentarsi come una normale finestra di Windows 11 con testi in italiano, e SHALL chiudersi completamente con il pulsante X.

#### Scenario: Chiusura

- **WHEN** l'utente preme la X della finestra
- **THEN** l'app si chiude, i telefoni vengono disconnessi e la porta di rete viene liberata

### Requirement: Indirizzo IP del PC

La finestra SHALL mostrare un solo indirizzo IP: quello della scheda di rete Wi-Fi/LAN principale, cioè quella con il gateway predefinito, ignorando VPN e schede virtuali.

#### Scenario: PC con VPN attiva

- **WHEN** il PC ha sia una connessione Wi-Fi sia una VPN attiva
- **THEN** la finestra mostra l'indirizzo IP della rete Wi-Fi locale, non quello della VPN

### Requirement: Porta modificabile

La finestra SHALL mostrare la porta UDP in ascolto (predefinita 47820) e SHALL permettere di cambiarla.

#### Scenario: Cambio porta

- **WHEN** l'utente imposta una nuova porta valida
- **THEN** il PC si mette in ascolto sulla nuova porta e la ricorda ai successivi avvii

#### Scenario: Porta occupata

- **WHEN** la porta scelta è già usata da un'altra applicazione
- **THEN** la finestra mostra un errore e indica che il PC non è in ascolto

### Requirement: PIN visibile e modificabile

La finestra SHALL mostrare il PIN di 4 cifre e SHALL permettere di cambiarlo. Al primo avvio il PIN SHALL essere generato a caso.

#### Scenario: Primo avvio

- **WHEN** l'app viene avviata per la prima volta
- **THEN** la finestra mostra un PIN di 4 cifre generato a caso

#### Scenario: Cambio PIN

- **WHEN** l'utente imposta un nuovo PIN di 4 cifre
- **THEN** le nuove connessioni richiedono il nuovo PIN, mentre i telefoni già collegati restano collegati

### Requirement: Scelta dell'uscita audio

La finestra SHALL offrire un menu con i dispositivi di uscita audio presenti sul PC; la scelta iniziale SHALL essere l'uscita predefinita di Windows.

#### Scenario: Elenco aggiornato

- **WHEN** viene collegato o scollegato un dispositivo audio
- **THEN** il menu delle uscite si aggiorna senza riavviare l'app

### Requirement: Lista dei telefoni collegati

La finestra SHALL mostrare una riga per ogni telefono collegato (massimo 4) con nome, volume, muto, indicatore di livello, interruttore della riduzione rumore e preset del microfono in uso sul telefono.

#### Scenario: Nuovo telefono collegato

- **WHEN** un telefono si collega per la prima volta
- **THEN** compare una nuova riga con il nome del modello del telefono come nome predefinito

#### Scenario: Telefono scollegato

- **WHEN** un telefono si disconnette o va in timeout
- **THEN** la sua riga sparisce dalla lista

### Requirement: Rinomina del telefono

L'utente SHALL poter rinominare ogni telefono dalla sua riga.

#### Scenario: Rinomina

- **WHEN** l'utente cambia il nome di un telefono
- **THEN** il nuovo nome viene mostrato subito e ricordato alle connessioni successive dello stesso telefono

### Requirement: Indicatore di livello

Ogni riga SHALL avere un indicatore a barra del livello del segnale in ingresso, colorato verde, giallo o rosso in base al livello, aggiornato in tempo reale.

#### Scenario: Segnale che satura

- **WHEN** il segnale di un telefono si avvicina alla saturazione
- **THEN** la barra di quel telefono diventa rossa

### Requirement: Persistenza delle impostazioni

Il PC SHALL ricordare tra un avvio e l'altro porta, PIN e uscita audio scelta, e per ogni telefono (in base al suo identificativo) nome, volume, muto e stato della riduzione rumore.

#### Scenario: Riavvio dell'app

- **WHEN** l'app viene chiusa e riaperta
- **THEN** porta, PIN e uscita sono quelli dell'ultima sessione

#### Scenario: Uscita salvata non più presente

- **WHEN** all'avvio l'uscita salvata non è collegata
- **THEN** il PC usa l'uscita predefinita di Windows

#### Scenario: Telefono noto che si ricollega

- **WHEN** un telefono già visto si ricollega
- **THEN** la sua riga riprende nome, volume, muto e riduzione rumore salvati

### Requirement: Avviso rete pubblica

Se la rete attiva è classificata da Windows come "Pubblica", la finestra SHALL mostrare un avviso: i telefoni potrebbero non raggiungere il PC, e va impostata la rete come "Privata" o concesso il permesso nel firewall.

#### Scenario: Rete pubblica

- **WHEN** l'app è in esecuzione su una rete classificata come "Pubblica"
- **THEN** la finestra mostra l'avviso con l'indicazione su come risolvere
