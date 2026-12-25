-- Le compte utilisé par le site : lire et écrire des lignes, rien d'autre. Les ordres sont séparés par deux points-virgules.
DO $$ BEGIN IF NOT EXISTS (SELECT 1 FROM pg_roles WHERE rolname = 'bibliotheque') THEN CREATE ROLE bibliotheque NOLOGIN; END IF; END $$;;
REVOKE CREATE ON SCHEMA public FROM PUBLIC;;
GRANT USAGE ON SCHEMA public TO bibliotheque;;
GRANT SELECT, INSERT, UPDATE, DELETE ON presets, authors, reports, actions TO bibliotheque;;
