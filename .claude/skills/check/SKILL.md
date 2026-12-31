---
name: check
description: Lance toutes les vérifications de la CI de Haven-io en local avant une pull request ou une version (firmware des 3 cartes sans avertissement, tests unitaires, cppcheck, interface web, OpenAPI, documentation). À utiliser pour « vérifie tout », « lance les tests », avant d'ouvrir ou de mettre à jour une PR, et avant de taguer une version.
---

# Tout vérifier comme la CI

Chaque étape doit réussir. On ne dit « tout est vert » que si on a vu chaque résultat ; une étape sautée se signale.

## 1. Firmware (dans WSL Ubuntu)
`scripts/firmware_check.sh` (ce dossier) copie `platformio.ini` et `firmware/` sous `~/haven-check`, puis :
- construit les 3 cartes (`HeltecLoraV2ESP32`, `LilyGoLoraESP32`, `LilyGoT3S3`) et compte les avertissements (il en faut **0**, sur tout le journal) ;
- lance les tests unitaires (`pio test -e native`) ;
- lance cppcheck avec les options de la CI.

Depuis Windows (PowerShell) :
```
$o = wsl -d Ubuntu -- bash /mnt/<lecteur>/<chemin du dépôt>/.claude/skills/check/scripts/firmware_check.sh 2>&1; $o | Out-String
```
Dernière ligne attendue : `ALL FIRMWARE CHECKS PASSED`. Noter aussi la place utilisée par chaque carte (lignes `Flash:`) : si elle change nettement, mettre à jour CLAUDE.md.

Seulement si le code C++ a beaucoup changé : clang-tidy, `pio check -e HeltecLoraV2ESP32 --skip-packages` (comparer le nombre de remarques avec `develop` : il ne doit pas monter).

## 2. Interface web (dans `web/`)
- `npm run lint` : 0 erreur (les avertissements déjà là sont tolérés, pas les nouveaux).
- `npm test` : tous les tests passent.
- `npm run build` : réussit (il réécrit `firmware/data/web_interface_data/`, ne jamais toucher ce dossier à la main).
- Promesses : chaque promesse a `await`, `.catch(...)` ou `void` (sinon SonarQube bloque la PR, règle S9383).

## 3. API
`node .github/scripts/check_openapi.mjs` depuis la racine : `OK: N operations`. Si une route de `web_server.cpp` a changé, `docs/openapi.yaml` doit avoir changé aussi.

## 4. Documentation
`bash .claude/skills/check/scripts/docs_check.sh` (Git Bash ou WSL ; `npm ci` dans `docs/` une fois) : copie la doc dans un dépôt Git temporaire et lance Antora avec `--log-failure-level=warn`. Attendu : `DOCS OK`.
Vérifier aussi à la main que chaque page modifiée l'a été **en FR et en EN** (mêmes noms de fichiers).

## 5. Ce que la CI ne voit pas
- Ligne « // Modified by sqidram (année) for Haven-io: … » en tête de chaque fichier de code modifié.
- Rien en dur, rien de mort (CLAUDE.md) ; aucun mot de passe, clé ou jeton dans le code, `firmware/data/` ou `web/`.
- Modification visible : doc FR + EN, `fork.adoc`, `CHANGELOG.md` (`## [Unreleased]`, en anglais).
- Bibliothèque ajoutée ou montée : `THIRD-PARTY-LICENSES.md`.
- README : les 7 langues ensemble.
- Nombre de tests cité dans CLAUDE.md à jour s'il a changé.

## Compte rendu
Un tableau court : étape, résultat (nombre de tests, avertissements, place des cartes). Une étape en échec : montrer la sortie utile et ne pas annoncer que tout passe.
