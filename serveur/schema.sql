-- Base de la bibliothèque de presets. Peut être relancé sans danger : rien n'est effacé.

CREATE TABLE IF NOT EXISTS presets (
    id          text PRIMARY KEY,
    name        text NOT NULL,
    name_key    text NOT NULL,                      -- nom simplifié : un auteur n'a qu'un preset par nom
    author      text NOT NULL,
    description text NOT NULL,
    category    text NOT NULL,
    effects     text NOT NULL,                      -- la chaîne d'effets, en JSON
    kinds       text NOT NULL,                      -- types d'effets seulement, pour la liste
    search      text NOT NULL,
    owner       text NOT NULL,                      -- empreinte de la clé secrète de l'auteur
    status      text NOT NULL DEFAULT 'visible',    -- visible, hidden (signalé), approved (vérifié à la main)
    downloads   integer NOT NULL DEFAULT 0,
    created     timestamptz NOT NULL DEFAULT now(),
    UNIQUE (owner, name_key)
);

CREATE INDEX IF NOT EXISTS presets_recent  ON presets (created DESC);
CREATE INDEX IF NOT EXISTS presets_popular ON presets (downloads DESC, created DESC);

-- Un pseudo appartient au premier qui publie avec.
CREATE TABLE IF NOT EXISTS authors (
    name_key text PRIMARY KEY,
    owner    text NOT NULL
);

CREATE TABLE IF NOT EXISTS reports (
    preset  text NOT NULL REFERENCES presets (id) ON DELETE CASCADE,
    who     text NOT NULL,
    reason  text NOT NULL,
    created timestamptz NOT NULL DEFAULT now(),
    PRIMARY KEY (preset, who)
);

-- Compteurs contre les abus. "who" est une empreinte de l'adresse IP, effacée au bout de deux jours.
CREATE TABLE IF NOT EXISTS actions (
    kind   text NOT NULL,
    who    text NOT NULL,
    target text NOT NULL,
    day    date NOT NULL,
    n      integer NOT NULL DEFAULT 1,
    PRIMARY KEY (kind, who, target, day)
);
