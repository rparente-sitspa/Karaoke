# android-mic-client Specification

## Purpose

App Android che trasforma il telefono in un microfono senza fili per il PC: si collega con IP, porta e PIN e trasmette la voce con il minor ritardo possibile, anche a schermo spento.

## Requirements

### Requirement: Compatibilità e lingua

L'app SHALL funzionare su Android 10 o superiore e SHALL avere l'interfaccia in italiano.

#### Scenario: Versione non supportata

- **WHEN** si tenta di installare l'app su Android 9 o inferiore
- **THEN** l'installazione non è consentita

### Requirement: Schermata di connessione

L'app SHALL avere una schermata unica con i campi IP del PC, Porta (precompilato con 47820) e PIN, un pulsante "Connetti"/"Disconnetti" e lo stato della connessione.

#### Scenario: Dati mancanti

- **WHEN** l'utente preme "Connetti" con l'IP vuoto o non valido, oppure con un PIN che non è di 4 cifre
- **THEN** l'app segnala il campo da correggere e non tenta la connessione

#### Scenario: Stati mostrati

- **WHEN** la connessione cambia stato
- **THEN** l'app mostra uno tra: "Disconnesso", "Connessione…", "Connesso", "Riconnessione…", "PIN errato", "Server pieno", "Bloccato, riprova tra qualche minuto", "PC non raggiungibile: controlla firewall e rete ospiti"

### Requirement: Memoria dell'ultima connessione

L'app SHALL ricordare IP, porta e PIN dell'ultima connessione riuscita e precompilare con essi i campi al successivo avvio.

#### Scenario: Riapertura dell'app

- **WHEN** l'utente riapre l'app dopo una connessione riuscita
- **THEN** i campi IP, Porta e PIN contengono i valori di quella connessione

#### Scenario: Connessione fallita

- **WHEN** un tentativo con nuovi dati fallisce
- **THEN** i valori salvati restano quelli dell'ultima connessione riuscita

### Requirement: Permesso del microfono

L'app SHALL chiedere il permesso del microfono prima della prima trasmissione; senza permesso non SHALL connettersi.

#### Scenario: Permesso negato

- **WHEN** l'utente nega il permesso del microfono e preme "Connetti"
- **THEN** l'app spiega che il permesso è necessario e non si connette

### Requirement: Cattura senza filtri con ripiego

L'app SHALL catturare la voce senza i filtri del telefono (riduzione rumore, cancellazione eco, controllo automatico del guadagno) quando il telefono lo consente. Altrimenti SHALL ripiegare sul preset più vicino disponibile e comunicare al PC il preset in uso.

#### Scenario: Telefono con cattura senza filtri

- **WHEN** il telefono supporta la cattura senza elaborazione
- **THEN** l'app la usa e il PC mostra il preset "Senza filtri"

#### Scenario: Telefono senza cattura senza filtri

- **WHEN** il telefono non supporta la cattura senza elaborazione
- **THEN** l'app usa il preset per voce/esibizione o, in mancanza, quello generico, e il PC mostra quale preset è attivo

### Requirement: Trasmissione in background

Durante la connessione l'app SHALL continuare a trasmettere a schermo spento o con l'app in background, mostrando una notifica fissa finché resta connessa.

#### Scenario: Schermo spento

- **WHEN** l'utente spegne lo schermo durante la trasmissione
- **THEN** la voce continua ad arrivare al PC senza interruzioni

#### Scenario: Notifica

- **WHEN** il telefono è connesso
- **THEN** è presente una notifica fissa che indica la trasmissione in corso e permette di tornare all'app

### Requirement: Wi-Fi a bassa latenza

Durante la connessione l'app SHALL richiedere ad Android la modalità Wi-Fi a bassa latenza, e SHALL rilasciarla alla disconnessione.

#### Scenario: Durata della modalità

- **WHEN** il telefono si disconnette
- **THEN** l'app rilascia la modalità Wi-Fi a bassa latenza e il risparmio energetico torna normale
