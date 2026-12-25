// Met la bibliothèque en ligne sur Vercel et Neon : npm run en-ligne
// À lancer soi-même : la commande demande d'accepter les conditions de Neon et crée les clés secrètes sur ce PC, sans les afficher.
// Peut être relancée pour une mise à jour : les presets restent, les clés sont remplacées.
import { spawnSync } from 'node:child_process';
import { randomBytes } from 'node:crypto';
import { mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join, resolve } from 'node:path';
import { createInterface } from 'node:readline/promises';
import { fileURLToPath, pathToFileURL } from 'node:url';
import { parseEnv } from 'node:util';
import { neon } from '@neondatabase/serverless';
import { prepareDatabase } from './schema.mjs';

const project = 'posavoix';
const here = fileURLToPath(new URL('.', import.meta.url));

/** vercel(args, input) rend true si la commande a réussi. connect(url) rend une fonction qui envoie un ordre SQL. */
export async function putOnline({ vercel, connect, get, say, keyFile }) {
    const must = (args, what, input) => { if (!vercel(args, input)) throw new Error(`${what} : la commande « vercel ${args.split(' ').slice(0, 3).join(' ')} » a échoué.`); };

    say('1/5  Projet Vercel');
    if (!vercel(`link --yes --project ${project}`)) {
        must(`project create ${project}`, 'Création du projet');
        must(`link --yes --project ${project}`, 'Lien avec le projet');
    }

    say('2/5  Base de données Neon');
    const owner = () => {
        const folder = mkdtempSync(join(tmpdir(), 'posavoix-'));
        try {
            const file = join(folder, 'env');
            must(`env pull "${file}" --environment development --yes`, 'Lecture des réglages');
            return Object.entries(parseEnv(readFileSync(file, 'utf8'))).find(([key]) => /PROPRIETAIRE_DATABASE_URL$/.test(key))?.[1];
        }
        finally { rmSync(folder, { recursive: true, force: true }); }       // ce fichier contient le mot de passe de la base
    };

    let ownerUrl = owner();
    if (!ownerUrl) {
        say('     Neon garde les presets. Offre gratuite, sans carte bancaire. Lis ses conditions, puis accepte-les ou refuse.');
        must('integration accept-terms neon', 'Conditions de Neon');
        // Le compte propriétaire n'est donné qu'à l'environnement « development » : le site en ligne ne le connaît pas.
        must(`integration add neon --name posavoix-presets --billing-plan free_v3 --meta region=fra1 --meta auth=false --environment development --prefix PROPRIETAIRE --no-env-pull`, 'Création de la base');
        ownerUrl = owner();
        if (!ownerUrl) throw new Error('La base est créée, mais son adresse est introuvable dans les réglages Vercel.');
    }

    say('3/5  Tables et compte limité');
    const secret = () => randomBytes(32).toString('hex');
    const access = secret(), adminKey = secret();
    await prepareDatabase(connect(ownerUrl), access);

    const limited = new URL(ownerUrl);
    limited.username = 'bibliotheque';
    limited.password = access;
    const query = connect(limited.href);
    await query('SELECT count(*) FROM presets');
    if (await query('CREATE TABLE essai_interdit (x int)').then(() => true, () => false)) throw new Error('Le compte du site a trop de droits. Rien n’est mis en ligne.');

    say('4/5  Clés secrètes');
    writeFileSync(keyFile, `Clé de modération de Posavoix\n\n${adminKey}\n\nPage : https://${project}.vercel.app/moderation.html\nNe la donne à personne. Le mieux est de la ranger dans un gestionnaire de mots de passe, puis d'effacer ce fichier.\n`);
    for (const [name, value] of Object.entries({ DATABASE_URL: limited.href, SECRET: secret(), ADMIN_KEY: adminKey }))
        must(`env add ${name} --environment production --sensitive --force --yes`, `Réglage ${name}`, value);

    say('5/5  Mise en ligne');
    must('deploy --prod --yes', 'Mise en ligne');

    const address = `https://${project}.vercel.app`;
    const answer = await get(`${address}/v1/presets`).catch(() => null);
    if (!Array.isArray(answer?.presets)) throw new Error(`Le site est envoyé, mais ${address} ne répond pas encore comme prévu.`);
    say(`\nC'est en ligne : ${address}\nTa clé de modération est dans : ${keyFile}`);
}

if (import.meta.url === pathToFileURL(process.argv[1]).href) {
    const vercel = (args, input) => spawnSync(`vercel ${args}`, { cwd: here, shell: true, input, stdio: [input === undefined ? 'inherit' : 'pipe', 'inherit', 'inherit'] }).status === 0;
    const ask = async question => { const lines = createInterface({ input: process.stdin, output: process.stdout }); try { return await lines.question(question); } finally { lines.close(); } };

    const yes = await ask('Mettre la bibliothèque Posavoix en ligne avec ton compte Vercel ? Elle sera visible par tout le monde. (oui/non) ');
    if (!/^o(ui)?$/i.test(yes.trim())) { console.log('Rien n’a été fait.'); process.exit(0); }

    try {
        await putOnline({
            vercel, say: text => console.log(text),
            connect: url => { const sql = neon(url); return text => sql.query(text); },
            get: async url => (await fetch(url)).json(),
            keyFile: resolve(here, '..', '..', 'Posavoix - clé de modération.txt'),     // hors du projet : elle ne peut pas être publiée avec
        });
    }
    catch (error) {
        // Seulement le message : une erreur de base de données pourrait contenir son adresse complète.
        console.error(`\nArrêt. ${String(error.message).replace(/postgres(ql)?:\/\/\S+/g, '(adresse cachée)')}`);
        process.exit(1);
    }
}
