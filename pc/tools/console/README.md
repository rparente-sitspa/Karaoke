# Console del PC (`karaoke_console`)

L'app PC senza finestra: rete, mix e uscita WASAPI, con comandi da tastiera. Serve a provare
l'uscita audio (gruppo 7) con il simulatore finché non c'è la finestra (gruppo 8).

```powershell
cmake --build --preset release --target karaoke_console phone_sim
.\build\release\Release\karaoke_console.exe --pin 4821
```

| Opzione           | Significato                         |
| ----------------- | ----------------------------------- |
| `--port <n>`      | porta UDP (predefinita 47820)       |
| `--pin <4 cifre>` | PIN di sessione (predefinito 0000)  |
| `--tone <Hz>`     | tono di prova acceso all'avvio      |
| `--level <0..1>`  | ampiezza del tono (predefinita 0.2) |
| `--log <file>`    | scrive il log anche su file         |

Comandi (scrivi e premi Invio): `l` elenco delle uscite, `0` predefinita di Windows, `<n>` uscita
numero n, `t` tono di prova acceso/spento, `s` stato di uscita e telefoni, `q` esci.

All'avvio il log riporta l'uscita aperta, se è stato usato `IAudioClient3` o il ripiego
`IAudioClient`, il periodo effettivo, il formato del dispositivo e se MMCSS "Pro Audio" è attivo.

## Verifiche manuali del gruppo 7

**7.1 – Uscita condivisa.** Fai partire musica da un'altra app (es. il browser) sulla stessa uscita,
poi avvia la console con `--tone 440`. Si devono sentire insieme la musica e il tono, senza
interruzioni né crepitii. Controlla nel log il periodo effettivo.

**7.2 – Formato del dispositivo.** In Impostazioni audio di Windows → proprietà del dispositivo →
Avanzate, imposta 44100 Hz (e, se possibile, 16 o 24 bit). Avvia con `--tone 440` e confronta a
orecchio con un tono di riferimento a 440 Hz (es. un accordatore online, o la stessa prova a 48000
Hz): l'altezza deve essere uguale. Il log deve riportare "44100 Hz".

**7.3 – Cambio uscita e ripiego.** In un secondo terminale avvia un telefono simulato:

```powershell
.\build\release\Release\phone_sim.exe --pin 4821
```

- con `l` e poi il numero, passa a un'altra uscita mentre il tono del simulatore suona: il suono deve
  spostarsi entro un secondo, e la console non deve scrivere "Telefono 1 scollegato";
- scegli delle cuffie USB (o Bluetooth), poi scollegale: il suono deve continuare sull'uscita
  predefinita di Windows, e la console deve mostrare l'elenco aggiornato;
- con `0` (predefinita) cambia l'uscita predefinita dalle impostazioni di Windows: la console la
  segue.

Con `s` controlla che durante queste prove il telefono resti collegato e che "mascherati" cresca
al massimo di qualche blocco a ogni cambio.
