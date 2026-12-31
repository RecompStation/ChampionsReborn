# Developer checks

Run these from the repository root with the native runners already built.

- Run `./Tests/Test-RTA.ps1` for a US smoke test with a temporary card.
- Run `./Tests/Test-Kelethin.ps1 -Automated` with an indexed CON donor. See the [campaign guide](../engine/docs/campaign-bridge.md) for regions, routes and checkpoint tests.
- Run `dotnet run --project Tests/RoomTests -c Release -- --rules` for room checks. See the [developer guide](../GUIDE.md) for other modes.
- See [Native Party](../engine/docs/native-party.md) for five to eight live RTA or CON clients, mixed regions, private saves and combat replays and [Local 5P lobby](../engine/docs/five-seat-prototype.md) for the fallback. `./Tests/FiveSeats.ps1` runs the separate console arena.
- Run `python engine/tests/room_stress.py --players 8 --cases menus --chat` for both campaigns, or add `--native-menu-replay` to the expanded test with `--native-actor --native-distinct --native-count=8` and `RTA_DISC_TRAVEL=0`. Use `--mixed` to alternate regions and `--native-con` to test CON. P5 through P8 open inventory, switch tabs, close inventory and open and dismiss the pause menu using controller input. The test checks all eight clients so a menu appearing on P4 also fails the run.
- Run `./Release.ps1 -PrepareOnly` to build both previews and run offline tests including `Tests/UpdateTests.py`. Run `./engine/tools/portable/python/python.exe -B Refresh-Setups.py` after it succeeds to verify and replace both local archives. The shared manifest lives in `Packaging/release-files.txt`.

Successful smoke tests and Kelethin trials remove their temporary directories. Use `-KeepArtifacts` for PowerShell or `--keep-artifacts` for Python trials and native RoomTests. Failed trials retain their working directories for diagnosis. Manual `-Checkpoints` sessions reuse `engine/build/kelethin-playtest`. Road checkpoint runs keep their Universal libraries for later stages. Multiplayer tests retain specifically requested captures and reusable guest fixtures.
