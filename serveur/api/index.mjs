import { neon } from '@neondatabase/serverless';
import { createApp } from '../src/app.mjs';

let app;

export default {
    fetch(request) {
        app ??= createApp({ sql: neon(process.env.DATABASE_URL), secret: process.env.SECRET, adminKey: process.env.ADMIN_KEY });
        return app(request);
    },
};
