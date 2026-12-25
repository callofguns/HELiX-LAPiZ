import { currentPriceId } from './catalog.js';

// The website these pages belong to. After paying, Stripe sends the customer to the thank-you page with the
// session ID, and that page asks this service for the download. Leaving checkout goes back to the download page.
export const SITE = 'https://callofguns.github.io/HELiX-LAPiZ';
export const DEFAULT_SUCCESS_URL = `${SITE}/thanks.html?session_id={CHECKOUT_SESSION_ID}`;
export const DEFAULT_CANCEL_URL = `${SITE}/download.html`;

// Starts a Stripe-hosted checkout for LAPiZ, with Managed Payments on: Stripe works out and collects the right
// sales tax or VAT for the customer's location, screens for fraud and handles customer support.
// Records the session as an "open" order, so the webhook can mark it paid later.
export async function createCheckoutSession(stripe, store, {
  successUrl = process.env.SUCCESS_URL || DEFAULT_SUCCESS_URL,
  cancelUrl = process.env.CANCEL_URL || DEFAULT_CANCEL_URL,
} = {}) {
  const priceId = currentPriceId(store);
  if (!priceId) {
    throw new Error('No product yet. Run "npm run create-product" first (or set STRIPE_PRICE_ID).');
  }

  const session = await stripe.checkout.sessions.create({
    line_items: [{ price: priceId, quantity: 1 }],
    managed_payments: { enabled: true },
    allow_promotion_codes: true, // shows the box for a discount code; the codes themselves live in Stripe
    mode: 'payment',
    success_url: successUrl,
    cancel_url: cancelUrl,
  });

  store.saveOrder(session.id, {
    status: 'open',
    priceId,
    url: session.url,
    createdAt: new Date().toISOString(),
  });
  return { id: session.id, url: session.url };
}

// Whether a checkout was paid for LAPiZ, asked of Stripe itself (so it's right even on a host that forgets its
// files). It checks the product, not the price, so people who bought before a price change can still download.
// Only a paid session gets the download link; an unknown session is simply "not paid".
export async function getPurchase(stripe, sessionId, { findInstaller = latestInstallerUrl } = {}) {
  if (!/^cs_(test|live)_[A-Za-z0-9]+$/.test(sessionId ?? '')) return { paid: false };

  let session;
  try {
    session = await stripe.checkout.sessions.retrieve(sessionId);
  } catch (error) {
    if (error.statusCode === 404 || error.code === 'resource_missing') return { paid: false };
    throw error;
  }
  if (session.payment_status !== 'paid') return { paid: false };

  const productId = await sellingProductId(stripe);
  if (productId) {
    const items = await stripe.checkout.sessions.listLineItems(sessionId, { limit: 10 });
    const productOf = (item) => (typeof item.price?.product === 'string' ? item.price.product : item.price?.product?.id);
    if (!items.data.some((item) => productOf(item) === productId)) return { paid: false };
  }
  return { paid: true, email: session.customer_details?.email ?? null, downloadUrl: await findInstaller() };
}

// The product being sold: the product of STRIPE_PRICE_ID (looked up once), or none when that isn't set.
let knownProduct = null;
async function sellingProductId(stripe) {
  const priceId = process.env.STRIPE_PRICE_ID;
  if (!priceId) return null;
  if (knownProduct?.priceId !== priceId) {
    const price = await stripe.prices.retrieve(priceId);
    knownProduct = { priceId, productId: typeof price.product === 'string' ? price.product : price.product.id };
  }
  return knownProduct.productId;
}

// The newest LAPiZ installer on GitHub (falls back to the release page if GitHub can't be reached).
export async function latestInstallerUrl() {
  const fallback = 'https://github.com/callofguns/HELiX-LAPiZ/releases/latest';
  try {
    const response = await fetch('https://api.github.com/repos/callofguns/HELiX-LAPiZ/releases/latest',
                                 { headers: { accept: 'application/vnd.github+json', 'user-agent': 'lapiz-payments' } });
    if (!response.ok) return fallback;
    const release = await response.json();
    return release.assets?.find((asset) => asset.name.endsWith('-setup.exe'))?.browser_download_url ?? fallback;
  } catch {
    return fallback;
  }
}
