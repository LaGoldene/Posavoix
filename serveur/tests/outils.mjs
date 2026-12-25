import { readFile } from 'node:fs/promises';
import { PGlite } from '@electric-sql/pglite';
import { createApp } from '../src/app.mjs';

export const adminKey = 'cle-de-moderation-pour-les-tests';

/** La bibliothèque avec une vraie base PostgreSQL, en mémoire. */
export async function openLibrary() {
    const db = new PGlite();
    await db.exec(await readFile(new URL('../schema.sql', import.meta.url), 'utf8'));
    const sql = async (strings, ...values) => (await db.sql(strings, ...values)).rows;
    return { db, app: createApp({ sql, secret: 'secret-de-test-assez-long-pour-etre-accepte', adminKey }) };
}
