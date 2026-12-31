---
name: flash
description: Installe une version de Haven-io sur une carte branchée en USB (version construite en local ou version publiée sur GitHub) sans perdre les volets, leurs clés ni leurs compteurs. À utiliser pour « flasher », « installer la dernière version sur la carte », « mettre la carte en rc.N », ou avant un essai sur la carte.
---

# Flasher une carte sans perdre ses volets

Les fichiers des volets (`1W.json` : clés et compteurs `sequence`, `RemoteMap.json`, `Cozy2W.json`, `sysTable.json`) n'existent **que sur la carte**. Une image construite ou publiée les contient **vides**. On relit donc toujours la carte avant d'écrire, et on remet ses propres fichiers dans la nouvelle image.

## Règles
- Ne jamais flasher un système de fichiers sans y avoir remis les fichiers des volets **lus sur la carte juste avant** (pas une ancienne sauvegarde : des compteurs plus anciens font refuser les ordres par les volets).
- Lire ou écrire la mémoire **redémarre la carte** (volets « indisponibles » ~30 s dans Home Assistant). Avant : vérifier qu'aucun volet ne bouge (état `opening` / `closing` dans Home Assistant, ou demander). Ne jamais commander un volet sans que l'utilisateur le demande.
- Le mot de passe web est tapé par l'utilisateur, jamais par l'assistant.
- La sauvegarde lue contient les clés des volets : la garder hors du dépôt (dossier temporaire de la session), et dire à l'utilisateur où elle est.
- Si la carte plante en boucle après un flash : remettre tout de suite le firmware d'avant (gardé avant d'écrire), puis chercher la cause.

## Outils
- esptool de PlatformIO : `<python de PlatformIO> <packages>/tool-esptoolpy/esptool.py` (sous Windows : `%USERPROFILE%\.platformio\penv\Scripts\python.exe` et `%USERPROFILE%\.platformio\packages\tool-esptoolpy\esptool.py`). Vitesse `460800` (921600 échoue en lecture).
- `scripts/fs_tool.py` (ce dossier) : `list`, `extract`, `rebuild`. Il faut le paquet Python `littlefs-python` (`pip install --target <dossier temporaire> littlefs-python`, puis `HAVEN_LFS_LIB=<ce dossier>`). Toujours lancer Python avec `-I`. `rebuild` refuse une image de carte sans volet (une image de release prise par erreur) ; `HAVEN_ALLOW_NO_BLIND=1` seulement pour une carte qui n'a encore aucun volet.
- `scripts/listen.py <port> <journal> [secondes]` : journal série **sans redémarrer** la carte (DTR/RTS à faux), à lancer en arrière-plan. Un seul programme à la fois peut ouvrir le port : arrêter l'écoute avant esptool.
- mklittlefs ne relit pas un système de fichiers réécrit par la carte : passer par `fs_tool.py`.

## Adresses (tables de partitions de `platformio.ini`)
| Carte | Puce (`--chip`) | Firmware | Système de fichiers (adresse, taille) | NVS |
|---|---|---|---|---|
| `LilyGoLoraESP32` (`no_ota.csv`) | `esp32` | `0x10000` | `0x210000`, `0x1E0000` | `0x9000`, `0x5000` |
| `LilyGoT3S3` (`no_ota.csv`) | `esp32s3` | `0x10000` | `0x210000`, `0x1E0000` | `0x9000`, `0x5000` |
| `HeltecLoraV2ESP32` (table par défaut, OTA) | `esp32` | `0x10000` | `0x670000`, `0x180000` | `0x9000`, `0x5000` |

Pour vérifier une table : `python gen_esp32part.py .pio/build/<carte>/partitions.bin` (`gen_esp32part.py` est dans `framework-arduinoespressif32/tools/`).
Heltec : si elle a déjà été mise à jour par le Wi-Fi, elle peut démarrer sur `app1` ; pour qu'elle prenne le firmware écrit en `0x10000`, effacer aussi `otadata` (`erase_region 0xe000 0x2000`).

## Étapes
1. **Choisir les fichiers.**
   - Version locale : construire dans WSL (voir CLAUDE.md, « Compiler le firmware ») ; firmware = `.pio/build/<carte>/firmware.bin` ; données = `firmware/data` (après `npm run build` dans `web/` si l'interface a changé).
   - Version publiée : `gh release download <tag> -R sisram-fr/haven-io -p '<carte>_firmware.bin' -p '<carte>_filesystem.bin' -p SHA256SUMS` dans un dossier vide, puis `sha256sum -c SHA256SUMS --ignore-missing` et `gh attestation verify <fichier> --repo sisram-fr/haven-io` (les deux doivent réussir), puis `fs_tool.py extract <carte>_filesystem.bin <dossier>/data`.
2. **Vérifier qu'aucun volet ne bouge.**
3. **Sauvegarder la carte** : `read_flash <adresse FS> <taille FS> fs_board.bin`, `read_flash 0x9000 0x5000 nvs_board.bin`, et le firmware actuel (`read_flash 0x10000 <taille app> app_before.bin`) pour pouvoir revenir en arrière. `fs_tool.py list fs_board.bin` : noter les volets et leurs compteurs.
4. **Construire l'image** : `fs_tool.py rebuild fs_board.bin <données> fs_new.bin`. Elle doit dire `device files kept: True` et lister les mêmes volets et compteurs qu'à l'étape 3.
5. **Flasher** : `write_flash -z 0x10000 <firmware.bin> <adresse FS> fs_new.bin` (firmware seul : sans la seconde paire ; les fichiers de la carte ne sont alors pas touchés). Les deux lignes `Hash of data verified.` doivent apparaître.
6. **Vérifier** (écoute série lancée juste après le flash) :
   - `Firmware version: <numéro attendu>` (une version publiée ne doit pas finir par `-dev`), `Loaded N x 1W remotes` (même N qu'avant), connexion Wi-Fi et MQTT, aucun `abort()` ni `Boot reset reason: crash` pendant quelques minutes ;
   - dans Home Assistant : volets revenus avec leurs positions d'avant, version installée de l'entité *Firmware* ;
   - après un nouveau système de fichiers : *Réglages → Système → Vider le cache de l'interface* si le navigateur montre l'ancienne interface.
7. **Rendre compte** : ce qui a été flashé, les vérifications faites, et le chemin complet de la sauvegarde (elle contient les clés).
