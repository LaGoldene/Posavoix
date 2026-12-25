// La bibliothèque sur ce PC, vide à chaque lancement : npm run local [port]
// Sert à essayer le studio sans toucher à la bibliothèque en ligne.
import { createServer } from 'node:http';
import { readFile } from 'node:fs/promises';
import { openLibrary } from './outils.mjs';

const { app } = await openLibrary();
const port = Number(process.argv[2] ?? 8787);
// Les mêmes en-têtes de sécurité qu'en ligne.
const { headers: [{ headers: rules }] } = JSON.parse(await readFile(new URL('../vercel.json', import.meta.url), 'utf8'));
const security = Object.fromEntries(rules.map(h => [h.key.toLowerCase(), h.value]));
const types = { html: 'text/html; charset=utf-8', css: 'text/css', js: 'text/javascript' };

createServer(async (req, res) => {
    const chunks = [];
    for await (const chunk of req) chunks.push(chunk);
    const path = new URL(req.url, 'http://localhost').pathname;

    if (!path.startsWith('/v1/')) {
        const file = path === '/' ? 'index.html' : path.slice(1);
        const page = /^[a-z]+\.(html|css|js)$/.test(file) ? await readFile(new URL(`../public/${file}`, import.meta.url)).catch(() => null) : null;
        res.writeHead(page ? 200 : 404, { ...security, 'content-type': types[file.split('.').pop()] ?? 'text/plain' }).end(page ?? '');
        return;
    }

    // "x-essai-ip" permet aux tests de jouer plusieurs visiteurs. Seul ce serveur d'essai le lit.
    const headers = { ...req.headers, 'x-real-ip': req.headers['x-essai-ip'] ?? '127.0.0.1' };
    const answer = await app(new Request(`http://localhost${req.url}`, { method: req.method, headers, body: chunks.length ? Buffer.concat(chunks) : undefined }));
    res.writeHead(answer.status, { ...security, ...Object.fromEntries(answer.headers) }).end(Buffer.from(await answer.arrayBuffer()));
}).listen(port, '127.0.0.1', () => console.log(`Bibliothèque d'essai : http://127.0.0.1:${port}`));
