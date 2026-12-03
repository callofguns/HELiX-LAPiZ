import { mkdirSync, readFileSync, writeFileSync, renameSync } from 'node:fs';
import { dirname } from 'node:path';

// A small JSON-file datastore for the Stripe identifiers this service needs to remember:
//   product:  the Stripe product and its default price (created once, reused for every checkout)
//   orders:   one per Checkout Session, keyed by the session ID, with its status ("open" until Stripe
//             tells us it's paid, then "paid")
// Writes go to a temporary file first and are then renamed into place, so a crash can't leave half a file.
export class JsonStore {
  constructor(path) {
    this.path = path;
    this.data = { product: null, orders: {} };
    try {
      this.data = { ...this.data, ...JSON.parse(readFileSync(path, 'utf8')) };
    } catch (error) {
      if (error.code !== 'ENOENT') throw error; // no file yet is fine; a damaged one is not
    }
  }

  save() {
    mkdirSync(dirname(this.path), { recursive: true });
    const temporary = `${this.path}.tmp`;
    writeFileSync(temporary, JSON.stringify(this.data, null, 2));
    renameSync(temporary, this.path);
  }

  getProduct() {
    return this.data.product;
  }

  saveProduct({ productId, priceId }) {
    this.data.product = { productId, priceId };
    this.save();
  }

  getOrder(sessionId) {
    return this.data.orders[sessionId] ?? null;
  }

  saveOrder(sessionId, fields) {
    this.data.orders[sessionId] = { ...(this.data.orders[sessionId] ?? {}), sessionId, ...fields };
    this.save();
    return this.data.orders[sessionId];
  }
}
