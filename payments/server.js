import { fileURLToPath } from 'node:url';
import { createApp } from './src/app.js';
import { JsonStore } from './src/store.js';
import { createStripeClient } from './src/stripeClient.js';

// Starts the payments service. Settings come from the environment (see .env.example); run with
// `node --env-file=.env server.js` or `npm start` after exporting them.
const store = new JsonStore(process.env.STORE_PATH || fileURLToPath(new URL('./data/store.json', import.meta.url)));
const app = createApp({ stripe: createStripeClient(), store });
const port = Number(process.env.PORT) || 4242;
app.listen(port, () => console.log(`Payments service on http://localhost:${port}`));
