# voice-mixing Specification

## Purpose

Trasforma i flussi audio ricevuti dai telefoni in un unico segnale riprodotto sul PC con il minor ritardo possibile, gestendo le irregolarità del Wi-Fi, la deriva dei clock e i pacchetti persi.

## Requirements

### Requirement: Formato audio

L'audio scambiato tra telefono e PC SHALL essere PCM non compresso, mono, 48 kHz, 16 bit, in pacchetti da 10 ms (480 campioni).

#### Scenario: Pacchetto conforme

- **WHEN** il PC riceve un pacchetto audio da un telefono collegato
- **THEN** il pacchetto contiene 480 campioni mono a 16 bit, campionati a 48 kHz

### Requirement: Obiettivo di latenza

Il ritardo dalla voce al telefono fino all'uscita del PC SHALL restare tra 20 e 50 ms con un telefono di fascia media, su una rete Wi-Fi domestica non congestionata e con la riduzione rumore spenta.

#### Scenario: Misura del ritardo

- **WHEN** si misura il ritardo con un segnale impulsivo (es. un battito di mani) registrato sia dal telefono sia all'uscita del PC
- **THEN** il ritardo misurato è al massimo 50 ms

### Requirement: Compensazione della deriva del clock

Per ogni telefono il PC SHALL compensare la differenza di velocità tra il clock del telefono e quello dell'uscita audio, in modo che il ritardo resti stabile nel tempo senza salti udibili.

#### Scenario: Sessione lunga

- **WHEN** un telefono trasmette ininterrottamente per 60 minuti
- **THEN** il ritardo misurato a fine sessione non supera di più di 10 ms quello misurato all'inizio, e non ci sono stati svuotamenti o reset udibili del buffer

### Requirement: Mascheramento dei pacchetti persi

Quando un pacchetto manca al momento della riproduzione, il PC SHALL ripetere l'ultimo blocco ricevuto attenuato. Se le perdite continuano, SHALL sfumare a silenzio; alla ripresa dei pacchetti SHALL tornare al segnale reale senza click.

#### Scenario: Perdita singola

- **WHEN** manca un solo pacchetto in un flusso altrimenti regolare
- **THEN** al suo posto viene riprodotto l'ultimo blocco attenuato e non si sente un click

#### Scenario: Perdite prolungate

- **WHEN** mancano più pacchetti consecutivi
- **THEN** il segnale sfuma a silenzio e, all'arrivo di nuovi pacchetti, riprende con una dissolvenza in entrata

### Requirement: Riduzione rumore per telefono

Il PC SHALL offrire per ogni telefono una riduzione rumore attivabile e disattivabile durante la trasmissione. Per un telefono mai visto prima SHALL essere spenta.

#### Scenario: Telefono nuovo

- **WHEN** un telefono si collega per la prima volta
- **THEN** la sua riduzione rumore è spenta

#### Scenario: Attivazione al volo

- **WHEN** l'utente attiva la riduzione rumore di un telefono durante la trasmissione
- **THEN** da quel momento l'audio di quel telefono viene filtrato, senza interrompere gli altri

### Requirement: Volume e muto per telefono

Il PC SHALL applicare a ogni telefono un volume di ingresso regolabile e un muto. Un telefono muto SHALL essere escluso dal mix.

#### Scenario: Muto

- **WHEN** l'utente attiva il muto di un telefono
- **THEN** la voce di quel telefono non si sente più in uscita, mentre gli altri continuano

#### Scenario: Volume

- **WHEN** l'utente abbassa il volume di un telefono
- **THEN** solo il livello di quel telefono si riduce in uscita

### Requirement: Mix senza protezioni

Il PC SHALL sommare tutti i telefoni collegati e non muti in un unico segnale, senza limitatore né controllo automatico dei livelli.

#### Scenario: Più voci insieme

- **WHEN** due o più telefoni non muti trasmettono contemporaneamente
- **THEN** tutte le voci si sentono insieme sull'uscita scelta

### Requirement: Uscita condivisa con le altre app

Il PC SHALL riprodurre il mix sull'uscita scelta senza impedire ad altre applicazioni di usare la stessa uscita.

#### Scenario: Base suonata da un'altra app

- **WHEN** un'altra applicazione riproduce musica sulla stessa uscita durante la trasmissione
- **THEN** si sentono sia la musica sia le voci

### Requirement: Cambio uscita al volo

Il PC SHALL permettere di cambiare l'uscita audio durante la trasmissione senza disconnettere i telefoni.

#### Scenario: Cambio durante il canto

- **WHEN** l'utente sceglie un'altra uscita mentre i telefoni trasmettono
- **THEN** il mix passa alla nuova uscita entro un secondo e i telefoni restano collegati

### Requirement: Ripiego se l'uscita sparisce

Se l'uscita scelta viene scollegata, il PC SHALL passare automaticamente all'uscita predefinita di Windows.

#### Scenario: Cuffie USB scollegate

- **WHEN** l'uscita scelta (es. cuffie USB) viene scollegata durante la trasmissione
- **THEN** il mix continua sull'uscita predefinita di Windows e il menu delle uscite si aggiorna
