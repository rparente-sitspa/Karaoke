# Come contribuire

## Preparazione

```powershell
nvm use (Get-Content .nvmrc)   # nvm-windows non legge .nvmrc da solo
npm install                    # installa anche gli hook di Git
```

Per compilare PC e Android servono gli strumenti elencati nel [README](README.md#prerequisiti).

> Conviene clonare il repository **fuori da OneDrive**: la sincronizzazione blocca le cartelle di build
> di Gradle (`Unable to delete directory …`, `AccessDeniedException`). Se il repository deve restare in
> OneDrive, sposta le build Android altrove aggiungendo a `android/local.properties`:
>
> ```properties
> karaoke.buildRoot=C:/Users/<utente>/AppData/Local/KaraokeMic/gradle-build
> ```
>
> L'APK finisce allora in `<buildRoot>/app/outputs/apk/debug/`. Dopo un blocco: `.\gradlew.bat --stop`,
> cancella `android/app/build` e rilancia la build.

## Flusso di lavoro

1. Ogni modifica parte da una issue.
2. Crea un branch breve da `main`: `feat/descrizione` o `fix/descrizione`.
3. Apri una pull request verso `main` e chiedi una review.
4. Il merge avviene solo con CI verde e almeno un'approvazione (squash merge).

## Messaggi di commit e titoli delle PR

Seguiamo [Conventional Commits](https://www.conventionalcommits.org/it/), con la descrizione in
minuscolo dopo i due punti. Con lo squash merge, il titolo della PR diventa il commit su `main` e
decide la versione:

| Tipo                              | Esempio                                     | Effetto sulla versione |
| --------------------------------- | ------------------------------------------- | ---------------------- |
| `fix:`                            | `fix: evita il click al rientro dell'audio` | patch (1.0.0 → 1.0.1)  |
| `feat:`                           | `feat: aggiunge il muto per telefono`       | minor (1.0.0 → 1.1.0)  |
| `feat!:` o `BREAKING CHANGE:`     | `feat!: nuova versione del protocollo`      | major (1.0.0 → 2.0.0)  |
| `docs:`, `chore:`, `ci:`, `test:` | `docs: aggiorna il README`                  | nessuna release        |

## Formattazione

Gli hook di Git formattano da soli i file in stage:

- Markdown, JSON e YAML con Prettier;
- C e C++ con `clang-format` (regole in `.clang-format`). Lo script lo cerca nel PATH e poi
  nell'installazione di Visual Studio (componente "Strumenti C++ Clang"); se non lo trova avvisa e
  salta la formattazione senza bloccare il commit.

Il Kotlin non viene controllato dagli hook (Gradle è troppo lento): lancia `ktlintCheck` prima della PR,
oppure `ktlintFormat` per correggere in automatico.

## Prima di aprire una PR

```powershell
npm run lint                                 # Prettier ed ESLint
cd pc; ctest --preset debug; cd ..           # unit test del PC (dopo la build)
cd android; .\gradlew.bat ktlintCheck; cd .. # stile Kotlin
```
