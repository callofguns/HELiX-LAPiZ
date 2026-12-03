import { fileURLToPath } from 'node:url';
import { PRODUCT, updateProductPrice } from '../src/catalog.js';
import { JsonStore } from '../src/store.js';
import { createStripeClient } from '../src/stripeClient.js';

// Changes the price in Stripe to PRODUCT.unitAmount (see src/catalog.js), and remembers the new price ID.
// On Vercel, set STRIPE_PRICE_ID to the new ID it prints.
const store = new JsonStore(process.env.STORE_PATH || fileURLToPath(new URL('../data/store.json', import.meta.url)));
const result = await updateProductPrice(createStripeClient(), store);
const dollars = (PRODUCT.unitAmount / 100).toFixed(2);
console.log(result.changed ? `Price is now $${dollars}: ${result.priceId} (switched off ${result.oldPriceId})` : `Price is already $${dollars}: ${result.priceId}`);
