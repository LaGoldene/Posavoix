# Posavoix

Studio d'enregistrement gratuit et libre pour Windows : pose ta voix sur un beat, sur autant de pistes que tu veux.

![Posavoix pendant le tutoriel](assets/capture.png)

## Télécharger

[Dernière version](../../releases/latest), pour Windows 10 et 11 (64 bits). Ouvre le fichier zip, sors `Posavoix.exe` où tu veux, et lance-le :
il n'y a rien à installer.

Windows peut afficher « Windows a protégé votre ordinateur » : le programme n'a pas de signature payante, et Windows ne le connaît pas encore.
Pour vérifier ton fichier, compare son empreinte SHA-256 à celle de la page de téléchargement. Tu peux aussi le compiler toi-même (voir plus bas).

## Ce qu'il sait faire

- Importer un beat (MP3, WAV, FLAC, OGG, AIFF, WMA) et enregistrer sa voix dessus, avec correction du décalage
- Pistes sans limite fixée, à renommer et à colorer : volume, gauche/droite, muet, solo
- Effets sur chaque piste, dans l'ordre qu'on veut : anti-bruit, autotune, égaliseur, compresseur, delay, reverb, et tes plugins VST3
- Montage : couper, raccourcir, fondus, copier, coller, dupliquer, volume de chaque clip
- Presets : 8 prêts à l'emploi, les tiens, et ceux des autres dans une bibliothèque en ligne
- Export en WAV 24 bits, avec la fin des échos et de la reverb

L'autotune ne retarde la voix que de 9 ms. Les instruments VST3 ne sont pas pris en charge, seulement les effets.

## Tutoriel

Au premier lancement, un panneau à droite propose d'apprendre Posavoix en faisant un premier morceau : micro, musique, voix, écoute, preset,
effet, annulation, fichier final. Il entoure le bouton à cliquer et coche ce qui est fait. La croix le ferme à tout moment, et
« Aide », puis « Tutoriel », le rouvre là où il s'est arrêté. Il se fait toujours dans un projet neuf : les autres projets ne changent pas.

## Raccourcis

La liste complète, clavier et souris, est dans le studio : touche F1, ou « Aide » puis « Raccourcis ».

| Touche | Action |
|---|---|
| Espace | Lecture / arrêt |
| R | Enregistrer |
| Début | Revenir au début |
| S | Couper le clip au curseur |
| F | Montrer ou cacher les effets de la piste |
| Ctrl+D | Dupliquer le clip à la suite |
| Ctrl+C, Ctrl+V | Copier le clip, le coller au curseur |
| Suppr, Retour arrière | Supprimer le clip |
| Ctrl+Z, Ctrl+Y | Annuler, rétablir |
| Ctrl+S | Enregistrer le projet |
| Ctrl+N, Ctrl+O | Nouveau projet, ouvrir un projet |
| Ctrl+I, Ctrl+E | Importer, exporter |
| F1 | Montrer ou cacher la liste des raccourcis |

À la souris : tirer un clip le déplace, tirer un bord le raccourcit, tirer un des deux points du haut fait un fondu.
Alt coupe l'aimant. Clic droit sur un clip : toutes les actions.

L'anti-bruit retarde le son de 31 ms. Ce retard est corrigé à la lecture, dans les prises et dans l'export, mais on l'entend
avec « S'entendre » : mieux vaut éteindre cet effet pendant qu'on chante.

## Presets

Un preset est un fichier `.studiopreset` rangé dans `Documents\Posavoix\Presets` (ou `Documents\Studio Musique\Presets` si tu as connu
le logiciel sous son ancien nom). Pour en recevoir un : bouton « Presets »,
« Importer un preset reçu… », ou le déposer sur le panneau d'effets. Si un plugin VST3 du preset manque sur le PC, le studio le dit
et charge le reste.

## Bibliothèque en ligne

Bouton « Presets », « Bibliothèque en ligne… ». « Essayer » met le preset sur la piste choisie (Ctrl+Z pour revenir), « Garder » le range
sur ton PC. Pour partager : « Partager en ligne les effets de cette piste… ». Partager à nouveau sous le même nom met le preset à jour.

- Ce que tu partages est public : pseudo, nom, description et réglages. Ta voix et tes projets ne sont jamais envoyés.
- Il n'y a pas de compte. La première fois, le studio crée une clé secrète qui reste sur ton PC, chiffrée par Windows. Elle seule permet de
  modifier ou de supprimer tes presets : si tu changes de PC ou réinstalles Windows, tu ne pourras plus le faire toi-même.
- Le studio ne contacte le serveur que si tu ouvres la bibliothèque ou si tu partages.
- Un preset qui règle un plugin VST3 demande ton accord avant d'être appliqué : ces réglages-là, seul le plugin sait les lire.

Le serveur et ses règles de sécurité sont décrits dans [serveur/README.md](serveur/README.md).

## Plugins VST3

« Ajouter un effet », puis « Chercher mes plugins VST3 ». Chaque plugin est essayé dans un programme séparé : s'il plante ou s'il
reste bloqué plus de 45 secondes pendant la recherche, il est mis de côté et le studio continue. Une fois sur une piste, un plugin
tourne dans le studio lui-même.

## Compiler

Il faut Visual Studio Build Tools 2022 (C++), CMake et git. Ce script télécharge Tracktion Engine, JUCE, le SDK ASIO et RNNoise dans `.deps/`,
aux versions exactes utilisées ici (environ 230 Mo) :

```powershell
powershell -ExecutionPolicy Bypass -File dependances.ps1
```

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
```

```powershell
cmake --build build --config Release --parallel
```

L'option CMake `STUDIO_LIBRARY_URL` donne l'adresse de la bibliothèque en ligne. Vide, le studio marche sans elle.

Options de vérification, chacune écrit ses résultats dans `<dossier>` (vidé avant chaque test) :

- `"Posavoix.exe" --selftest <dossier>` : moteur, avec une carte son simulée
- `"Posavoix.exe" --selftest-effets <dossier>` : son de chaque effet, mesuré
- `"Posavoix.exe" --selftest-montage <dossier>` : montage et effets dans un projet
- `"Posavoix.exe" --selftest-plugins <dossier>` : presets et plugins VST3
- `"Posavoix.exe" --selftest-ui <dossier>` : interface, avec des images
- `"Posavoix.exe" --selftest-ligne <dossier>` : bibliothèque en ligne, contre un serveur d'essai sur ce PC (voir [serveur/README.md](serveur/README.md))
- `"Posavoix.exe" --selftest-tutoriel <dossier>` : tout le tutoriel, dans la plus petite fenêtre, en cliquant sur ce qu'il entoure
- `"Posavoix.exe" --diagnostic-audio <dossier>` : vraie carte son, en silence

Les tests `plugins` et `ui` ont besoin de trois petits plugins d'essai (un normal, un qui plante, un qui reste bloqué) :

```powershell
cmake -S tests/plugins-essai -B build/plugins-essai -G "Visual Studio 17 2022" -A x64
```

```powershell
cmake --build build/plugins-essai --config Release
```

Copier ensuite `Essai Gain.vst3` et `Essai Plante.vst3` dans `plugins-essai/normaux`, et `Essai Lent.vst3` dans `plugins-essai/lent`,
à côté de `<dossier>`.

## Licence

AGPL v3 ou ultérieure, voir [LICENSE](LICENSE). Utilise JUCE (AGPL v3), Tracktion Engine (GPL v3 ou ultérieure), les SDK ASIO et VST3 (GPL v3),
RNNoise (BSD) et d'autres bibliothèques libres : leurs licences sont dans [licences/bibliotheques.txt](licences/bibliotheques.txt).
ASIO et VST sont des marques de Steinberg Media Technologies GmbH.
