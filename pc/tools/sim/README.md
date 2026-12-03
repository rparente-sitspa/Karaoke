# Simulatore di telefono (`phone_sim`)

Si collega all'app PC come farebbe l'app Android e invia audio. Serve per provare il PC senza
telefoni, e nei test di integrazione (libreria `karaoke_sim`).

Comportamento, come l'app:

- invia `HELLO` (UUID casuale, PIN, nome, preset) ogni 500 ms; se non riceve risposta entro 3 s
  mostra "PC non raggiungibile";
- con `WELCOME` passa a "Connesso" e invia un blocco `AUDIO` da 480 campioni ogni 10 ms;
- con `REJECT` (PIN errato, server pieno, bloccato, versione) mostra il motivo e si ferma;
- se il PC non manda niente per 3 s (né `KEEPALIVE` né altro), o risponde `REJECT NotConnected`,
  passa a "Riconnessione…" e ripete `HELLO` ogni secondo; alla ripresa la sequenza riparte da 0;
- alla chiusura (fine di `--seconds` o Ctrl+C) invia `BYE`.

## Compilazione

Il target `phone_sim` si compila con il resto del progetto PC:

```powershell
cmake --preset debug
cmake --build --preset debug --target phone_sim
.\build\debug\Debug\phone_sim.exe --help
```

## Opzioni

| Opzione              | Predefinito   | Significato                                                      |
| -------------------- | ------------- | ---------------------------------------------------------------- |
| `--ip <indirizzo>`   | `127.0.0.1`   | IP del PC                                                        |
| `--port <n>`         | `47820`       | porta UDP del PC                                                 |
| `--pin <4 cifre>`    | `0000`        | PIN di sessione                                                  |
| `--name <testo>`     | `Simulatore`  | nome mostrato nella finestra (con `--count` si aggiunge 1, 2, …) |
| `--preset <p>`       | `unprocessed` | `unprocessed`, `voice` o `generic`                               |
| `--tone <Hz>`        | `440`         | tono sinusoidale (con `--count` ogni telefono è +25% più acuto)  |
| `--amplitude <0..1>` | `0.3`         | ampiezza del tono                                                |
| `--wav <file>`       | —             | WAV PCM 16 bit mono 48 kHz, ripetuto in ciclo, al posto del tono |
| `--loss <%>`         | `0`           | pacchetti audio non inviati (la sequenza avanza comunque)        |
| `--jitter <ms>`      | `0`           | ritardo casuale 0…ms per pacchetto; può scambiarne l'ordine      |
| `--drift <ppm>`      | `0`           | clock del telefono più veloce (+) o più lento (−)                |
| `--seconds <n>`      | fino a Ctrl+C | durata, poi `BYE`                                                |
| `--count <n>`        | `1`           | telefoni simulati in parallelo, ognuno con il proprio UUID       |
| `--seed <n>`         | `1`           | seme per perdite e jitter (riproducibilità)                      |
| `--uuid <32 hex>`    | casuale       | UUID fisso, per ritrovare nome e volume salvati al riavvio       |

Codice di uscita: `0` se tutti i telefoni si sono collegati, `1` se almeno uno è stato rifiutato
o non ha raggiunto il PC, `2` per opzioni non valide.

## Esempi

```powershell
# Un telefono con un tono a 440 Hz per 30 secondi
phone_sim --pin 4821 --seconds 30

# Quattro telefoni su rete disturbata: 5% di perdite, 20 ms di jitter, clock +150 ppm
phone_sim --ip 192.168.1.20 --pin 4821 --count 4 --loss 5 --jitter 20 --drift 150

# Quinto telefono: deve ricevere "Server pieno"
phone_sim --pin 4821 --count 5

# Voce registrata
phone_sim --pin 4821 --wav voce_48k_mono.wav --preset voice
```
