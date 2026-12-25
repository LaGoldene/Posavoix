// Prépare la base. Peut être relancé sans danger : rien n'est effacé.
import { readFile } from 'node:fs/promises';

/** query : envoie un ordre SQL avec le compte propriétaire. accessPassword : mot de passe du compte limité utilisé par le site. */
export async function prepareDatabase(query, accessPassword) {
    if (!/^[0-9a-f]{48,}$/.test(accessPassword)) throw new Error('Le mot de passe du compte limité doit être fait de 48 chiffres hexadécimaux au moins');

    const read = async (name, separator) => (await readFile(new URL(name, import.meta.url), 'utf8')).replace(/--.*$/gm, '')
        .split(separator).map(s => s.trim()).filter(Boolean);

    for (const order of [...await read('schema.sql', ';'), ...await read('acces.sql', ';;')]) await query(order);
    await query(`ALTER ROLE bibliotheque WITH LOGIN PASSWORD '${accessPassword}'`);
}
