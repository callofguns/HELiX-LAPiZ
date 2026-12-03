// The digital product for sale, exactly as the Stripe blueprint describes it: a one-time e-book at $10.00,
// with a tax code that's eligible for Managed Payments (txcd_10103100: digital books).
export const PRODUCT = {
  name: 'Hamlet (e-book)',
  taxCode: 'txcd_10103100',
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
