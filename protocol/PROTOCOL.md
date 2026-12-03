# Protocollo Karaoke Mic (versione 1)

Protocollo UDP tra l'app Android (telefono) e l'app PC, sulla stessa rete locale. L'implementazione di
riferimento è l'header [`include/karaoke/protocol.hpp`](include/karaoke/protocol.hpp), usato sia dal PC
sia dal modulo NDK dell'app Android.

## Trasporto

- UDP, porta predefinita **47820** (modificabile sul PC).
- Tutti i campi numerici sono **little-endian**.
- Un datagramma contiene un solo messaggio. Il pacchetto più grande (`AUDIO`) è di 968 byte, quindi
  non c'è frammentazione IP.
- Il PC identifica una sessione con l'identificativo del telefono (UUID) e ne ricorda l'indirizzo
  `IP:porta` di provenienza. Se lo stesso UUID manda un `HELLO` da un nuovo indirizzo (cambio di IP dopo
  una riconnessione), la sessione viene spostata sul nuovo indirizzo.

## Intestazione comune (4 byte)

| Offset | Dimensione | Campo    | Valore                     |
| ------ | ---------- | -------- | -------------------------- |
| 0      | 2          | magic    | `"KM"` (`0x4B`, `0x4D`)    |
| 2      | 1          | versione | `1`                        |
| 3      | 1          | tipo     | vedi la tabella successiva |

I pacchetti con magic sbagliato, tipo sconosciuto o lunghezza errata vengono scartati in silenzio.
Un `HELLO` con versione diversa riceve `REJECT` con motivo "versione non compatibile"; gli altri
messaggi con versione diversa vengono scartati.

## Messaggi

| Tipo | Nome        | Direzione | Lunghezza totale |
| ---- | ----------- | --------- | ---------------- |
| 1    | `HELLO`     | tel → PC  | 27–90 byte       |
| 2    | `WELCOME`   | PC → tel  | 5 byte           |
| 3    | `REJECT`    | PC → tel  | 7 byte           |
| 4    | `AUDIO`     | tel → PC  | 968 byte         |
| 5    | `KEEPALIVE` | entrambi  | 4 byte           |
| 6    | `BYE`       | tel → PC  | 4 byte           |

### `HELLO` — richiesta di connessione

| Offset | Dimensione | Campo  | Note                                                           |
| ------ | ---------- | ------ | -------------------------------------------------------------- |
| 4      | 16         | uuid   | identificativo del telefono, generato alla prima installazione |
| 20     | 4          | pin    | 4 caratteri ASCII `'0'`–`'9'`                                  |
| 24     | 1          | preset | preset del microfono in uso (vedi sotto)                       |
| 25     | 1          | n      | lunghezza del nome in byte, da 1 a 64                          |
| 26     | n          | nome   | nome del modello del telefono, UTF-8                           |

Preset del microfono: `1` = Senza filtri (Unprocessed), `2` = Voce/esibizione (VoicePerformance),
`3` = Generico.

### `WELCOME` — connessione accettata

| Offset | Dimensione | Campo | Note                 |
| ------ | ---------- | ----- | -------------------- |
| 4      | 1          | slot  | posto assegnato, 0–3 |

### `REJECT` — connessione rifiutata

| Offset | Dimensione | Campo   | Note                                                           |
| ------ | ---------- | ------- | -------------------------------------------------------------- |
| 4      | 1          | motivo  | vedi sotto                                                     |
| 5      | 2          | secondi | secondi rimanenti del blocco (solo per motivo 3, altrimenti 0) |

| Motivo | Significato               | Messaggio sul telefono                     |
| ------ | ------------------------- | ------------------------------------------ |
| 1      | PIN errato                | "PIN errato"                               |
| 2      | Server pieno (4 telefoni) | "Server pieno"                             |
| 3      | Bloccato (5 PIN errati)   | "Bloccato, riprova tra qualche minuto"     |
| 4      | Versione non compatibile  | "Versione non compatibile, aggiorna l'app" |
| 5      | Sessione non attiva       | nessuno: il telefono rimanda `HELLO`       |

Il motivo 5 è la risposta a un `AUDIO` o `KEEPALIVE` che arriva da un indirizzo senza sessione (per
esempio dopo che il PC ha chiuso la sessione per timeout): permette al telefono di riconnettersi subito
invece di aspettare il proprio timeout.

### `AUDIO` — blocco di voce

| Offset | Dimensione | Campo    | Note                                       |
| ------ | ---------- | -------- | ------------------------------------------ |
| 4      | 4          | sequenza | `uint32`, +1 a ogni pacchetto, parte da 0  |
| 8      | 960        | campioni | 480 campioni `int16` mono a 48 kHz (10 ms) |

Il PC scarta i pacchetti con sequenza già riprodotta o già superata (duplicati e tardivi). Il confronto
tiene conto del giro del contatore (aritmetica modulo 2³²).

### `KEEPALIVE` e `BYE`

Solo intestazione. `BYE` chiude la sessione subito, senza aspettare il timeout.

## Tempistiche

| Costante                          | Valore | Chi      | Significato                                                                      |
| --------------------------------- | ------ | -------- | -------------------------------------------------------------------------------- |
| Intervallo `HELLO`                | 500 ms | telefono | durante la connessione, `HELLO` ripetuto finché arriva una risposta              |
| Timeout di connessione            | 3 s    | telefono | senza risposta: "PC non raggiungibile: controlla firewall e rete ospiti"         |
| Intervallo `KEEPALIVE` telefono   | 500 ms | telefono | inviato quando non sta mandando `AUDIO`                                          |
| Intervallo `KEEPALIVE` PC         | 500 ms | PC       | inviato a ogni telefono collegato, sempre                                        |
| Timeout di sessione               | 3 s    | entrambi | senza pacchetti dall'altra parte la sessione è chiusa                            |
| Intervallo di riconnessione       | 1 s    | telefono | dopo una caduta non voluta, `HELLO` ogni secondo finché l'utente non disconnette |
| Tentativi di PIN prima del blocco | 5      | PC       | consecutivi, per UUID                                                            |
| Durata del blocco                 | 5 min  | PC       | per UUID, non salvato su disco                                                   |
| Telefoni contemporanei            | 4      | PC       | oltre: `REJECT` "server pieno"                                                   |

Il `KEEPALIVE` periodico del PC (e non solo in risposta) serve al telefono per accorgersi che il PC è
sparito anche mentre trasmette audio, quando non manda `KEEPALIVE` propri.

## Sequenza tipica

```
telefono                         PC
   | HELLO (uuid, pin, preset)    |
   |----------------------------->|  PIN ok, posto libero
   |              WELCOME (slot)  |
   |<-----------------------------|
   | AUDIO seq=0, 1, 2 …          |  ogni 10 ms
   |----------------------------->|
   |                  KEEPALIVE   |  ogni 500 ms
   |<-----------------------------|
   | BYE                          |  "Disconnetti"
   |----------------------------->|
```
