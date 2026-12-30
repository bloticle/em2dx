# EM2DX Pin Trader service

This package is the standalone Python host. The public Worker uses the separate Pin-Cloudflare.zip and a separate database. Run only one backend for a community.

One operator runs this service for everyone in a trading community. Players use their existing Steam session. Do not distribute the server key, database, proxy configuration or session files with the game.

## Local staging on Windows

Use Python 3.13. Extract the server archive to a persistent, private directory. Run these commands there.

```powershell
py -3.13 -m venv .venv
& .\.venv\Scripts\python.exe -m pip install -r requirements.txt
& .\.venv\Scripts\python.exe -B test_service.py
```

Supply STEAM_WEB_API_KEY through the server process environment or secret manager. The service will exit if the variable is empty. Use a key authorized to validate tickets for app 245300 via [Valve's API](https://partner.steamgames.com/doc/webapi/ISteamUserAuth). Verify a real login before launch. Keep errors and request URLs from outbound Steam calls out of logs.

```powershell
& .\.venv\Scripts\python.exe -B server.py
```

The listener binds to 127.0.0.1 on PIN_PORT (default 8771). For local testing create em2dx_pins.ini beside DEM2.exe with [Pins] on one line and Server=http://127.0.0.1:8771 on the next. The example shipped with the game points to the public Cloudflare host. Install the matching PinShop update with the standard installer. Skipping Neverwas skips the shop movie too.

## Shared server

- Configure PIN_ORIGIN with the public HTTPS origin, for example `https://pins.example.org`. Set the same origin under [Pins] as Server in the game INI. Omit paths and trailing slashes. Distribute that one client setting with the release. The INI contains no secrets.
- Terminate TLS at a reverse proxy on that host. Restrict the host and allow only POST /v1. Forward Authorization, disable caching and body/header logs, cap bodies at 6 KiB and rate-limit requests including sign-ins. Do not expose SQLite, environment files or the Python directory. The app itself listens only on loopback.
- Use one service with a persistent local volume. PIN_DB defaults to inventory.sqlite3 alongside server.py. Schedule SQLite online backups and rehearse a restore with the service stopped. Backups contain Steam IDs, exchange history and hashed sessions. Restrict access and revoke sessions when restoring an old backup. Keep the server clock synchronized.
- PIN_EVENT selects the JSON event file. Restart to load changes. The included preview grants six free event credits per account once for the event ID. Each row is [opening Unix second, closing Unix second exclusive, credit cost]. The sample runs from December 28, 2026 through January 10, 2027 UTC. Rows correspond to Fantasia, Happy Haunt, Be Mine, A Very Important Date, 2013 and Steamboat Willie. Set the dates and costs before launch. A new event ID issues a new budget. No real money or save currency changes hands.
- Steam tickets use identity em2dx.pins.v1. A verified session lasts 24 hours. Steam friend names and membership checks stay on each PC. The server enforces mutual sharing permission between authenticated accounts. It cannot independently observe unfriending. Unshare revokes access and closes that pair's open offers. There is no chat or trade bot.
- Trade reservations last seven days. The service stores at most 24 open offers per player and shows the latest 36 entries, open offers first. Mutations have transactional receipts. The Windows client keeps a DPAPI-protected session and an outstanding operation in %LOCALAPPDATA%\em2dx. Keep the same server origin to retry an interrupted request. Reconcile pending requests before switching servers.
- The legacy peer wallet stays separate. Never import player-edited save counts as authoritative stock. No live migration is included.

## Launch checks

Use a clean database. Verify the actual Steam key and app ID with a real signed-in client. Test with two consenting Steam friends. Buy duplicate pins, share in both directions, send a trade, close the sender and accept from the other PC. Reopen the sender and check both collections. Check a counteroffer, stock limits, expiry, notices, unsharing and backup restore. The local automated tests simulate Valve verification and never contact Steam.
