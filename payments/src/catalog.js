// What's for sale: LAPiZ itself, $10.00, one-time. The tax code is Stripe's "Downloadable Software - personal use"
// (txcd_10202000), which is eligible for Managed Payments (docs.stripe.com/payments/managed-payments/eligibility).
export const PRODUCT = {
  name: 'LAPiZ',
  description: 'A wavetable synth for FL Studio (VST3, 64-bit Windows), with automatic updates.',
  taxCode: 'txcd_10202000',
  currency: 'usd',
  unitAmount: 1000, // in cents
};

// Creates the product (with its default price) in Stripe, once. The IDs are kept in the store, so running
// this again reuses them instead of creating a duplicate product.
export async function createDigitalProduct(stripe, store) {
  const existing = store.getProduct();
  if (existing) return { ...existing, created: false };

  const product = await stripe.products.create({
    name: PRODUCT.name,
    description: PRODUCT.description,
    tax_code: PRODUCT.taxCode,
    default_price_data: {
      currency: PRODUCT.currency,
      unit_amount: PRODUCT.unitAmount,
    },
  });

  const priceId = typeof product.default_price === 'string' ? product.default_price : product.default_price?.id;
  if (!priceId) throw new Error(`Stripe created product ${product.id} without a default price.`);

  store.saveProduct({ productId: product.id, priceId });
  return { productId: product.id, priceId, created: true };
}

// The price to sell. On a host that can't keep files (like Vercel), set STRIPE_PRICE_ID to the price that
// `npm run create-product` printed; otherwise it comes from the store.
export function currentPriceId(store) {
  return process.env.STRIPE_PRICE_ID || store.getProduct()?.priceId || null;
}
