# Champions Reborn rooms

## Online campaigns

Select **Play** on Windows or Linux, then **New Game → Online Multiplayer**.
Use an official pack and an updated game build. Hosts can set **Max Players**
from 2 to 8 in Lobby Options. Guests join by code and adopt the host's limit.
The host can start alone or when everyone present has chosen a character.
Campaigns support both US and EU editions of CON and RTA. Arena stays capped
at four players. Only the primary window can write to Universal Saves.

Adjustable rooms require a relay supporting gameplay version 5109. The
service still recognises older fixed-size clients on versions 5105–5108.
Different gameplay versions cannot join one another.

For a private development relay, build Rooms and Tests/RoomTests in Release
mode. Run the following from the repository root in PowerShell.

```powershell
$env:ROOM_LOOPBACK_ONLY='1'
dotnet Tests/RoomTests/bin/Release/net10.0/RoomTests.dll --network-stress --adjustable --native-count=8 --mixed
```

Reborn gameplay requests the versioned subprotocol with a final
`.c<64 lowercase hex digits>` identifying the compiled rules. Match both
the gameplay version and the entire fingerprint before admitting a guest.
Original keeps the existing protocol. Upgrade the service before using
Reborn online. The relay does not install content or interpret saves.

One operator runs the service. Everyone playing uses the same service URL.
The service handles private codes, UDP endpoint discovery and fallback
relay traffic. No game files, save files, ISO or game build belong on the server.

## Configure an independent fork

A fresh clone has no multiplayer provider or automatic update repository. For an offline distribution leave both real files absent. To configure a project, copy project.example.json to project.json in the checkout root, then set a unique projectId, a display name and the GitHub owner/repository for updates. Use an empty updateRepository to disable both manual and automatic launcher updates. The project ID accepts 1 to 63 lowercase ASCII letters, digits and hyphens and must start with a letter or digit. Keep it stable across releases.

Copy rooms.url.example.txt to rooms.url.txt and replace the example URL with your own relay. Both files are ignored by Git and included in your local setup archives when present. They are public configuration. Never include credentials. Both packagers check the configured GitHub repository against the checkout's origin. The upstream ID and update repository are reserved for each other. Run the package scripts from the intended checkout with the correct origin.

Players can switch between compatible servers by replacing the single line in rooms.url.txt beside ChampionsReborn.exe or Champions.sh and restarting. Leave project.json alone. Removing the URL file disables the bundled online service. A locally specified Windows RTA_ROOM_URL override takes precedence for testing. The original installation's settings take precedence over downloaded stages. A missing project file disables online play and update downloads. To migrate an installation predating project IDs, extract a fresh setup into its own folder and rebuild from your ISO.

Source checkouts use Git for updates. Packaged launchers contact only their configured repository and require a matching project ID and repository in the extracted package before building or activating it. Changing a project's ID or repository requires a fresh installation. Keep the existing setup archive names for fork releases.

The client sends X-Champions-Project during the WebSocket upgrade. Set ROOM_PROJECT_ID on the server to match. Strict mode is the default and rejects missing or different IDs before assigning a room. ROOM_ALLOW_LEGACY=1 temporarily allows clients without a header and weakens isolation. Never use that setting on a strict server. The identifier prevents accidental use. Anyone modifying a client can copy it.

The defaults allow 60 upgrade attempts and 12 host requests per source IP per minute, in addition to the global limits of 128 upgraded connections and 64 rooms. Tune ROOM_CONNECTIONS_PER_MINUTE and ROOM_CREATIONS_PER_MINUTE in .env for shared networks. The provided gateway overwrites X-Champions-IP. Only enable ROOM_TRUST_GATEWAY behind that trusted proxy and keep the backend port private.

## Edition compatibility

Update the service before distributing clients that support mixed editions.
Staged rooms negotiate the WebSocket subprotocol `champions.us200.v1.g1`
and use the CR60 greeting for US 2.00 simulation on both editions. A proxy
must pass the WebSocket subprotocol through. Legacy CR03 and CR50 rooms
still work separately. A profile mismatch returns EDITION before assigning
a seat. Direct LAN remains separate.

The g1 suffix identifies the gameplay rules. Bump OnlineRoom.GameplayVersion
for incompatible balance, content or simulation changes independently of
the launcher version and save format. Only gameplay version 1 can fall back
to the original us200.v1 protocol or an edition-specific service. A mismatch
returns GAMEPLAY to updated peers before joining. The launcher declares
compatibility. Locally modified files are not inspected.
Run the RoomTests --rules and --editions checks before rollout.

## Host on a public Linux server

1. Use a public server with Docker Engine and Docker Compose v2. Point a
   DNS A record such as rooms.example.org directly at its public IPv4 address.
   Use a server near the players. The server needs inbound TCP 80 and 443
   for Caddy and UDP 20974 for direct path discovery. Players do not need
   to forward ports. If UDP is unavailable the WebSocket relay still works.
2. Extract Champions-Rooms.zip and enter the directory containing compose.yaml.
   The same files are in the repository under Rooms. Replace the sample
   domain in the following commands with the real hostname.

```sh
printf '%s\n' 'ROOM_DOMAIN=rooms.example.org' 'ROOM_PROJECT_ID=my-fork' 'ROOM_ALLOW_LEGACY=0' > .env
docker compose up -d --build
docker compose logs --tail 40
curl -fsS https://rooms.example.org/health
```

3. Wait for the health check to return `Champions rooms v1`. If certificate
   issuance fails, check DNS, firewall and Caddy logs. The service and
   gateway use Docker's private network. Only the gateway publishes HTTP.
4. Give players your matching project.json and a **rooms.url.txt** containing just
   `wss://rooms.example.org/rooms`. Put it beside ChampionsReborn.exe and restart
   the launcher. Use the same current game build everywhere. See below.
5. Stop with `docker compose down`. To update, replace the server source
   files, preserve .env and the certificate volume, and run the build
   command again. Restarting the service ends active rooms.

## Play

Choose Online Multiplayer > Host New Game. Share the
four-digit code privately. Both campaigns support up to eight players.
Guests choose Join Existing Game, paste the code with Ctrl+V or adjust
digit pairs with the D-pad, then select Join. The host can start alone
and stay online with the updated server and client. Competitive Arena
requires at least two players. Starting locks the roster.
If an older character lobby ignores a solo start for two seconds, the host
can confirm Start Solo (Offline) to leave the room and play locally.
Update the server and all clients together before hosting adjustable rooms.
Direct LAN is the separate two-player IP mode and needs no service.

## Local service test

With the .NET 10 SDK, run this from the extracted service directory.

```sh
ROOM_PROJECT_ID=my-fork ROOM_LOOPBACK_ONLY=1 dotnet run --project Rooms.csproj -c Release -- --urls http://127.0.0.1:20975
```

Use a matching project.json. Loopback mode binds both the web service and
UDP discovery to the local machine and picks a free UDP port. For Windows
loopback tests only use `ws://127.0.0.1:20975/rooms` in rooms.url.txt.
Other PCs need the public WSS endpoint. The launcher also accepts
RTA_ROOM_URL as an override. Set RTA_RELAY_ONLY=1 before launching to
test a client with direct UDP disabled. A health check tests the web
endpoint only. To verify play, join with multiple clients and review the
[room] entries in each game log. Counts at startup can change as paths settle.

## Character lobbies

The USA v2.00 launcher requests the character lobby with
`X-Champions-Characters: 1`. Update the service before distributing the
launcher. Legacy clients continue to use separate rooms on the same service.
The service sees lobby profile names, class, level, race and mode. Updated
character lobbies also share the selected character name (up to 15 display
characters) with the service and other updated players in the room. Character
records and campaign data use the encrypted relay after GO. Joining or
changing a selection cancels a pending start. Every seat must acknowledge
the current roster before the service freezes membership.

## Limitations and trust

This is an experimental input synchronization service for trusted players.
Everyone in a room sees the other players' network endpoints. The server
distributes keys over WSS and must be trusted. Pairwise inputs use AES-GCM.
The service has no player accounts, identity verification or moderation.
Updated clients send a self-selected lobby name. Older hosts still get eight digits. The service limits failed joins to eight per address per minute. Enable ROOM_TRUST_GATEWAY only behind the supplied proxy with port 8080 private.

Anyone with the room code can take an open seat. Do not publish codes.
Limit access and monitor bandwidth if hosting beyond a group of friends.
The service limits room count and message rates. An unused lobby expires
after ten minutes. The host closing the room ends the session. In a live
three- or four-player campaign, a guest can use Exit Multiplayer to leave.
Once the host confirms the native departure, the service keeps that seat
vacant and the other players continue with their original controller slots.
With an updated service and all clients advertising X-Champions-Recovery,
two- through four-player campaigns also handle guest crashes during play.
The host enables recovery when native controller exchange begins. The relay
delivers each guest's encrypted input copies together, then queues LOST
after the final complete frame if the guest disconnects. Surviving clients
drain those inputs and submit the native exit at the first missing frame.
The host can continue alone. Host loss always ends the guest sessions.
When every participant advertises X-Champions-Isolation, the host may also
report a missing controller batch after waiting 23 seconds. The relay checks
20 seconds of silence and the last committed batch count under the room lock.
Only an ordered LOST message allows clients to continue. In a 5–8 player
room the runtime preserves the seat and actor.
Rooms without this negotiation keep their previous disconnect behavior.
Host loss, unsafe transitions and inconsistent state can still end a room.

In a staged lobby with a versioned host, a guest
leaving cancels pending starts and frees the seat. Remaining seats shift
down with their cards, names and portraits. If a legacy guest would need
to change seats, the room closes to prevent assigning the wrong hero.

### Host authority and connection recovery

For five to eight players, updated clients offer `X-Champions-Compact: 1`.
The relay appends `COMPACT1` to the AUTH3 start message only if every
participant supports it. The choice stays with the room across reconnects.
Older relays and mixed client groups keep the 412-byte controller packets.

In compact rooms a controller batch can use 162 bytes per recipient when
the 130-byte command area and 120-byte reserved area are both zero. Each
client restores the zeros before checking the full native frame. Any
nonzero byte in either area selects the full format for that sample.
Host state, imports and parties of up to four players are unchanged.

### Lossless transport

Clients offer `X-Champions-Transport: 1` independently of compact controllers.
The server appends `TRANSPORT1` to GO only for an AUTH3 party where every
seat opted in. An older client or server keeps the prior wire format.

The sender can group up to eight consecutive controller deliveries already
in a recipient's queue. It never waits for another packet. The bundle starts
with byte 246 and each original encrypted record has a little-endian uint16
length prefix. Resume cursors count individual records, even if the relay
groups them differently on replay. Other messages preserve queue order.

The host compares the existing Brotli encoding with a second encoding using
the bytewise difference (XOR) of the 784-byte hero section against the last
ordered opening record in the same generation and area. Only a smaller
result uses the alternate encrypted record type. Full snapshots and refreshes
remain independent. Guests reconstruct the original bytes in serial order
before releasing them to the game, including after a replay.

### Measuring relay load

The local .NET meter `Champions.Rooms` exposes sent application bytes, sends
by message kind and remaining queue depth. Use `dotnet-counters monitor
--process-id <pid> --counters Champions.Rooms,System.Runtime` in a diagnostics
environment with access to that process. Counters exclude TCP, TLS and
WebSocket framing. No public diagnostic endpoint is needed.

After building the relay and tests as above, run a private benchmark with
`dotnet Tests/RoomTests/bin/Release/net10.0/RoomTests.dll --network-stress --adjustable --native-count=8 --mixed --traffic-bench`.
Four simultaneous rooms each run 240 synthetic steps paced at 20 Hz. The
step timer includes client processing and excludes pacing sleeps. Relay
totals include setup and teardown. For a previous compact-only relay, set
`RTA_TEST_LEGACY_ROOM_DLL` to its local DLL and add `--expect-old-transport`.
The test checks the delayed controller data and both records per step.
Use native mixed-edition tests separately for actual gameplay traffic.

### Authority and replay

In compatible staged rooms the launcher offers `X-Champions-Authority: 3`.
Only an all-capable relay room with canonical timing can accept
`GO ISOLATION AUTH3`. Keep the per-connection ticket private. The relay
forwards the host's encrypted, ordered state updates to the original seats.
It does not run the game or store a player's save library. Deploy the
matching Rooms service separately from the launcher.

Each step has an opening state and a host decision record. When commands
are present, the host first commits the ordered batch. These messages share
one sequence across areas. A guest may ask the relay to replay a missing
record for its seat or request a new state update from the host. Old
protocols cannot consume these messages and keep their existing fallback.

The host can retire a guest whose simulation persistently disagrees with
the confirmed history. The relay delivers the same final input boundary
to every survivor. A guest cannot retire another seat. Expanded parties
park the lost character and pause saving until the remaining clients
confirm a fresh character match.

On an unexpected socket interruption the running launcher has up to 3.6
seconds to resume with its ticket and replay missing packets. The relay
holds the connection for up to 4.5 seconds. A slow peer can still stall
play. When recovery fails, normal guest isolation or room closure applies.
There is no host migration, replacement player or resume after restarting
the game. Older rooms use their existing synchronization mode.

