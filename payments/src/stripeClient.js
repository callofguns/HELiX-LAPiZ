import Stripe from 'stripe';

// Managed Payments needs the 2026-02-25.preview API version (or later), as the Stripe blueprint specifies.
export const STRIPE_API_VERSION = '2026-02-25.preview';

// The Stripe client. The secret key comes from the environment (STRIPE_SECRET_KEY), never from the code:
// get it from the Stripe Dashboard (Developers > API keys) and put it in payments/.env.
export function createStripeClient(secretKey = process.env.STRIPE_SECRET_KEY) {
  if (!secretKey) {
    throw new Error('STRIPE_SECRET_KEY is not set. Copy .env.example to .env and add your key from the Stripe Dashboard.');
  }
  return new Stripe(secretKey, { apiVersion: STRIPE_API_VERSION });
}
