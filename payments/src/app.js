import express from 'express';
import { createCheckoutSession } from './checkout.js';
import { handleStripeEvent, verifyStripeEvent } from './webhooks.js';

// The web service:
//   POST /create-checkout-session  starts a checkout and sends the customer to Stripe's payment page
//   POST /webhook                  receives Stripe's events (checkout.session.completed)
//   GET  /health                   a quick "is it running?" check
export function createApp({ stripe, store, webhookSecret = process.env.STRIPE_WEBHOOK_SECRET, logger = console }) {
  const app = express();

  // The webhook needs the body exactly as Stripe sent it to check the signature, so it's read raw,
  // before any JSON parsing.
  app.post('/webhook', express.raw({ type: 'application/json' }), (req, res) => {
    let event;
    try {
      event = verifyStripeEvent(stripe, req.body, req.get('stripe-signature'), webhookSecret);
    } catch (error) {
      logger.warn(`Webhook rejected: ${error.message}`);
      return res.status(400).send('Invalid signature');
    }

    try {
      const result = handleStripeEvent(event, store);
      if (result.handled && !result.duplicate) {
        logger.info(`Checkout ${result.order.sessionId} completed: ${result.order.status}`);
      }
      return res.json({ received: true });
    } catch (error) {
      logger.error(`Webhook handling failed: ${error.message}`);
      return res.status(500).send('Webhook handling failed'); // Stripe retries later
    }
  });

  app.post('/create-checkout-session', async (req, res) => {
    try {
      const session = await createCheckoutSession(stripe, store);
      // A form post goes straight to Stripe's payment page; a script asking for JSON gets the URL instead.
      if (req.accepts(['html', 'json']) === 'json') return res.json(session);
      return res.redirect(303, session.url);
    } catch (error) {
      logger.error(`Couldn't create a Checkout Session: ${error.message}`);
      return res.status(500).json({ error: "Couldn't start checkout." });
    }
  });

  app.get('/health', (req, res) => res.json({ ok: true }));
  return app;
}
