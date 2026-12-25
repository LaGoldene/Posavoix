// Les textes viennent d'inconnus : ils passent toujours par textContent, jamais par du HTML.
const get = id => document.getElementById(id);
const make = (tag, text, className) => Object.assign(document.createElement(tag), { textContent: text ?? '', className: className ?? '' });
let key = '';

async function ask(path, body) {
    const answer = await fetch(path, { method: body ? 'POST' : 'GET', headers: { authorization: `Bearer ${key}` }, body: body && JSON.stringify(body) });
    const result = await answer.json();
    if (!answer.ok) throw new Error(result.error);
    return result;
}

async function refresh() {
    try {
        const { presets } = await ask('/v1/moderation');
        get('state').textContent = presets.length ? '' : 'Aucun signalement.';
        get('list').replaceChildren(...presets.map(card));
    }
    catch (error) {
        get('list').replaceChildren();
        get('state').textContent = error.message;
    }
}

function card(p) {
    const box = make('section', '', 'card'), reasons = make('ul'), row = make('div', '', 'row');
    reasons.append(...p.reasons.map(r => make('li', r || 'sans raison')));
    const act = (text, action, className, question) => {
        const button = make('button', text, className);
        button.onclick = async () => {
            if (question && !confirm(question)) return;
            try { await ask(`/v1/moderation/${p.id}`, { action }); } catch (error) { get('state').textContent = error.message; return; }
            refresh();
        };
        return button;
    };
    row.append(act('Rien à signaler', 'approve', 'main'), ...(p.status === 'hidden' ? [] : [act('Masquer', 'hide')]),
               act('Supprimer', 'delete', 'danger', `Supprimer « ${p.name} » pour toujours ?`));
    box.append(make('h3', p.name), make('p', `par ${p.author}, ${p.downloads} téléchargement(s), ${p.status === 'hidden' ? 'masqué' : 'visible'}`, 'dim'),
               make('p', p.description), reasons, row);
    return box;
}

get('entry').onsubmit = event => { event.preventDefault(); key = get('key').value.trim(); refresh(); };
