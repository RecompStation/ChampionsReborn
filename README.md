# Champions Return to Arms for Windows

Unofficial, experimental Windows x64 project based on [PS2 Native Recomp](https://github.com/exoteric33/ps2-native-recomp) at commit b33a00b495a58476b037090f9ff30070fd18a61c. The modified engine includes PS2 hardware services and dynamic translation.

## Play

Download **Champions-Setup.zip** from Releases when available. Extract it to a short writable path, install the .NET 10 Desktop Runtime for Windows x64 and run Champions.exe. Choose your own unmodified disc image and click **Build game**. The first build downloads tools and libraries. Keep the ISO available. See [the player guide](README.txt) for the accepted checksum, controls, saves and limitations.

## Disc profiles in this checkout

The launchers identify the disc by size and SHA-256. The build also checks SYSTEM.CNF and the boot executable before translation. Published v0.1.1 packages still require USA v2.00.

| Disc | Boot file | Support |
| --- | --- | --- |
| USA v2.00 NTSC | SLUS_209.73 | Existing enhancements and online rooms |
| Europe v1.01 PAL | SLES_530.39 | Experimental enhancements and online rooms with original language selection |

Use **Choose ISO** on Windows or `./Champions.sh --choose` on Linux to switch. Each disc has a separate build, progress folder and snapshots. Existing USA saves stay in place. Display and input preferences are shared. Both editions use the shared menu, camera, save prompt and multiplayer modifications. Rebuild existing installations after replacing setup files. Start a fresh session instead of resuming an older snapshot. Custom labels are English. Use matching editions for multiplayer testing. Mixed-edition synchronization is unverified and saves are separate.

To add another verified revision, add a unique ID and game directory to [the catalog](engine/profiles.json) with the disc and boot hashes, size in bytes, languages and SYSTEM.CNF fields. Start with `patchSet` set to `original`. Never reuse US addresses without verifying the new executable. Test with `python engine/tests/rta_profiles.py` and build locally from the matching disc. Keep disc images and generated game files out of Git.

## Build and publish both setup packages

Run ` .\Release.ps1 ` in PowerShell with the .NET 10 SDK and Python 3. See the [release checklist](RELEASING.md) for versioning, testing, GitHub publishing and rollback.

## Linux setup (experimental)

Maintainers need Python 3 and the .NET 10 SDK to run `python3 Linux/package_linux.py`.
Players get a self-contained online bridge and automatic local tool setup on first launch.
Extract into a fresh folder on x86-64 Linux and run `./Champions.sh`.
See [Linux instructions](Linux/README.md) for prerequisites and online play.

## Internet Game (experimental)

[Self-host the room service](Rooms/README.md) for private two-to-four-player
games. Give everyone the same
rooms.url.txt beside Champions.exe. The separate Direct LAN option supports
two players. Use test saves. For online character creation, rebuild with the same updated
launcher and disc edition on every machine. Select Import and use the original
character browser to choose a character or go Back. Other players
see a waiting message. Confirming sends the chosen character record to
the room. Only import with trusted players. Older launchers cannot exchange characters.

Use the same build and disc edition on every machine. Internet rooms now
confirm party slots at startup and after loading each area. Older launchers
cannot complete this handshake. For legacy compatibility, set
`RTA_PARTY_V1=0` on every peer before opening the launcher.
USA v2.00 Internet Game now uses Original Loop over the room relay by
default. Start a fresh game with matching builds on every device. To use
the Definitive fallback, set RTA_ORIGINAL_LOOP=0 on every device before
starting the launcher. European builds keep their existing room settings.
The launcher negotiates controller and command support with all peers.
Look for `disc loop negotiated` in `room.log` to verify Original Loop.

From the repository root, build and test the service with the .NET 10 SDK.

```powershell
dotnet build Rooms -c Release
dotnet run --project RoomTests -c Release
```

The network tests start a loopback server, exercise two through four seats,
verify per-frame input order, simulate UDP loss and check relay-only rooms.
For an optional game test, run `dotnet run --project RoomTests -c Release -- --game`
after building the Windows game with a local games/rta/disc.iso. This starts
four game processes and uses isolated test saves under engine/games/rta/room-tests.
Running package.py also creates Champions-Rooms.zip when Rooms is present.

## Attribution

See [engine/LICENSE](engine/LICENSE) for the upstream MIT notice and [the player guide](README.txt) for widescreen credits. Game data is supplied locally by the player.
