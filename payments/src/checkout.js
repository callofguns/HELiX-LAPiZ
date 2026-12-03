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

// Whether a checkout was paid, asked of Stripe itself (so it's right even on a host that forgets its files).
// Only a paid session gets the download link.
export async function getPurchase(stripe, sessionId, { findInstaller = latestInstallerUrl } = {}) {
  if (!/^cs_(test|live)_[A-Za-z0-9]+$/.test(sessionId ?? '')) return { paid: false };
  const session = await stripe.checkout.sessions.retrieve(sessionId);
  const priceId = process.env.STRIPE_PRICE_ID;
  if (session.payment_status !== 'paid') return { paid: false };
  if (priceId) {
    const items = await stripe.checkout.sessions.listLineItems(sessionId, { limit: 10 });
    if (!items.data.some((item) => item.price?.id === priceId)) return { paid: false };
  }
  return { paid: true, email: session.customer_details?.email ?? null, downloadUrl: await findInstaller() };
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
