import { test, before } from 'node:test';
import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import { createApp } from '../src/app.mjs';
import { adminKey, openLibrary } from './outils.mjs';

let app, db;
before(async () => { ({ app, db } = await openLibrary()); });

const keyA = 'a'.repeat(64), keyB = 'b'.repeat(64), keyC = 'c'.repeat(64);
const eq = { type: 'studioEq', on: true, settings: { lowCut: 90, mid1Gain: -3 } };
const good = { name: 'Voix d’été', author: 'Léa', description: 'Pour les refrains', category: 'rap', effects: [eq] };

async function call(method, path, { key, body, ip = '1.2.3.4', raw } = {}) {
    const headers = { 'x-real-ip': ip };
    if (key) headers.authorization = `Bearer ${key}`;
    const answer = await app(new Request(`https://essai.test${path}`, { method, headers, body: raw ?? (body === undefined ? undefined : JSON.stringify(body)) }));
    return { status: answer.status, headers: answer.headers, ...(await answer.json()) };
}

const names = r => r.presets.map(p => p.name);

test('publier, chercher, télécharger', async () => {
    const sent = await call('POST', '/v1/presets', { key: keyA, body: good });
    assert.equal(sent.status, 201);
    assert.match(sent.id, /^[0-9a-z]{12}$/);

    for (const q of ['ETE', 'été', 'lea', 'refrain', '']) assert.deepEqual(names(await call('GET', `/v1/presets?q=${encodeURIComponent(q)}`)), ['Voix d’été'], q);
    for (const q of ['%', '_', '\\', "'; DROP TABLE presets; --", 'zzz']) assert.deepEqual(names(await call('GET', `/v1/presets?q=${encodeURIComponent(q)}`)), [], q);
    assert.equal((await call('GET', '/v1/presets?category=chant')).presets.length, 0);
    assert.equal((await call('GET', '/v1/presets?category=rap&page=-5')).presets.length, 1);

    const got = await call('GET', `/v1/presets/${sent.id}`);
    assert.deepEqual(got.preset, { format: 'studio-musique-preset', version: 1, name: 'Voix d’été', effects: [eq] });
    await call('GET', `/v1/presets/${sent.id}`);
    await call('GET', `/v1/presets/${sent.id}`, { ip: '5.6.7.8' });
    const [listed] = (await call('GET', '/v1/presets')).presets;
    assert.equal(listed.downloads, 2, 'un visiteur ne compte qu’une fois par jour');
    assert.deepEqual(listed.kinds, ['studioEq']);
    assert.ok(Math.abs(listed.created - Date.now()) < 60000);
    assert.ok(!JSON.stringify(listed).includes('owner'), 'l’empreinte de la clé ne sort jamais');
});

test('mettre à jour et supprimer : seulement ses presets', async () => {
    const again = await call('POST', '/v1/presets', { key: keyA, body: { ...good, name: 'voix d’ÉTÉ', description: 'Nouvelle version' } });
    assert.equal(again.status, 200);
    assert.equal(again.updated, true);
    const all = await call('GET', '/v1/presets');
    assert.equal(all.presets.length, 1);
    assert.equal(all.presets[0].downloads, 2, 'les téléchargements restent');

    assert.equal((await call('POST', '/v1/presets', { key: keyB, body: { ...good, author: 'LEA' } })).status, 409, 'pseudo déjà pris');
    for (let i = 0; i < 12; ++i) await call('POST', '/v1/presets', { key: keyB, ip: '2.2.2.2', body: { ...good, author: 'LEA' } });
    const free = await call('POST', '/v1/presets', { key: keyB, ip: '2.2.2.2', body: { ...good, author: 'Bob' } });
    assert.equal(free.status, 201, 'un pseudo déjà pris n’use pas la limite du jour');
    await call('DELETE', `/v1/presets/${free.id}`, { key: keyB });
    assert.equal((await call('DELETE', `/v1/presets/${again.id}`, { key: keyB })).status, 404);
    assert.equal((await call('DELETE', `/v1/presets/${again.id}`)).status, 401);
    assert.deepEqual(names(await call('GET', '/v1/mine', { key: keyA })), ['voix d’ÉTÉ']);
    assert.deepEqual(names(await call('GET', '/v1/mine', { key: keyB })), []);
    assert.equal((await call('DELETE', `/v1/presets/${again.id}`, { key: keyA })).status, 200);
    assert.equal((await call('GET', `/v1/presets/${again.id}`)).status, 404);
});

test('ce qui est abîmé ou piégé est refusé', async () => {
    const vst = { type: 'vst3', name: 'Super', maker: 'X', id: 'VST3-Super-1-2', state: '4.abcd', on: false };
    const bad = [
        null, 5, [], {}, { ...good, name: '' }, { ...good, name: '\u200b\u202e' }, { ...good, author: 'x' }, { ...good, author: 'Modération' }, { ...good, category: 'autre' },
        { ...good, name: 'Va sur www.pub.com' }, { ...good, description: 'promo sur monsite.xyz' },
        { ...good, effects: [] }, { ...good, effects: 'x' }, { ...good, effects: [null] }, { ...good, effects: Array(33).fill(eq) },
        { ...good, effects: [{ type: 'autre' }] }, { ...good, effects: [{ ...eq, settings: { lowCut: '90' } }] }, { ...good, effects: [{ ...eq, settings: { lowCut: 1e99 } }] },
        { ...good, effects: [{ ...eq, settings: { '__proto__x': 1 } }] }, { ...good, effects: [{ ...vst, state: '<script>' }] }, { ...good, effects: [{ ...vst, name: '' }] },
    ];

    for (const body of bad) assert.equal((await call('POST', '/v1/presets', { key: keyB, body, ip: '9.9.9.1' })).status, 400, JSON.stringify(body)?.slice(0, 80));
    assert.equal((await call('POST', '/v1/presets', { key: keyB, raw: '{abc' })).status, 400);
    assert.equal((await call('POST', '/v1/presets', { key: 'trop-court', body: good })).status, 401);
    assert.equal((await call('POST', '/v1/presets', { key: keyB, body: { ...good, effects: [{ ...vst, state: '4.' + 'a'.repeat(270000) }] } })).status, 413);
    assert.equal((await call('POST', '/v1/presets', { key: keyB, raw: ' '.repeat(400000) })).status, 413);
    for (const path of ['/', '/v1', '/v1/presets/../x', '/v1/presets/abc', '/v1/presets/abcdefghijkl/x/y', '/v2/presets', '/v1/autre']) assert.equal((await call('GET', path)).status, 404, path);
    assert.equal((await call('GET', '/v1/presets')).presets.length, 0, 'rien n’est entré');

    const sent = await call('POST', '/v1/presets', { key: keyB, body: { ...good, author: 'Bob', name: 'A\u202eB\nC', piege: 1, effects: [{ ...eq, piege: 'x' }, vst] } });
    const got = await call('GET', `/v1/presets/${sent.id}`);
    assert.equal(got.name, 'A B C');
    assert.deepEqual(got.preset.effects, [eq, vst], 'l’inconnu est retiré, le reste est intact');
    assert.deepEqual(got.kinds, ['studioEq', 'vst3:Super']);
    await call('DELETE', `/v1/presets/${sent.id}`, { key: keyB });
});

test('signalements et modération', async () => {
    const { id } = await call('POST', '/v1/presets', { key: keyB, body: { ...good, author: 'Bob', name: 'Douteux' } });
    const say = (ip, reason = 'insulte') => call('POST', `/v1/presets/${id}/report`, { ip, body: { reason } });
    for (let i = 0; i < 5; ++i) await say('7.7.7.7');
    assert.equal((await call('GET', '/v1/presets')).presets.length, 1, 'une seule personne ne peut pas masquer un preset');
    // Même réseau IPv6 : une seule personne.
    await say('2001:db8::a'); await say('2001:db8:0:0:b::1'); await say('2001:0db8:0:0:0:0:0:c');
    assert.equal((await call('GET', '/v1/presets')).presets.length, 1);
    await say('8.8.8.8');
    assert.equal((await call('GET', '/v1/presets')).presets.length, 0, 'masqué au troisième signalement');
    assert.equal((await call('GET', `/v1/presets/${id}`)).status, 404);
    assert.equal((await call('GET', '/v1/mine', { key: keyB })).presets[0].hidden, true, 'son auteur le voit masqué');
    assert.equal((await call('POST', '/v1/presets', { key: keyB, body: { ...good, author: 'Bob', name: 'Douteux' } })).hidden, true, 'republier ne le remet pas');

    assert.equal((await call('GET', '/v1/moderation')).status, 401);
    assert.equal((await call('POST', `/v1/moderation/${id}`, { key: keyB, body: { action: 'approve' } })).status, 401);
    const queue = await call('GET', '/v1/moderation', { key: adminKey });
    assert.equal(queue.presets.length, 1);
    assert.equal(queue.presets[0].reasons.length, 3);
    assert.equal((await call('POST', `/v1/moderation/${id}`, { key: adminKey, body: { action: 'approve' } })).status, 200);
    for (const ip of ['7.7.7.7', '8.8.8.8', '8.8.4.4', '8.8.4.5']) await say(ip);
    assert.equal((await call('GET', '/v1/presets')).presets.length, 1, 'un preset vérifié ne peut plus être masqué par des signalements');
    assert.equal((await call('POST', `/v1/moderation/${id}`, { key: adminKey, body: { action: 'delete' } })).status, 200);
    assert.equal((await call('GET', '/v1/moderation', { key: adminKey })).presets.length, 0);

    for (let i = 0; i < 20; ++i) await call('GET', '/v1/moderation', { key: 'essai', ip: '6.6.6.6' });
    assert.equal((await call('GET', '/v1/moderation', { key: adminKey, ip: '6.6.6.6' })).status, 429, 'on ne peut pas deviner la clé par essais');
});

test('les autres sites web ne peuvent rien demander', async () => {
    const { id } = await call('POST', '/v1/presets', { key: keyB, ip: '12.0.0.1', body: { ...good, author: 'Bob', name: 'Cible' } });
    const from = async (method, path, headers, body) => (await app(new Request(`https://essai.test${path}`, { method, body, headers: { 'x-real-ip': '12.0.0.9', ...headers } }))).status;
    const reason = JSON.stringify({ reason: 'faux' });
    assert.equal(await from('POST', `/v1/presets/${id}/report`, { origin: 'https://mechant.example', 'content-type': 'text/plain' }, reason), 403);
    assert.equal(await from('POST', `/v1/presets/${id}/report`, { 'sec-fetch-site': 'cross-site' }, reason), 403);
    assert.equal(await from('POST', `/v1/presets/${id}/report`, { origin: 'null' }, reason), 403);
    assert.equal(await from('GET', `/v1/presets/${id}`, { 'sec-fetch-site': 'cross-site' }), 403);
    assert.equal(await from('GET', '/v1/moderation', { 'sec-fetch-site': 'same-origin', authorization: `Bearer ${adminKey}` }), 200, 'la page de modération marche');
    assert.equal(await from('GET', '/v1/presets', { origin: 'https://essai.test' }), 200);
    const preflight = await app(new Request('https://essai.test/v1/presets', { method: 'OPTIONS', headers: { origin: 'https://mechant.example' } }));
    const listed = await app(new Request('https://essai.test/v1/presets'));
    for (const answer of [preflight, listed]) assert.equal([...answer.headers.keys()].filter(h => h.startsWith('access-control')).length, 0, 'aucune autorisation CORS');
    await call('DELETE', `/v1/presets/${id}`, { key: keyB });
});

test('les pannes ne racontent rien, et une variable oubliée se voit', async () => {
    const broken = createApp({ sql: async () => { throw new Error('mot de passe postgres://secret@base'); }, secret: 'x'.repeat(40), adminKey });
    const log = console.error; let logged = 0; console.error = () => ++logged;
    const answer = await broken(new Request('https://essai.test/v1/presets'));
    console.error = log;
    assert.equal(answer.status, 500);
    assert.ok(!(await answer.text()).includes('postgres'));
    assert.equal(logged, 1, 'le détail est seulement dans le journal du serveur');
    assert.throws(() => createApp({ sql: null, secret: undefined, adminKey }), /SECRET/);

    for (const missing of [undefined, '', 'court']) {
        const closed = createApp({ sql: async () => [{ n: 0 }], secret: 'x'.repeat(40), adminKey: missing });
        assert.equal((await closed(new Request('https://essai.test/v1/moderation', { headers: { authorization: `Bearer ${missing ?? ''}` } }))).status, 401, 'sans vraie clé, la modération reste fermée');
    }
});

test('les empreintes d’adresses sont effacées après deux jours, même si personne ne publie', async () => {
    const { db, app } = await openLibrary();
    await db.exec("INSERT INTO actions (kind, who, target, day) VALUES ('download', 'ancien', '', current_date - 3), ('download', 'recent', '', current_date - 1)");
    await app(new Request('https://essai.test/v1/moderation', { headers: { authorization: 'Bearer faux', 'x-real-ip': '15.0.0.1' } }));
    assert.deepEqual((await db.query("SELECT who FROM actions WHERE kind = 'download'")).rows, [{ who: 'recent' }]);
});

test('cadence par minute', async () => {
    const statuses = await Promise.all(Array.from({ length: 130 }, () => call('GET', '/v1/presets', { ip: '13.0.0.1' }).then(r => r.status)));
    const refused = statuses.filter(s => s === 429).length;
    assert.ok(refused >= 10 || new Date().getSeconds() < 3, `${refused} refus`);        // une nouvelle minute remet le compteur à zéro
    assert.equal((await call('GET', '/v1/presets', { ip: '13.0.0.2' })).status, 200, 'les autres ne sont pas touchés');
});

test('l’accès donné au site ne permet pas de toucher à la structure de la base', async () => {
    await db.exec(await readFile(new URL('../acces.sql', import.meta.url), 'utf8'));
    await db.exec('SET ROLE bibliotheque');
    try {
        assert.equal((await call('POST', '/v1/presets', { key: keyB, ip: '14.0.0.1', body: { ...good, author: 'Bob', name: 'Avec peu de droits' } })).status, 201);
        assert.equal((await call('GET', '/v1/mine', { key: keyB, ip: '14.0.0.1' })).presets.length, 1);
        for (const order of ['DROP TABLE presets', 'ALTER TABLE presets ADD x int', 'CREATE TABLE pirate (x int)', 'TRUNCATE presets', "COPY presets TO '/tmp/x'"]) await assert.rejects(db.exec(order), /permission denied|must be owner/, order);
        const { id } = (await call('GET', '/v1/mine', { key: keyB, ip: '14.0.0.1' })).presets[0];
        assert.equal((await call('DELETE', `/v1/presets/${id}`, { key: keyB, ip: '14.0.0.1' })).status, 200);
    }
    finally { await db.exec('RESET ROLE'); }
});

test('limites, pages et tri', async () => {
    const statuses = [];
    for (let i = 0; i < 12; ++i) statuses.push((await call('POST', '/v1/presets', { key: keyC, ip: '3.3.3.3', body: { ...good, author: 'Zoé', name: `Preset ${i}` } })).status);
    assert.deepEqual(statuses, [...Array(10).fill(201), 429, 429]);
    // Envoyées en même temps, les demandes ne passent pas non plus la limite.
    const burst = await Promise.all(Array.from({ length: 25 }, (_, i) => call('POST', '/v1/presets', { key: keyC, ip: '4.4.4.4', body: { ...good, author: 'Zoé', name: `Rafale ${i}` } })));
    assert.equal(burst.filter(r => r.status === 201).length, 10);

    for (let i = 0; i < 25; ++i) await call('POST', '/v1/presets', { key: keyC, ip: `10.0.0.${i}`, body: { ...good, author: 'Zoé', name: `Suite ${i}` } });
    const first = await call('GET', '/v1/presets?sort=recent'), second = await call('GET', '/v1/presets?sort=recent&page=1');
    assert.equal(first.presets.length, 30);
    assert.equal(first.more, true);
    assert.equal(second.presets.length, 15);
    assert.equal(second.more, false);
    assert.equal(new Set([...first.presets, ...second.presets].map(p => p.id)).size, 45, 'aucun doublon entre les pages');
    assert.equal(first.presets[0].name, 'Suite 24');

    const loved = second.presets.at(-1);
    await call('GET', `/v1/presets/${loved.id}`);
    assert.equal((await call('GET', '/v1/presets?sort=popular')).presets[0].id, loved.id);

    const { rows } = await db.query('SELECT who FROM actions');
    assert.ok(rows.every(r => r.who === 'tous' || /^[0-9a-f]{32}$/.test(r.who)), 'aucune adresse IP n’est gardée');
});
