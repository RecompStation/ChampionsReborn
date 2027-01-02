# Champions Reborn cloud saves

Choose Home > Sign in with Discord (or Cloud saves when connected) in the primary launcher. Linux users need secret-tool
(libsecret-tools on Debian/Ubuntu) and an unlocked desktop keyring. Windows uses
the current user's DPAPI. No login is required for local play.

The launcher caches your Discord display name (or username if unset) at sign-in.
Use Manage > Sign in again to refresh it or add it to an existing connection.
The server keeps the name with the temporary sign-in grant until redemption or
expiry cleanup. Your multiplayer profile name is separate.

1. Approve identity access in the system browser. The browser returns a one-use
   code to a temporary loopback listener on this device. Only the initiating
   launcher can redeem it. If the browser blocks the return, cancel and use
   Manual sign-in. Enter the five-minute code in the launcher. Never share it.
2. Turn on cloud saves to back up this device. If the copies differ, choose
   which one to keep. Not now leaves syncing off. Copies are whole
   profiles, including official US/EU CON and RTA heroes and campaigns, stats,
   playtime, achievements, chosen title, multiplayer name, chat shortcut and
   comfort settings. Points are recalculated from the local achievement catalog.
   Disc files, modified libraries, display settings, device bindings, account
   credentials and multiplayer chat logs are excluded.
3. Automatic sync checks before play, after changes
   during play and on exit. A remote change during play never replaces a live
   save. When both copies change, compare and explicitly choose a copy.
   Offline play continues with local data. Check status in Cloud saves.
4. Choose Manage > Cloud backups. Restore an older version to pause automatic sync. Undo restore recovers
   the last local copy without requiring network access. Ten local backups are
   retained under Cloud/backups. They are ordinary private save files.
5. Within ten minutes of signing in, create a recovery key and store it in
   a password manager. It replaces any earlier key. To move your cloud profile
   after losing Discord access, link a new Discord identity with no cloud saves,
   enter the key and choose Recover account. Recovery invalidates all sessions
   and consumes the key. Create another key afterwards. Disconnect revokes the
   current device session while retaining local and cloud data.

## Operator notes

The launcher contacts https://84-8-151-31.sslip.io/accounts over TLS.
Use Discord application 1588937956641603800 with the exact redirect
https://84-8-151-31.sslip.io/accounts/callback and identify scope only.
The server stores the Discord ID, opaque account ID, hashed device and
recovery credentials and the newest twenty snapshots (32 MiB each).
These are readable by the operator. They are not end-to-end encrypted.
No Discord access or refresh tokens are retained. Sessions expire after 30 days.

Deploy this directory separately from Rooms in /home/ubuntu/accounts with
mode 700, a data directory owned by UID 1001 and a private .env (mode 600)
containing DISCORD_CLIENT_ID and DISCORD_CLIENT_SECRET. Never package .env or
data. Use docker compose up -d --build. Keep the container port private.
On the existing rooms_default network configure Caddy to proxy /accounts/*
to champions-accounts:8080 preserving the path, overwriting X-Champions-IP
with {remote_host} and leaving all other routes on Rooms. Disable query
and body logging. Validate before graceful reload when the relay is idle.
Check both /health and /accounts/health. If needed restore the previous Caddyfile
and reload before stopping only the accounts project. Use SQLite's online
backup API for independent database backups. Monitor disk space and capacity.
