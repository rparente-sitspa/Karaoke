# phone-connection Specification

## Purpose

Gestisce la sessione tra i telefoni Android e il PC Windows sulla rete locale: chi può collegarsi, come viene riconosciuto, quanti telefoni sono ammessi e come si rilevano disconnessioni e riconnessioni.

## Requirements

### Requirement: Connessione diretta su rete locale

Il telefono SHALL collegarsi al PC usando l'indirizzo IP e la porta UDP inseriti a mano, sulla stessa rete locale. La porta predefinita SHALL essere 47820.

#### Scenario: Connessione con dati corretti

- **WHEN** il telefono invia una richiesta di connessione all'IP e alla porta del PC con il PIN corretto e ci sono posti liberi
- **THEN** il PC accetta la connessione e il telefono mostra lo stato "Connesso"

#### Scenario: PC non raggiungibile

- **WHEN** il telefono non riceve alcuna risposta dal PC entro 3 secondi dalla richiesta di connessione
- **THEN** il telefono mostra "PC non raggiungibile: controlla firewall e rete ospiti"

### Requirement: Autenticazione con PIN

Il PC SHALL accettare una connessione solo se il telefono invia il PIN di 4 cifre attualmente configurato sul PC.

#### Scenario: PIN errato

- **WHEN** un telefono invia un PIN diverso da quello configurato
- **THEN** il PC rifiuta la connessione e il telefono mostra "PIN errato"

### Requirement: Blocco dopo tentativi errati

Dopo 5 tentativi consecutivi con PIN errato da parte dello stesso telefono (riconosciuto dal suo identificativo) il PC SHALL rifiutare ogni richiesta di quel telefono per 5 minuti, senza influire sugli altri telefoni.

#### Scenario: Quinto PIN errato

- **WHEN** un telefono sbaglia il PIN per la quinta volta consecutiva
- **THEN** il PC rifiuta le sue richieste per 5 minuti e il telefono mostra un messaggio di blocco temporaneo

#### Scenario: Altri telefoni non coinvolti

- **WHEN** un telefono è bloccato e un altro telefono si connette con il PIN corretto
- **THEN** il PC accetta il secondo telefono

#### Scenario: Fine del blocco

- **WHEN** sono passati 5 minuti dall'inizio del blocco e il telefono invia il PIN corretto
- **THEN** il PC accetta la connessione

### Requirement: Limite di quattro telefoni

Il PC SHALL accettare al massimo 4 telefoni collegati contemporaneamente.

#### Scenario: Quinto telefono

- **WHEN** 4 telefoni sono collegati e un quinto telefono tenta di connettersi con il PIN corretto
- **THEN** il PC rifiuta la connessione e il quinto telefono mostra "Server pieno"

### Requirement: Identificativo univoco del telefono

L'app Android SHALL generare alla prima installazione un identificativo univoco e inviarlo a ogni connessione; il PC SHALL usarlo per riconoscere il telefono tra una sessione e l'altra.

#### Scenario: Telefono già noto

- **WHEN** un telefono già collegato in passato si riconnette
- **THEN** il PC lo riconosce e ne ripristina le impostazioni salvate

#### Scenario: Reinstallazione dell'app

- **WHEN** l'app viene disinstallata e reinstallata
- **THEN** il telefono invia un nuovo identificativo e il PC lo tratta come un telefono nuovo

### Requirement: Segnale di vita e timeout

Il telefono collegato SHALL inviare traffico al PC almeno una volta al secondo, anche quando non trasmette audio. Il PC SHALL considerare scollegato un telefono da cui non riceve nulla per 3 secondi e liberarne il posto.

#### Scenario: Telefono sparito

- **WHEN** il PC non riceve pacchetti da un telefono collegato per 3 secondi
- **THEN** il PC lo segna come disconnesso, ne interrompe l'audio e libera il posto

#### Scenario: Breve calo di rete

- **WHEN** il PC non riceve pacchetti da un telefono per meno di 3 secondi e poi la ricezione riprende
- **THEN** il telefono resta collegato senza riconnessione

### Requirement: Riconnessione automatica

Se la connessione cade senza che l'utente abbia premuto "Disconnetti", il telefono SHALL tentare di riconnettersi da solo con gli stessi IP, porta e PIN finché l'utente non preme "Disconnetti".

#### Scenario: Wi-Fi che cade per qualche secondo

- **WHEN** il Wi-Fi del telefono cade e torna dopo alcuni secondi
- **THEN** il telefono si riconnette da solo e riprende a trasmettere senza intervento dell'utente

#### Scenario: Disconnessione volontaria

- **WHEN** l'utente preme "Disconnetti"
- **THEN** il telefono avvisa il PC, smette di trasmettere e non tenta di riconnettersi

### Requirement: Pacchetti audio numerati

Ogni pacchetto audio SHALL contenere un numero di sequenza crescente, così che il PC possa riconoscere pacchetti persi, duplicati o arrivati fuori ordine.

#### Scenario: Pacchetto duplicato o in ritardo

- **WHEN** il PC riceve un pacchetto con un numero di sequenza già riprodotto o già superato
- **THEN** il PC lo scarta senza riprodurlo
