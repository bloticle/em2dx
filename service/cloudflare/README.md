# EM2DX on Cloudflare Workers

This is the hosted alternative to server.py. The Worker serves the same POST /v1 protocol. A single SQLite Durable Object keeps both inventories, reservations and receipt in one synchronous transaction. The object name em2dx-ledger-v1 and binding PinVault identify production state. Keep both names unchanged between versions. No legacy data is imported.

The EM2DX deployment uses https://em2dx.bloticle.workers.dev and the game package's docs/em2dx_pins.ini.example. Verify /health before enabling it. Both Worker routes are under the same account subdomain. Older Beetleworx clients pointing to the retired relay URL need to use https://beetleworx-relay.bloticle.workers.dev instead.

## Operator setup

Run in the cloudflare directory with Node 24 and the event.json file one level above. Keep credentials out of source, chat and game files.

```powershell
npm.cmd ci
npm.cmd test
npm.cmd run preview
.\node_modules\.bin\wrangler.cmd whoami
```

Sign in with Wrangler if needed. Verify the account, Worker name and workers.dev subdomain first. Renaming the account subdomain changes the addresses of other Workers. Check the account is on Workers Free and leave paid upgrades disabled. Set the six sale windows in event.json before distribution. Rows are opening UTC second, exclusive closing UTC second and credit cost. Each account receives the configured credits once per event ID. Reusing an event ID keeps existing balances.

```powershell
npm.cmd run deploy
.\node_modules\.bin\wrangler.cmd secret put STEAM_WEB_API_KEY
```

Enter the key only at the hidden Wrangler prompt, or add it under Workers & Pages → em2dx → Settings → Variables and Secrets as a **Secret**. Save and deploy. The key belongs to the service operator. Use the deployed host without https:// or a path for Steam registration. Secrets must stay on the server. GET /health reports whether a secret is present. Only a live Steam sign-in verifies its validity.

Use the HTTPS origin with no trailing slash as Server under [Pins] in em2dx_pins.ini beside DEM2.exe. Use the matching client and PinShop movie. Shipping goes after the live sign-in and two-account tests. Local tests run in workerd with simulated Steam validation. The Windows client test also needs the compiled x86 em2dx_pin_service_test.exe in the project. The source-only archive skips it.

## Operations

- Use one Worker per community. The included Worker needs no paid plan, cron, external database, public admin interface or custom domain. Check account-wide Workers and Durable Objects usage in the dashboard, including other Workers. Free quotas can interrupt service. There is no automatic failover to a different inventory.
- The client asks for updates every 5 to 5.5 minutes during gameplay and 20 seconds in the active shop. Opening the counter, selecting a friend and completing an action refresh immediately. After a network error, leave the client connected so its protected journal can retry the original request.
- Steam ticket validation uses app 245300 and identity em2dx.pins.v1. A session lasts 24 hours. Only ticket and session hashes are persisted. Steam IDs, pin counts, event credits, sharing permissions, trade history and receipts persist. There is no public list of accounts. Steam friendship checks are client-side. Server-side sharing requires both players' consent. Unsharing closes offers with that friend. Offers expire after seven days.
- Keep a privacy notice available to players before public launch. Verify the production event schedule, two distinct Steam accounts, a trade accepted after the sender logs out, reconnection, the collection board and unsharing. Test Cloudflare point-in-time recovery in a separate environment before depending on it. Restoring a database can undo completed trades.
