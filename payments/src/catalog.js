// What's for sale: LAPiZ itself, $9.99, one-time. The tax code is Stripe's "Downloadable Software - personal use"
// (txcd_10202000), which is eligible for Managed Payments (docs.stripe.com/payments/managed-payments/eligibility).
export const PRODUCT = {
  name: 'LAPiZ',
  description: 'A wavetable synth for FL Studio (VST3, 64-bit Windows), with automatic updates.',
  taxCode: 'txcd_10202000',
  currency: 'usd',
  unitAmount: 999, // in cents: $9.99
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

// Makes the product's price match PRODUCT.unitAmount. Stripe prices can't be edited, so a new price is
// created, made the product's default, and the old one is switched off (existing payments keep it).
// Does nothing when the price already matches.
export async function updateProductPrice(stripe, store) {
  const current = store.getProduct();
  if (!current) throw new Error('No product yet. Run "npm run create-product" first.');

  const oldPrice = await stripe.prices.retrieve(current.priceId);
  if (oldPrice.unit_amount === PRODUCT.unitAmount && oldPrice.currency === PRODUCT.currency) {
    return { ...current, changed: false };
  }

  const newPrice = await stripe.prices.create({
    product: current.productId,
    currency: PRODUCT.currency,
    unit_amount: PRODUCT.unitAmount,
  });
  await stripe.products.update(current.productId, { default_price: newPrice.id });
  await stripe.prices.update(oldPrice.id, { active: false });

  store.saveProduct({ productId: current.productId, priceId: newPrice.id });
  return { productId: current.productId, priceId: newPrice.id, oldPriceId: oldPrice.id, changed: true };
}

// The price to sell. On a host that can't keep files (like Vercel), set STRIPE_PRICE_ID to the price that
// `npm run create-product` printed; otherwise it comes from the store.
export function currentPriceId(store) {
  return process.env.STRIPE_PRICE_ID || store.getProduct()?.priceId || null;
}
