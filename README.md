# Champions Return to Arms for Windows

Unofficial, experimental Windows x64 project based on [PS2 Native Recomp](https://github.com/exoteric33/ps2-native-recomp) at commit b33a00b495a58476b037090f9ff30070fd18a61c. The modified engine includes PS2 hardware services and dynamic translation.

## Play

Download **Champions-Setup.zip** from Releases when available. Extract it to a short writable path, install the .NET 10 Desktop Runtime for Windows x64 and run Champions.exe. Choose your own unmodified US v2.00 disc image (SLUS-209.73) and click **Build game**. The first build downloads tools and libraries. Keep the ISO available. See [the player guide](README.txt) for the accepted checksum, controls, saves and limitations.

## Build and publish both setup packages

Run ` .\Release.ps1 ` in PowerShell with the .NET 10 SDK and Python 3. See the [release checklist](RELEASING.md) for versioning, testing, GitHub publishing and rollback.

## Linux setup (experimental)

Run `python3 Linux/package_linux.py` to create `Champions-Setup-Linux.tar.gz`.
Extract into a fresh folder on x86-64 Linux and run `./Champions.sh`.
See [Linux instructions](Linux/README.md) for prerequisites and online play.

## Internet Game (experimental)

[Self-host the room service](Rooms/README.md) for private two-to-four-player
games with direct UDP and automatic relay fallback. Give everyone the same
rooms.url.txt beside Champions.exe. The separate Direct LAN option supports
two players. Use new characters and test saves.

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
