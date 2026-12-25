# Payments (Stripe Managed Payments)

A small Node service that sells a digital product through Stripe Checkout with **Managed Payments**: Stripe
works out and collects the right sales tax or VAT for each customer's location, screens for fraud, and
handles customer support and order questions.

It's separate from the plugin and the website. The website is static (GitHub Pages), which can't keep a
secret key, so checkout needs this service running somewhere that can (any Node 20+ host).

## What it does

| | |
| --- | --- |
| `npm run create-product` | Creates the product in Stripe, once: **LAPiZ**, $9.99, tax code `txcd_10202000` (Downloadable Software, personal use; eligible for Managed Payments). Its product and price IDs are saved in `data/store.json` and reused. |
| `npm run update-price` | Changes the price to the one in `src/catalog.js`: Stripe prices can't be edited, so it adds a new default price and switches the old one off. On Vercel, update `STRIPE_PRICE_ID` to the new ID it prints. |
| `POST /create-checkout-session` | Starts a Stripe-hosted checkout for that price (`mode: payment`, `managed_payments[enabled]=true`) and sends the customer to it (a 303 redirect; ask for JSON to get `{ id, url }`). Checkout has a box for a promotion code; make the codes in the Stripe Dashboard (Product catalog > Coupons). Each session is saved as an "open" order. |
| `GET /purchase/:sessionId` | For the website's thank-you page: asks Stripe whether that checkout was paid, and only then returns the download link for the newest installer. |
| `POST /webhook` | Receives `checkout.session.completed`, checks Stripe's signature, and marks the order paid, with the buyer's email, the total and the tax collected. |
| `GET /health` | Says it's running. |

It uses Stripe API version `2026-02-25.preview`, which Managed Payments needs. Managed Payments may need to be
enabled on your Stripe account first.

## Set up

1. Install: `npm install` (in this folder).
2. Copy `.env.example` to `.env` and add your keys from the Stripe Dashboard (Developers > API keys). Use
   test-mode keys (`sk_test_...`) while trying it out. Never commit `.env`. (Hosted Checkout doesn't need the
   publishable key; it's there for a future page of your own.)
3. Create the product: `node --env-file=.env scripts/create-product.js`
4. Start the service: `node --env-file=.env server.js` (port 4242 unless you set `PORT`).

## Try a test payment

1. Forward webhooks to your computer with the [Stripe CLI](https://docs.stripe.com/stripe-cli):
   `stripe listen --forward-to localhost:4242/webhook`. It prints a signing secret (`whsec_...`): put it in
   `.env` as `STRIPE_WEBHOOK_SECRET` and restart the service.
2. Start a checkout: `curl -X POST -H "Accept: application/json" localhost:4242/create-checkout-session`, and open the `url`.
3. Try different billing addresses to see how tax changes by location, then pay with the test card
   **4242 4242 4242 4242**, any future expiry date and any CVC.
4. The service logs `Checkout cs_... completed: paid`, and the order in `data/store.json` shows `"status": "paid"`.

## Tests

`npm test` checks the product and checkout requests, the webhook's signature check (with real Stripe
signatures, made offline) and the order records. It never talks to Stripe.

## Going live

Deploy this folder to a Node host, set the same environment variables there (with live keys), and add a
webhook endpoint in the Dashboard (Developers > Webhooks) pointing at `https://<your host>/webhook` for the
`checkout.session.completed` event; use that endpoint's signing secret. On Vercel, deploy this folder as the project root (`vercel.json` sends every request to `api/index.js`),
and set `STRIPE_PRICE_ID` too, since Vercel can't keep `data/store.json`.
