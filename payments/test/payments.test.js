import { test } from 'node:test';
import assert from 'node:assert/strict';
import { mkdtempSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import Stripe from 'stripe';
import { createApp } from '../src/app.js';
import { createDigitalProduct, updateProductPrice } from '../src/catalog.js';
import { createCheckoutSession, DEFAULT_CANCEL_URL, DEFAULT_SUCCESS_URL, getPurchase } from '../src/checkout.js';
import { JsonStore } from '../src/store.js';
import { createStripeClient, STRIPE_API_VERSION } from '../src/stripeClient.js';
import { handleStripeEvent } from '../src/webhooks.js';

// A stand-in for the Stripe API that records what it was asked, so nothing here talks to Stripe.
function fakeStripe() {
  const calls = { products: [], sessions: [] };
  const real = new Stripe('sk_test_offline', { apiVersion: STRIPE_API_VERSION }); // only for signing webhooks, offline
  return {
    calls,
    webhooks: real.webhooks,
    products: { create: async (params) => { calls.products.push(params); return { id: 'prod_test', default_price: 'price_test' }; } },
    prices: { retrieve: async (id) => ({ id, product: 'prod_test' }) },
    checkout: { sessions: {
      create: async (params) => { calls.sessions.push(params); return { id: 'cs_test_1', url: 'https://checkout.stripe.com/c/pay/cs_test_1' }; },
      retrieve: async (id) => {
        if (id === 'cs_test_unknown') throw Object.assign(new Error('No such checkout.session'), { statusCode: 404, code: 'resource_missing' });
        return { id, payment_status: id.startsWith('cs_test_paid') ? 'paid' : 'unpaid', customer_details: { email: 'buyer@example.com' } };
      },
      // Bought at an older price of the same product, or a different product altogether.
      listLineItems: async (id) => ({ data: [{ price: { id: 'price_old', product: id === 'cs_test_paidOther' ? 'prod_other' : 'prod_test' } }] }),
    } },
  };
}
const freshStore = () => new JsonStore(join(mkdtempSync(join(tmpdir(), 'lapiz-payments-')), 'store.json'));
const silent = { info() {}, warn() {}, error() {} };

test('the Stripe client uses the Managed Payments preview API version', () => {
  const stripe = createStripeClient('sk_test_offline');
  assert.equal(STRIPE_API_VERSION, '2026-02-25.preview');
  assert.equal(stripe.getApiField('version'), '2026-02-25.preview');
  assert.throws(() => createStripeClient(''), /STRIPE_SECRET_KEY/);
});

test('the product is created once: LAPiZ, downloadable software, $9.99', async () => {
  const stripe = fakeStripe();
  const store = freshStore();
  const first = await createDigitalProduct(stripe, store);
  const second = await createDigitalProduct(stripe, store);

  assert.deepEqual(stripe.calls.products, [{
    name: 'LAPiZ',
    description: 'A wavetable synth for FL Studio (VST3, 64-bit Windows), with automatic updates.',
    tax_code: 'txcd_10202000',
    default_price_data: { currency: 'usd', unit_amount: 999 },
  }]);
  assert.deepEqual(first, { productId: 'prod_test', priceId: 'price_test', created: true });
  assert.equal(second.created, false, 'running it again reuses the product');
  assert.deepEqual(new JsonStore(store.path).getProduct(), { productId: 'prod_test', priceId: 'price_test' }, 'the IDs are saved');
});

test('a Checkout Session uses the product\'s default price, with Managed Payments on', async () => {
  const stripe = fakeStripe();
  const store = freshStore();
  await assert.rejects(createCheckoutSession(stripe, store), /create-product/, 'needs the product first');

  await createDigitalProduct(stripe, store);
  const session = await createCheckoutSession(stripe, store, { successUrl: DEFAULT_SUCCESS_URL, cancelUrl: DEFAULT_CANCEL_URL });
  assert.deepEqual(stripe.calls.sessions, [{
    line_items: [{ price: 'price_test', quantity: 1 }],
    managed_payments: { enabled: true },
    allow_promotion_codes: true,
    mode: 'payment',
    success_url: 'https://callofguns.github.io/HELiX-LAPiZ/thanks.html?session_id={CHECKOUT_SESSION_ID}',
    cancel_url: 'https://callofguns.github.io/HELiX-LAPiZ/download.html',
  }]);
  assert.equal(session.url, 'https://checkout.stripe.com/c/pay/cs_test_1');
  assert.equal(store.getOrder('cs_test_1').status, 'open', 'the order is remembered as open');
});

test('checkout.session.completed marks the order paid, once', () => {
  const store = freshStore();
  store.saveOrder('cs_test_1', { status: 'open' });
  const event = {
    id: 'evt_1', type: 'checkout.session.completed', created: 1764720000,
    data: { object: { id: 'cs_test_1', payment_status: 'paid', amount_total: 1087, currency: 'usd',
                      total_details: { amount_tax: 87 }, customer_details: { email: 'buyer@example.com' } } },
  };
  const result = handleStripeEvent(event, store);
  assert.equal(result.order.status, 'paid');
  assert.equal(result.order.amountTax, 87);
  assert.equal(result.order.customerEmail, 'buyer@example.com');
  assert.equal(handleStripeEvent(event, store).duplicate, true, 'a repeated event changes nothing');
  assert.equal(handleStripeEvent({ type: 'payment_intent.created', data: { object: {} } }, store).handled, false);
});

test('the web service: checkout redirects to Stripe, and the webhook only accepts signed events', async (t) => {
  const stripe = fakeStripe();
  const store = freshStore();
  await createDigitalProduct(stripe, store);
  const secret = 'whsec_test_offline';
  const server = createApp({ stripe, store, webhookSecret: secret, logger: silent }).listen(0);
  t.after(() => server.close());
  const base = `http://127.0.0.1:${server.address().port}`;

  const redirect = await fetch(`${base}/create-checkout-session`, { method: 'POST', redirect: 'manual' });
  assert.equal(redirect.status, 303);
  assert.equal(redirect.headers.get('location'), 'https://checkout.stripe.com/c/pay/cs_test_1');
  const asJson = await fetch(`${base}/create-checkout-session`, { method: 'POST', headers: { accept: 'application/json' } });
  assert.deepEqual(await asJson.json(), { id: 'cs_test_1', url: 'https://checkout.stripe.com/c/pay/cs_test_1' });

  const payload = JSON.stringify({
    id: 'evt_2', type: 'checkout.session.completed', created: 1764720000,
    data: { object: { id: 'cs_test_1', payment_status: 'paid', amount_total: 1000, currency: 'usd' } },
  });
  const forged = await fetch(`${base}/webhook`, { method: 'POST', headers: { 'content-type': 'application/json', 'stripe-signature': 't=1,v1=forged' }, body: payload });
  assert.equal(forged.status, 400, 'an unsigned or forged event is rejected');
  assert.equal(store.getOrder('cs_test_1').status, 'open');

  const signature = stripe.webhooks.generateTestHeaderString({ payload, secret });
  const signed = await fetch(`${base}/webhook`, { method: 'POST', headers: { 'content-type': 'application/json', 'stripe-signature': signature }, body: payload });
  assert.equal(signed.status, 200);
  assert.equal(store.getOrder('cs_test_1').status, 'paid', 'a signed checkout.session.completed marks the order paid');
});

test('the price can come from STRIPE_PRICE_ID (for hosts that can\'t keep files)', async (t) => {
  const stripe = fakeStripe();
  process.env.STRIPE_PRICE_ID = 'price_from_env';
  t.after(() => { delete process.env.STRIPE_PRICE_ID; });
  await createCheckoutSession(stripe, freshStore(), { successUrl: DEFAULT_SUCCESS_URL, cancelUrl: DEFAULT_CANCEL_URL });
  assert.equal(stripe.calls.sessions[0].line_items[0].price, 'price_from_env');
});

test('only a paid checkout gets the download link', async () => {
  const stripe = fakeStripe();
  const findInstaller = async () => 'https://example.com/LAPiZ-setup.exe';
  assert.deepEqual(await getPurchase(stripe, 'cs_test_paid', { findInstaller }),
                   { paid: true, email: 'buyer@example.com', downloadUrl: 'https://example.com/LAPiZ-setup.exe' });
  assert.deepEqual(await getPurchase(stripe, 'cs_test_unpaid', { findInstaller }), { paid: false });
  assert.deepEqual(await getPurchase(stripe, '../../etc', { findInstaller }), { paid: false }, 'a malformed ID is refused without asking Stripe');
});

test('the thank-you page can ask the service from the website', async (t) => {
  const stripe = fakeStripe();
  const server = createApp({ stripe, store: freshStore(), webhookSecret: 'whsec_x', logger: silent,
                             findInstaller: async () => 'https://example.com/LAPiZ-setup.exe' }).listen(0);
  t.after(() => server.close());
  const response = await fetch(`http://127.0.0.1:${server.address().port}/purchase/cs_test_paid`);
  assert.equal(response.headers.get('access-control-allow-origin'), 'https://callofguns.github.io');
  assert.equal((await response.json()).paid, true);
});

test('changing the price makes a new default price and switches the old one off', async () => {
  const calls = [];
  const prices = { price_old: { id: 'price_old', unit_amount: 1000, currency: 'usd' } };
  const stripe = {
    prices: {
      retrieve: async (id) => prices[id],
      create: async (params) => { calls.push(['create', params]); prices.price_new = { id: 'price_new', ...params }; return prices.price_new; },
      update: async (id, params) => { calls.push(['update price', id, params]); return {}; },
    },
    products: { update: async (id, params) => { calls.push(['update product', id, params]); return {}; } },
  };
  const store = freshStore();
  store.saveProduct({ productId: 'prod_test', priceId: 'price_old' });

  const result = await updateProductPrice(stripe, store);
  assert.deepEqual(calls, [
    ['create', { product: 'prod_test', currency: 'usd', unit_amount: 999 }],
    ['update product', 'prod_test', { default_price: 'price_new' }],
    ['update price', 'price_old', { active: false }],
  ]);
  assert.equal(result.changed, true);
  assert.equal(store.getProduct().priceId, 'price_new');
  assert.equal((await updateProductPrice(stripe, store)).changed, false, 'running it again does nothing');
});

test('the purchase check looks at the product, so buyers from before a price change can still download', async (t) => {
  const stripe = fakeStripe();
  process.env.STRIPE_PRICE_ID = 'price_new';
  t.after(() => { delete process.env.STRIPE_PRICE_ID; });
  const findInstaller = async () => 'https://example.com/LAPiZ-setup.exe';
  assert.equal((await getPurchase(stripe, 'cs_test_paid', { findInstaller })).paid, true, 'paid at an older price of LAPiZ');
  assert.equal((await getPurchase(stripe, 'cs_test_paidOther', { findInstaller })).paid, false, 'paid for something else');
  assert.deepEqual(await getPurchase(stripe, 'cs_test_unknown', { findInstaller }), { paid: false }, 'an unknown session is just not paid');
});
