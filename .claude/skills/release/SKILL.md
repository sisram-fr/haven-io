---
name: release
description: Publie une version de Haven-io, release candidate (x.y.z-rc.N) ou version finale (x.y.z) : CHANGELOG, pull request develop → main, tag, suivi du workflow et vérification des fichiers publiés. À utiliser pour « prépare la release », « sors une rc », « publie la 0.3.0 », « tague la version ».
---

# Publier une version

Chemin unique : `develop` → pull request vers `main` → tag annoté sur le commit de fusion de `main` → le workflow `build_and_release.yml` construit et publie. Une rc et une finale suivent les mêmes étapes ; seul le numéro change.

## Règles
- **Accord explicite de l'utilisateur** avant chaque action visible : push, ouverture et fusion des PR, et surtout **le tag** (un tag `v*` n'est jamais déplacé ni supprimé : une erreur se corrige avec un nouveau numéro, par exemple `-rc.N+1`). Un « fais tout » de l'utilisateur pour cette version vaut accord pour toute la suite de cette version, pas pour la suivante.
- Messages de commit, titres et textes de PR, CHANGELOG : **en anglais**. Pas de ligne `Co-Authored-By` ni `Claude-Session` dans les commits ; le texte d'une PR finit par les lignes « Generated with Claude Code » de la session.
- Le mot « master » n'est jamais utilisé.
- Le dossier local n'est pas un clone Git : travailler dans un clone à jour de `sisram-fr/haven-io` (dans le dossier temporaire de la session), après y avoir recopié les fichiers modifiés en local.

## Étapes
1. **Vérifier `develop`** : toutes les PR prévues sont fusionnées ; `firmware/VERSION` = `x.y.z` (sans `-rc`) et `info.version` de `docs/openapi.yaml` = la même valeur ; lancer le skill `/check` sur `develop` (tout doit passer).
2. **CHANGELOG** (branche partant de `develop`, puis PR vers `develop`) :
   - Première rc : remplacer `## [Unreleased]` par `## [Unreleased]` vide puis `## [x.y.z] - <date du jour>` contenant `### New in x.y.z-rc.N` et les sections `### Added / Changed / Fixed / Security…` déplacées dessous.
   - rc suivante : ajouter `### New in x.y.z-rc.N` en tête de `## [x.y.z]` avec ce qui a été ajouté depuis ; un défaut trouvé pendant les essais d'une rc va sous `### Fixed (found while testing x.y.z-rc.N)`.
   - Finale : mettre la date du jour sur `## [x.y.z]` ; rien d'autre à déplacer si tout est déjà sous cette section.
   - Commit : `Changelog: pending changes become part of x.y.z (rc.N)` (ou `(final)`). Le workflow prend comme texte de la release la section `## [x.y.z]` : elle doit exister.
3. **Pull request `develop` → `main`** : titre `Release x.y.z-rc.N` (ou `Release x.y.z`), fusion **merge** seulement (pas squash ni rebase). Attendre la CI (4 étapes + SonarQube).
4. **Tag** (après accord) sur le commit de fusion de `main` :
   ```
   git fetch origin && git tag -a vx.y.z-rc.N -m "Haven-io x.y.z-rc.N" origin/main && git push origin vx.y.z-rc.N
   ```
   Vérifier avant le push que `origin/main` est bien le commit de fusion de la PR de l'étape 3.
5. **Suivre le workflow** : `gh run list --workflow build_and_release.yml -L 1`, puis `gh run watch <id>`. Il échoue si le tag ne correspond pas à `firmware/VERSION`, s'il manque la section du CHANGELOG, ou si un firmware ne porte pas le numéro du tag. Une rc est publiée en *pre-release*, une finale en *Latest*.
6. **Vérifier la release** : `bash .claude/skills/release/scripts/verify_release.sh vx.y.z-rc.N` (Git Bash ou WSL). Il télécharge les fichiers dans un dossier vide et contrôle `SHA256SUMS`, l'attestation de chaque `.bin` et le numéro dans chaque firmware. Attendu : `RELEASE … VERIFIED`.
7. **Essai sur la carte** (si l'utilisateur le veut) : skill `/flash` avec la version publiée ; le journal doit afficher `Firmware version: x.y.z-rc.N`.
8. **Après une version finale** : sur une branche depuis `develop`, monter `firmware/VERSION` et `info.version` de `docs/openapi.yaml` à la version suivante (par défaut `x.(y+1).0`, demander si doute), garder `## [Unreleased]` vide, PR vers `develop`. Proposer un texte d'annonce si l'utilisateur en veut un (liens vérifiés : release `https://github.com/sisram-fr/haven-io/releases/tag/<tag>`, doc `https://sisram-fr.github.io/haven-io/haven-io/<en|fr>/<page>.html`).

## Compte rendu
Numéro publié, liens de la PR et de la release, résultat du workflow et de `verify_release.sh`, et ce qui reste (essai sur la carte, montée de version).
