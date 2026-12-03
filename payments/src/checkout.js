// Where Stripe sends the customer after paying. The blueprint's value is the default; set SUCCESS_URL to your own page.
export const DEFAULT_SUCCESS_URL =
  'https://dashboard.stripe.com/test/workbench/blueprints/managed-payments/create-checkout-session-chapter?confirmation-redirect=create-checkout-session';

// Starts a Stripe-hosted checkout for the product, with Managed Payments on: Stripe works out and collects the
// right sales tax or VAT for the customer's location, screens for fraud and handles customer support.
// Records the session as an "open" order, so the webhook can mark it paid later.
export async function createCheckoutSession(stripe, store, { successUrl = process.env.SUCCESS_URL || DEFAULT_SUCCESS_URL } = {}) {
  const product = store.getProduct();
  if (!product) {
    throw new Error('No product yet. Run "npm run create-product" first.');
  }

  const session = await stripe.checkout.sessions.create({
    line_items: [{ price: product.priceId, quantity: 1 }],
    managed_payments: { enabled: true },
    mode: 'payment',
    success_url: successUrl,
  });

  store.saveOrder(session.id, {
    status: 'open',
    priceId: product.priceId,
    url: session.url,
    createdAt: new Date().toISOString(),
  });
  return { id: session.id, url: session.url };
}
