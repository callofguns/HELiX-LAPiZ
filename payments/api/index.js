import { createApp } from '../src/app.js';
import { JsonStore } from '../src/store.js';
import { createStripeClient } from '../src/stripeClient.js';

// The service on Vercel: every request goes to the same app (see vercel.json). Vercel can't keep files between
// requests, so the price comes from STRIPE_PRICE_ID and purchases are checked with Stripe itself; the order
// records only last as long as one server instance (Stripe's Dashboard has the full history).
const store = new JsonStore(process.env.STORE_PATH || '/tmp/lapiz-store.json');
export default createApp({ stripe: createStripeClient(), store });
