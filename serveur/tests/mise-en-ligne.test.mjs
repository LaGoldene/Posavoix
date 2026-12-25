// Joue toute la mise en ligne avec un faux Vercel et une base en mémoire.
import assert from 'node:assert/strict';
import { mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { test } from 'node:test';
import { PGlite } from '@electric-sql/pglite';
import { putOnline } from '../mettre-en-ligne.mjs';

test('mise en ligne, puis mise à jour', async () => {
    const folder = mkdtempSync(join(tmpdir(), 'essai-')), keyFile = join(folder, 'cle.txt');
    const db = new PGlite();
    const cloud = { project: false, base: false, terms: true, env: {}, deployed: 0 };
    let commands = [], pulled = [], output = '', refuseTerms = false;

    const vercel = (args, input) => {
        commands.push(args);
        if (args.startsWith('link')) return cloud.project;
        if (args.startsWith('project create')) return cloud.project = true;
        if (args.startsWith('env pull')) {
            const file = args.match(/"(.+)"/)[1];
            pulled.push(file);
            writeFileSync(file, `VERCEL="1"\n${cloud.base ? 'PROPRIETAIRE_DATABASE_URL="postgresql://chef:motdepasse@base.exemple/neondb?sslmode=require"\n' : ''}`);
            return true;
        }
        if (args.startsWith('integration accept-terms')) return !refuseTerms;
        if (args.startsWith('integration add')) return cloud.base = true;
        if (args.startsWith('env add')) { cloud.env[args.split(' ')[2]] = input; return true; }
        if (args.startsWith('deploy --prod')) return ++cloud.deployed > 0;
        return false;
    };

    // Le compte limité est joué pour de vrai : la base refuse ce qu'il n'a pas le droit de faire.
    const connect = url => async text => {
        await db.exec(new URL(url).username === 'bibliotheque' ? 'SET ROLE bibliotheque' : 'RESET ROLE');
        try { return await db.query(text); } finally { await db.exec('RESET ROLE'); }
    };
    const run = () => putOnline({ vercel, connect, keyFile, say: text => output += text + '\n', get: async () => cloud.deployed ? { presets: [] } : null });

    refuseTerms = true;
    await assert.rejects(run(), /Conditions de Neon/);
    assert.ok(!cloud.base && cloud.deployed === 0, 'conditions refusées : rien n’est créé');

    refuseTerms = false;
    commands = [];
    await run();
    const { DATABASE_URL, SECRET, ADMIN_KEY } = cloud.env;
    assert.match(DATABASE_URL, /^postgresql:\/\/bibliotheque:[0-9a-f]{64}@base\.exemple\/neondb\?sslmode=require$/, 'le site reçoit le compte limité');
    assert.match(SECRET, /^[0-9a-f]{64}$/);
    assert.match(ADMIN_KEY, /^[0-9a-f]{64}$/);
    assert.notEqual(SECRET, ADMIN_KEY);
    assert.ok(readFileSync(keyFile, 'utf8').includes(ADMIN_KEY));
    for (const value of [SECRET, ADMIN_KEY, new URL(DATABASE_URL).password, 'motdepasse']) assert.ok(!output.includes(value) && !commands.join().includes(value), 'aucune clé affichée ni écrite dans une commande');
    assert.ok(commands.find(c => c.startsWith('integration add')).includes('--environment development'), 'le compte propriétaire reste hors du site');
    for (const file of pulled) assert.throws(() => readFileSync(file), 'le fichier avec le mot de passe est effacé');

    await db.exec("INSERT INTO authors VALUES ('lea', 'x')");
    commands = [];
    await run();
    assert.ok(!commands.some(c => c.startsWith('integration') || c.startsWith('project')), 'une mise à jour ne recrée rien');
    assert.equal((await db.query('SELECT * FROM authors')).rows.length, 1, 'les données restent');
    assert.equal(cloud.deployed, 2);
    rmSync(folder, { recursive: true });
});
