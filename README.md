# Posavoix

Studio d'enregistrement gratuit et libre pour Windows : pose ta voix sur un beat, sur autant de pistes que tu veux.

![Un morceau dans Posavoix, avec le panneau des sons et l'autotune](assets/capture.png)

## Télécharger

[Dernière version](../../releases/latest), pour Windows 10 et 11 (64 bits). Ouvre le fichier zip, sors `Posavoix.exe` où tu veux, et lance-le :
il n'y a rien à installer.

Windows peut afficher « Windows a protégé votre ordinateur » : le programme n'a pas de signature payante, et Windows ne le connaît pas encore.
Pour vérifier ton fichier, compare son empreinte SHA-256 à celle de la page de téléchargement. Tu peux aussi le compiler toi-même (voir plus bas).

## Ce qu'il sait faire

- Importer un beat (MP3, WAV, FLAC, M4A, AAC, OGG, AIFF, WMA, ou le son d'une vidéo MP4) et enregistrer sa voix dessus, avec correction du décalage
- Pistes sans limite fixée, à renommer et à colorer : volume, gauche/droite, muet, solo
- Effets sur chaque piste, dans l'ordre qu'on veut : anti-bruit, autotune, égaliseur, compresseur, delay, reverb, et tes plugins VST3
- Tonalité et vitesse (BPM) du beat trouvées toutes seules, toujours modifiables à la main ; l'autotune suit la tonalité
- Métronome, décompte avant d'enregistrer, et lecture en boucle d'un passage
- 71 sons libres de droits dans le studio : montées, impacts, souffles, batterie, ambiances…
- Montage : couper, raccourcir, fondus, copier, coller, dupliquer, volume de chaque clip
- Presets : 8 prêts à l'emploi, les tiens, et ceux des autres dans une bibliothèque en ligne
- Export en WAV 24 bits ou en MP3 (320 kbit/s), avec la fin des échos et de la reverb, et un avertissement si quelque chose cloche
- Travail mis à l'abri pendant que tu travailles : après un plantage ou une coupure de courant, le studio propose de le récupérer, prise en cours comprise

L'autotune ne retarde la voix que de 9 ms. Les instruments VST3 ne sont pas pris en charge, seulement les effets.

## Tutoriel

Au premier lancement, un panneau à droite propose d'apprendre Posavoix en faisant un premier morceau : micro, musique, voix, écoute, preset,
effet, annulation, fichier final. Il entoure le bouton à cliquer et coche ce qui est fait. La croix le ferme à tout moment, et
« Aide », puis « Tutoriel », le rouvre là où il s'est arrêté. Il se fait toujours dans un projet neuf : les autres projets ne changent pas.

## Enregistrer sa voix

Touche R, ou le rond rouge. Si aucune piste n'est prête, Posavoix en choisit une : ta voix ne remplace jamais un beat ou un son importé.
Une nouvelle prise remplace seulement l'ancienne prise au même endroit, et Ctrl+Z la ramène.

- **Décompte** (D) : quatre clacs, puis la prise commence au curseur. Ce que le micro entend pendant les clacs n'est pas gardé.
- **Métronome** (M) : un clac à chaque temps, calé sur le beat. On ne l'entend ni dans la prise (avec un casque), ni dans l'export.
- **Boucle** (L) : le passage se répète. Tire les bords de la barre orange, tout en haut, pour le choisir. La boucle attend la fin des prises.
- **Micro muet** : si rien n'arrive du micro, un message le dit au bout de trois secondes, et la prise continue.
- **Casque ou micro débranché** pendant une prise : la prise s'arrête, et ce qui était déjà enregistré est gardé.

## Vitesse (BPM)

Quand tu importes un beat, Posavoix cherche aussi sa vitesse, ou la lit dans le nom du fichier (« Dark trap 142 BPM.mp3 »). Elle règle le métronome,
le décompte et les échos. Clique sur « BPM » pour l'écrire, taper le rythme, ou la diviser et la multiplier par deux : un morceau lent peut être
trouvé deux fois trop rapide. « À vérifier » veut dire que Posavoix hésite : allume le métronome et écoute. Cette recherche a surtout été
mesurée sur des sons fabriqués pour les essais, pas sur une grande collection de vrais morceaux.

## Ne rien perdre

- Quelques secondes après chaque changement, une copie de secours est écrite dans le dossier `Secours` du projet. La prise en cours s'écrit au fur et à mesure.
  Après un plantage, « Récupérer mon travail » remet tout, et la version que tu avais enregistrée reste disponible.
- Un projet ou un export s'écrit d'abord à côté, puis prend la place de l'ancien : une annulation, un plantage ou un disque plein ne touche pas à l'ancien fichier.
- Si un son a été déplacé, renommé ou effacé, le projet s'ouvre quand même et dit lequel manque. Montre un dossier : Posavoix y cherche le son et le
  recopie dans le projet. S'il hésite entre deux fichiers, il te demande. Si c'est tout le projet qui a bougé, il le cherche tout seul.
- Pour déplacer ou copier un projet, prends tout son dossier : les sons sont dedans.

## Tonalité

Quand tu importes un beat, Posavoix cherche sa tonalité et l'écrit dans l'afficheur du haut. L'autotune la suit, même si le morceau change
de tonalité en route. Clique sur « Tonalité » (ou touche T) pour voir ce qui a été trouvé, écouter l'accord, choisir une autre tonalité,
ou placer un changement au curseur. Ton choix passe toujours avant l'analyse.

Une tonalité ne se devine pas à tous les coups, surtout entre une tonalité majeure et sa relative mineure. Posavoix dit donc à quel point il est sûr.
Sur 141 vrais morceaux qui n'ont pas servi au réglage, tous styles mélangés :

| Ce qu'affiche Posavoix | Morceaux | Tonalité exacte | Bonnes notes (relatif compris) |
|---|---|---|---|
| Sûr | 22 | 95 % | 100 % |
| Notes sûres | 3 | 67 % | 100 % |
| Probable | 37 | 73 % | 89 % |
| À vérifier (rien n'est appliqué) | 78 | 45 % | 56 % |
| Tous (dont 1 sans réponse) | 141 | 60 % | 72 % |

Les morceaux en majeur sont mieux reconnus (69 %) que les morceaux en mineur (52 %). Les réglages viennent de morceaux de la Free Music Archive
(jeu de données FMA) dont la tonalité est connue. Aucun de ces morceaux n'est dans Posavoix. Tout se calcule sur ton PC : rien n'est envoyé.

## Sons

Bouton « Sons » (ou touche B). Un clic fait écouter un son, un double-clic le pose au curseur, et on peut le tirer sur une piste.
La recherche comprend aussi les mots anglais (riser, whoosh, kick…), et l'étoile garde un son dans les favoris.
Les sons sont dans le logiciel : ils marchent sans internet.

Ils sont fabriqués par calcul par [outils/sons.py](outils/sons.py), et libres de tout usage (CC0), même dans un morceau vendu :
voir [licences/sons.txt](licences/sons.txt).

## Raccourcis

La liste complète, clavier et souris, est dans le studio : touche F1, ou « Aide » puis « Raccourcis ».

| Touche | Action |
|---|---|
| Espace | Lecture / arrêt |
| R | Enregistrer |
| Début | Revenir au début |
| S | Couper le clip au curseur |
| F | Montrer ou cacher les effets de la piste |
| B | Montrer ou cacher les sons |
| T | Montrer ou cacher la tonalité du projet |
| L | Répéter un passage en boucle, ou arrêter |
| M | Allumer ou éteindre le métronome |
| D | Décompte avant d'enregistrer, ou non |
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
- `"Posavoix.exe" --selftest-tonalite <dossier>` : recherche de la tonalité, et autotune qui la suit
- `"Posavoix.exe" --selftest-sons <dossier>` : les 71 sons, la recherche, l'écoute et la pose sur les pistes
- `"Posavoix.exe" --selftest-secours <dossier>` : prises, plantages, disque plein, micro muet ou débranché, copies de secours
- `"Posavoix.exe" --selftest-export <dossier>` : export WAV et MP3, annulation, avertissements
- `"Posavoix.exe" --selftest-import <dossier>` : import des formats, fichiers abîmés
- `"Posavoix.exe" --selftest-rythme <dossier>` : recherche du BPM, métronome
- `"Posavoix.exe" --selftest-boucle <dossier>` : lecture en boucle et décompte
- `"Posavoix.exe" --selftest-perdus <dossier>` : sons manquants, projet déplacé
- `"Posavoix.exe" --selftest-carte <dossier>` : vraie carte son du PC, changée ou retirée pendant une prise (environ une minute, sans bruit)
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
Les sons livrés sont en CC0. ASIO et VST sont des marques de Steinberg Media Technologies GmbH.
