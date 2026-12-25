// Vérifie tout ce qui arrive de l'extérieur. Un preset est entièrement reconstruit :
// seul ce qui est reconnu ici est gardé.

export class Refused extends Error {
    constructor(status, message) { super(message); this.status = status; }
}

export const categories = ['rap', 'chant', 'parole', 'instrument', 'special'];
export const maxBody = 300 * 1024;
const maxState = 256 * 1024;

/** Texte sur une ligne, sans caractère invisible ni caractère qui retourne le sens de lecture. */
export function cleanText(value, max) {
    if (typeof value !== 'string') return '';
    const clean = value.normalize('NFC').replace(/[\p{Cc}\p{Cf}\p{Cs}\p{Co}\p{Cn}\p{Zl}\p{Zp}]/gu, ' ').replace(/\s+/g, ' ').trim();
    return [...clean].slice(0, max).join('').trim();
}

/** Pour comparer et chercher : sans accents, sans majuscules. */
export const simplify = text => text.normalize('NFKD').replace(/\p{M}/gu, '').toLowerCase().replace(/œ/g, 'oe').replace(/æ/g, 'ae');
/** Pour savoir si deux noms sont les mêmes : « Été  1 » et « ete1 » se ressemblent trop. */
export const nameKey = text => simplify(text).replace(/[^\p{L}\p{N}]/gu, '');

const looksLikeAdvert = text => /https?:|www\.|\b[\w-]+\.(com|net|org|fr|io|gg|ru|xyz|info|shop|link)\b/i.test(text);
const reservedAuthors = new Set(['admin', 'administrateur', 'moderateur', 'moderation', 'officiel', 'posavoix', 'support']);

function checkText(value, max, what) {
    const text = cleanText(value, max);
    if (looksLikeAdvert(text)) throw new Refused(400, `Les liens ne sont pas acceptés (${what}).`);
    return text;
}

function checkEffect(effect) {
    const bad = new Refused(400, 'Ce preset est abîmé ou vient d’une version inconnue.');
    if (effect === null || typeof effect !== 'object' || typeof effect.type !== 'string') throw bad;
    const on = effect.on !== false;

    if (effect.type === 'vst3') {
        const name = cleanText(effect.name, 100), maker = cleanText(effect.maker, 100), id = cleanText(effect.id, 200);
        const state = typeof effect.state === 'string' ? effect.state : '';
        if (!name || !id) throw bad;
        if (state.length > maxState) throw new Refused(413, `Les réglages de ${name} prennent trop de place pour être partagés en ligne.`);
        if (!/^(\d{1,9}\.[A-Za-z0-9+.]*)?$/.test(state)) throw bad;      // le base64 particulier de JUCE
        return { type: 'vst3', on, name, maker, id, state };
    }

    if (!/^studio[A-Za-z]{1,30}$/.test(effect.type)) throw bad;
    const settings = {};
    const entries = Object.entries(effect.settings ?? {});
    if (entries.length > 40) throw bad;

    for (const [key, value] of entries) {
        if (!/^[A-Za-z][A-Za-z0-9]{0,30}$/.test(key) || typeof value !== 'number' || !Number.isFinite(value) || Math.abs(value) > 1e6) throw bad;
        settings[key] = value;
    }

    return { type: effect.type, on, settings };
}

export function checkPublication(body) {
    const name = checkText(body?.name, 60, 'nom');
    const author = checkText(body?.author, 30, 'pseudo');
    const description = checkText(body?.description, 160, 'description');
    const { category, effects } = body ?? {};

    if (!nameKey(name)) throw new Refused(400, 'Donne un nom au preset.');
    if (nameKey(author).length < 2) throw new Refused(400, 'Choisis un pseudo d’au moins deux lettres.');
    if (reservedAuthors.has(nameKey(author))) throw new Refused(400, 'Ce pseudo est réservé.');
    if (!categories.includes(category)) throw new Refused(400, 'Choisis une catégorie.');
    if (!Array.isArray(effects) || effects.length < 1 || effects.length > 32) throw new Refused(400, 'Ce preset n’a pas d’effet, ou il en a trop.');

    const checked = effects.map(checkEffect);
    return {
        name, author, description, category,
        effects: JSON.stringify(checked),
        kinds: JSON.stringify(checked.map(e => e.type === 'vst3' ? `vst3:${e.name}` : e.type)),
        search: simplify([name, author, description, ...checked.filter(e => e.type === 'vst3').map(e => e.name)].join(' ')),
    };
}
