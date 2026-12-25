// La bibliothèque de presets : une fonction qui reçoit une requête web et rend une réponse.
// "sql" est une étiquette de gabarit qui rend les lignes trouvées (Neon en ligne, PGlite dans les tests).
import { createHash, createHmac, randomBytes, timingSafeEqual } from 'node:crypto';
import { Refused, categories, checkPublication, cleanText, maxBody, nameKey, simplify } from './validation.mjs';

const pageSize = 30;
const requestsPerMinute = 120;                                              // par personne, toutes demandes comprises
const limits = { publish: 10, report: 20, download: 400, wrongKey: 20 };   // par personne et par jour
const maxPublishedPerDay = 300;                                             // tout le monde ensemble
const reportsBeforeHiding = 3;
const maxDatabaseBytes = 800 * 1024 * 1024;                                 // l'offre gratuite s'arrête à 1 Go

const sha256 = text => createHash('sha256').update(text).digest('hex');
const newId = () => BigInt('0x' + randomBytes(10).toString('hex')).toString(36).padStart(16, '0').slice(-12);

/** Les quatre premiers groupes d'une adresse IPv6, même écrite en abrégé avec « :: ». */
function ipv6Network(ip) {
    const [start, end] = ip.split('::').map(half => half.split(':').filter(Boolean));
    const groups = end === undefined ? start : [...start, ...Array(Math.max(0, 8 - start.length - end.length)).fill('0'), ...end];
    return groups.slice(0, 4).map(g => g.replace(/^0+(?=.)/, '')).join(':');
}

const reply = (status, body, headers = {}) => new Response(JSON.stringify(body), {
    status,
    headers: { 'content-type': 'application/json; charset=utf-8', 'cache-control': 'no-store', 'x-content-type-options': 'nosniff', ...headers },
});

const describe = p => ({
    id: p.id, name: p.name, author: p.author, description: p.description, category: p.category,
    kinds: JSON.parse(p.kinds), downloads: p.downloads, created: p.created,
});

export function createApp({ sql, secret, adminKey }) {
    if (!secret || secret.length < 32) throw new Error('SECRET manque ou est trop court');

    const visitor = request => {
        // Vercel écrit lui-même x-real-ip : un visiteur ne peut pas en inventer un.
        const ip = request.headers.get('x-real-ip') ?? 'inconnu';
        // Une connexion IPv6 dispose de milliards d'adresses : on ne compte que le réseau (/64).
        const network = ip.includes(':') && !ip.includes('.') ? ipv6Network(ip) : ip;
        return createHmac('sha256', secret).update(network).digest('hex').slice(0, 32);
    };

    // Garde-fou gratuit pour la base : ce compteur reste dans la mémoire du serveur.
    let minute = 0;
    const seen = new Map();

    const checkPace = request => {
        const now = Math.floor(Date.now() / 60000);
        if (now !== minute) { minute = now; seen.clear(); }
        const who = visitor(request), n = (seen.get(who) ?? 0) + 1;
        if (n > requestsPerMinute || (seen.size >= 50000 && !seen.has(who))) throw new Refused(429, 'Trop de demandes. Attends une minute.');
        seen.set(who, n);
    };

    /** Le studio n'est pas un site web. Un navigateur n'a le droit d'appeler la bibliothèque que depuis ses propres pages :
        sinon, n'importe quel site pourrait faire signaler des presets par ses visiteurs. */
    const checkOrigin = (request, url) => {
        const site = request.headers.get('sec-fetch-site'), origin = request.headers.get('origin');
        const host = request.headers.get('host') ?? url.host;
        if ((site && !['same-origin', 'none'].includes(site)) || (origin && origin.replace(/^https?:\/\//, '') !== host)) throw new Refused(403, 'Demande refusée.');
    };

    let cleaned = 0;

    const count = async (kind, who, target = '') => {
        // Une fois par heure au plus : les empreintes d'adresses de plus de deux jours sont effacées.
        if (Date.now() - cleaned > 3600000) { cleaned = Date.now(); await sql`DELETE FROM actions WHERE day < current_date - 2`; }
        const [row] = await sql`INSERT INTO actions (kind, who, target, day) VALUES (${kind}, ${who}, ${target}, current_date)
                                ON CONFLICT (kind, who, target, day) DO UPDATE SET n = actions.n + 1 RETURNING n`;
        return row.n;
    };

    const limit = async (kind, request) => {
        if (await count(kind, visitor(request)) > limits[kind]) throw new Refused(429, 'Tu as atteint la limite pour aujourd’hui. Réessaie demain.');
    };

    const bearer = request => (request.headers.get('authorization') ?? '').replace(/^Bearer /, '');

    const ownerOf = request => {
        const key = bearer(request);
        if (!/^[0-9a-f]{64}$/.test(key)) throw new Refused(401, 'Clé absente ou invalide.');
        return sha256(key);
    };

    const checkAdmin = async request => {
        const given = Buffer.from(sha256(bearer(request))), expected = Buffer.from(sha256(adminKey ?? ''));
        const [row] = await sql`SELECT n FROM actions WHERE kind = 'wrongKey' AND who = ${visitor(request)} AND target = '' AND day = current_date`;
        if ((row?.n ?? 0) >= limits.wrongKey) throw new Refused(429, 'Trop d’essais. Réessaie demain.');
        if (!adminKey || adminKey.length < 24 || !timingSafeEqual(given, expected)) {
            await count('wrongKey', visitor(request));
            throw new Refused(401, 'Mauvaise clé.');
        }
    };

    const readBody = async request => {
        if (Number(request.headers.get('content-length') ?? 0) > maxBody) throw new Refused(413, 'Ce preset prend trop de place pour être partagé en ligne.');
        const text = await request.text();
        if (Buffer.byteLength(text) > maxBody) throw new Refused(413, 'Ce preset prend trop de place pour être partagé en ligne.');
        try { return JSON.parse(text); } catch { throw new Refused(400, 'Demande illisible.'); }
    };

    const visible = async id => {
        const [preset] = await sql`SELECT id, name, author, description, category, kinds, effects, downloads, (extract(epoch FROM created) * 1000)::float8 AS created
                                   FROM presets WHERE id = ${id} AND status <> 'hidden'`;
        if (!preset) throw new Refused(404, 'Ce preset n’est plus dans la bibliothèque.');
        return preset;
    };

    //==========================================================================
    async function list(url) {
        const words = simplify(cleanText(url.searchParams.get('q') ?? '', 60)).replace(/[\\%_]/g, '\\$&');
        const pattern = `%${words}%`;
        const category = categories.includes(url.searchParams.get('category')) ? url.searchParams.get('category') : '';
        const page = Math.min(1000, Math.max(0, Math.trunc(Number(url.searchParams.get('page'))) || 0));
        const popular = url.searchParams.get('sort') !== 'recent';
        const rows = await sql`SELECT id, name, author, description, category, kinds, downloads, (extract(epoch FROM created) * 1000)::float8 AS created
                               FROM presets
                               WHERE status <> 'hidden' AND search LIKE ${pattern} AND (${category}::text = '' OR category = ${category})
                               ORDER BY CASE WHEN ${popular}::boolean THEN downloads ELSE 0 END DESC, presets.created DESC, id
                               LIMIT ${pageSize + 1} OFFSET ${page * pageSize}`;

        // Quelques secondes de cache : même très demandée, la liste ne fatigue pas la base.
        return reply(200, { presets: rows.slice(0, pageSize).map(describe), more: rows.length > pageSize },
                     { 'cache-control': 'public, max-age=0, s-maxage=10, stale-while-revalidate=60' });
    }

    async function publish(request) {
        const owner = ownerOf(request);
        const p = checkPublication(await readBody(request));
        const checkAuthor = async () => {
            const [author] = await sql`SELECT owner FROM authors WHERE name_key = ${nameKey(p.author)}`;
            if (author && author.owner !== owner) throw new Refused(409, 'Ce pseudo est déjà pris. Choisis-en un autre.');
        };

        await checkAuthor();        // avant de compter : se tromper de pseudo n'use pas la limite du jour
        await limit('publish', request);
        if (await count('publishAll', 'tous') > maxPublishedPerDay) throw new Refused(503, 'La bibliothèque a reçu trop de presets aujourd’hui. Réessaie demain.');

        const [{ bytes }] = await sql`SELECT pg_database_size(current_database())::float8 AS bytes`;
        if (bytes > maxDatabaseBytes) throw new Refused(503, 'La bibliothèque est pleine pour le moment.');

        await sql`INSERT INTO authors (name_key, owner) VALUES (${nameKey(p.author)}, ${owner}) ON CONFLICT DO NOTHING`;
        await checkAuthor();        // deux personnes peuvent demander le même pseudo au même instant

        // Publier à nouveau sous le même nom met le preset à jour. Un preset masqué le reste, un preset vérifié redevient à vérifier.
        const [saved] = await sql`INSERT INTO presets (id, name, name_key, author, description, category, effects, kinds, search, owner)
            VALUES (${newId()}, ${p.name}, ${nameKey(p.name)}, ${p.author}, ${p.description}, ${p.category}, ${p.effects}, ${p.kinds}, ${p.search}, ${owner})
            ON CONFLICT (owner, name_key) DO UPDATE SET name = EXCLUDED.name, author = EXCLUDED.author, description = EXCLUDED.description,
                category = EXCLUDED.category, effects = EXCLUDED.effects, kinds = EXCLUDED.kinds, search = EXCLUDED.search,
                status = CASE WHEN presets.status = 'hidden' THEN 'hidden' ELSE 'visible' END
            RETURNING id, status, (xmax = 0) AS fresh`;

        return reply(saved.fresh ? 201 : 200, { id: saved.id, updated: !saved.fresh, hidden: saved.status === 'hidden' });
    }

    async function download(id, request) {
        const preset = await visible(id);
        const who = visitor(request);
        if (await count('download', who) > limits.download) throw new Refused(429, 'Tu as atteint la limite pour aujourd’hui. Réessaie demain.');
        // Le même visiteur ne compte qu'une fois par jour.
        if (await count('download', who, id) === 1) await sql`UPDATE presets SET downloads = downloads + 1 WHERE id = ${id}`;
        return reply(200, { ...describe(preset), preset: { format: 'studio-musique-preset', version: 1, name: preset.name, effects: JSON.parse(preset.effects) } });
    }

    async function report(id, request) {
        await visible(id);
        const reason = cleanText((await readBody(request))?.reason, 200);
        await limit('report', request);
        await sql`INSERT INTO reports (preset, who, reason) VALUES (${id}, ${visitor(request)}, ${reason}) ON CONFLICT DO NOTHING`;
        await sql`UPDATE presets SET status = 'hidden' WHERE id = ${id} AND status = 'visible'
                  AND (SELECT count(*) FROM reports WHERE preset = ${id}) >= ${reportsBeforeHiding}`;
        return reply(200, { ok: true });
    }

    async function remove(id, request) {
        const owner = ownerOf(request);
        const rows = await sql`DELETE FROM presets WHERE id = ${id} AND owner = ${owner} RETURNING id`;
        if (rows.length === 0) throw new Refused(404, 'Ce preset n’est pas à toi, ou il est déjà supprimé.');
        return reply(200, { ok: true });
    }

    async function mine(request) {
        const rows = await sql`SELECT id, name, author, description, category, kinds, downloads, status, (extract(epoch FROM created) * 1000)::float8 AS created
                               FROM presets WHERE owner = ${ownerOf(request)} ORDER BY presets.created DESC LIMIT 200`;
        return reply(200, { presets: rows.map(p => ({ ...describe(p), hidden: p.status === 'hidden' })), more: false });
    }

    async function moderationList(request) {
        await checkAdmin(request);
        const rows = await sql`SELECT p.id, p.name, p.author, p.description, p.category, p.kinds, p.downloads, p.status, (extract(epoch FROM p.created) * 1000)::float8 AS created,
                                      coalesce((SELECT json_agg(r.reason ORDER BY r.created) FROM reports r WHERE r.preset = p.id), '[]'::json)::text AS reasons
                               FROM presets p WHERE p.status = 'hidden' OR EXISTS (SELECT 1 FROM reports r WHERE r.preset = p.id) ORDER BY p.status = 'hidden' DESC, p.created DESC LIMIT 200`;
        return reply(200, { presets: rows.map(p => ({ ...describe(p), status: p.status, reasons: JSON.parse(p.reasons) })) });
    }

    async function moderate(id, request) {
        await checkAdmin(request);
        const { action } = await readBody(request) ?? {};

        if (action === 'approve') {
            await sql`UPDATE presets SET status = 'approved' WHERE id = ${id}`;
            await sql`DELETE FROM reports WHERE preset = ${id}`;
        }
        else if (action === 'hide') await sql`UPDATE presets SET status = 'hidden' WHERE id = ${id}`;
        else if (action === 'delete') await sql`DELETE FROM presets WHERE id = ${id}`;
        else throw new Refused(400, 'Action inconnue.');

        return reply(200, { ok: true });
    }

    //==========================================================================
    return async function handle(request) {
        try {
            const url = new URL(request.url);
            checkOrigin(request, url);
            checkPace(request);
            const [version, place, id, action, ...rest] = url.pathname.split('/').filter(Boolean);
            const route = `${request.method} ${place ?? ''}${id === undefined ? '' : '/:id'}${action === undefined ? '' : `/${action}`}`;

            if (version !== 'v1' || rest.length > 0 || (id !== undefined && !/^[0-9a-z]{12}$/.test(id))) throw new Refused(404, 'Adresse inconnue.');

            switch (route) {
                case 'GET presets':             return await list(url);
                case 'POST presets':            return await publish(request);
                case 'GET presets/:id':         return await download(id, request);
                case 'DELETE presets/:id':      return await remove(id, request);
                case 'POST presets/:id/report': return await report(id, request);
                case 'GET mine':                return await mine(request);
                case 'GET moderation':          return await moderationList(request);
                case 'POST moderation/:id':     return await moderate(id, request);
                default:                        throw new Refused(404, 'Adresse inconnue.');
            }
        }
        catch (error) {
            if (error instanceof Refused) return reply(error.status, { error: error.message });
            console.error(error);
            return reply(500, { error: 'La bibliothèque a un problème. Réessaie plus tard.' });
        }
    };
}
