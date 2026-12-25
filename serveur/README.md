# Serveur de la bibliothèque de presets

Une seule fonction web (Vercel) et une base PostgreSQL (Neon). Aucune dépendance en dehors du connecteur de la base.

## Essayer sur son PC

```powershell
npm ci
```

```powershell
npm test
```

```powershell
npm run local
```

La base est alors en mémoire, vide à chaque lancement. Pour que le studio utilise ce serveur, le lancer avec la variable d'environnement
`STUDIO_BIBLIOTHEQUE=http://127.0.0.1:8787`.

## Mettre en ligne

Il faut un compte Vercel, connecté sur le PC avec `vercel login`. Une seule commande fait tout, et peut être relancée pour une mise à jour :

```powershell
npm run en-ligne
```

Elle crée le projet et la base Neon (offre gratuite, conditions à accepter), prépare les tables et le compte limité, tire les clés secrètes au
hasard, puis met le site en ligne. Aucune clé ne s'affiche ; celle de modération est écrite dans un fichier à côté du projet. Avec un autre nom
que `posavoix`, changer la première ligne de `mettre-en-ligne.mjs`.

Il reste à compiler le studio avec `-DSTUDIO_LIBRARY_URL=https://<adresse>`.

L'offre gratuite de Vercel est réservée à un usage non commercial.

## Modérer

Page `/moderation.html`, avec `ADMIN_KEY`. Un preset signalé par trois personnes est masqué en attendant une décision. « Rien à signaler »
le remet en ligne et il ne sera plus masqué automatiquement, sauf si son auteur le modifie.

## Sécurité

| Sujet | Ce qui est fait |
|---|---|
| Secrets | Aucun dans le code ni dans le studio. Ils sont dans les réglages de l'hébergeur ; sans eux le serveur refuse de démarrer |
| Modération | Clé d'au moins 24 caractères, comparée en temps constant, 20 essais par jour |
| Identité | Clé de 256 bits tirée au hasard par le studio, chiffrée par Windows sur le PC. Le serveur n'en garde que l'empreinte SHA-256 |
| Droits | Modifier ou supprimer demande la clé de l'auteur. Un pseudo appartient à la première clé qui l'utilise |
| Données reçues | Chaque preset est reconstruit champ par champ : types, tailles, nombres finis, pas de liens, pas de caractères invisibles |
| Base | Requêtes paramétrées seulement. Le site utilise un compte qui peut lire et écrire des lignes, pas toucher à la structure |
| Pages web | Texte affiché sans HTML, politique CSP stricte, HSTS, pas d'affichage dans un autre site |
| Autres sites | CORS limité au site lui-même (`vercel.json`, à changer avec le nom du projet), et les demandes venues d'un autre site sont refusées |
| Abus | 120 demandes par minute, 10 publications, 20 signalements et 400 téléchargements par jour et par personne ; 300 publications par jour au total |
| Vie privée | Les adresses IP ne sont gardées que sous forme d'empreinte à clé, effacée au bout de quelques jours (sauf celle d'un signalement, gardée avec lui) |
| Erreurs | Le détail reste dans le journal du serveur, jamais dans la réponse |

La limite par minute est comptée dans la mémoire de chaque copie du serveur : elle freine un visiteur trop pressé, elle n'arrête pas une grosse attaque.

Une faille ? Utilise « Report a vulnerability » dans l'onglet Security du dépôt GitHub plutôt qu'un message public.
