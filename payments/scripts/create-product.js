import { fileURLToPath } from 'node:url';
import { createDigitalProduct, PRODUCT } from '../src/catalog.js';
import { JsonStore } from '../src/store.js';
import { createStripeClient } from '../src/stripeClient.js';

// Creates the product and its price in Stripe (once), and remembers their IDs in data/store.json.
const store = new JsonStore(process.env.STORE_PATH || fileURLToPath(new URL('../data/store.json', import.meta.url)));
const result = await createDigitalProduct(createStripeClient(), store);
console.log(`${result.created ? 'Created' : 'Already have'} "${PRODUCT.name}": product ${result.productId}, price ${result.priceId}`);
