// Turns a raw webhook request into a verified Stripe event. Stripe signs every event with your webhook
// signing secret (STRIPE_WEBHOOK_SECRET); an event without a valid signature is rejected, so nobody can
// fake a "paid" order by posting to the webhook URL.
export function verifyStripeEvent(stripe, rawBody, signature, webhookSecret = process.env.STRIPE_WEBHOOK_SECRET) {
  if (!webhookSecret) throw new Error('STRIPE_WEBHOOK_SECRET is not set.');
  return stripe.webhooks.constructEvent(rawBody, signature, webhookSecret);
}

// What to do with each event. checkout.session.completed arrives every time a customer finishes checking out:
// the order is marked paid (when the payment has gone through) with who bought it and what they paid,
// tax included. Stripe can send the same event more than once, so handling it twice changes nothing.
export function handleStripeEvent(event, store) {
  if (event.type !== 'checkout.session.completed') {
    return { handled: false };
  }

  const session = event.data.object;
  const existing = store.getOrder(session.id);
  if (existing?.status === 'paid') {
    return { handled: true, order: existing, duplicate: true };
  }

  const order = store.saveOrder(session.id, {
    status: session.payment_status === 'paid' ? 'paid' : session.payment_status, // e.g. "unpaid" for delayed payment methods
    customerEmail: session.customer_details?.email ?? null,
    amountTotal: session.amount_total ?? null,
    amountTax: session.total_details?.amount_tax ?? null,
    currency: session.currency ?? null,
    completedAt: new Date((event.created ?? Date.now() / 1000) * 1000).toISOString(),
    eventId: event.id,
  });
  return { handled: true, order, duplicate: false };
}
