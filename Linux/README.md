# Champions Reborn for Linux (experimental)

Target system: Ubuntu 24.04 on x86-64 with a Vulkan-capable driver. Use a
fresh writable folder on a Linux filesystem. The build downloads pinned
graphics libraries and recompiles from your own US v2.00 disc locally.
Keep the ISO in place after building. No Wine or Windows installation is needed.

Install the prerequisites on Ubuntu:

    sudo apt update
    sudo apt install build-essential clang cmake ninja-build libsdl2-dev python3 python3-tk pkg-config curl unzip git libvulkan1

From the extracted Champions-Reborn folder:

    ./Champions.sh

Choose the ISO on first launch. You can also supply it explicitly:

    ./Champions.sh "/path/to/your disc.iso"

Run the same launcher for future sessions. Options include --choose,
--build-only, --rebuild, --resume and --offline. Use --rebuild after an
update. F1 opens the runtime menu. Use Options > Display in game.
This launcher uses a file picker and terminal instead of Windows Forms.

Saves, snapshots and preferences live in ~/.local/share/ChampionsReborn
(or under XDG_DATA_HOME). Keep the Linux and Windows build trees separate.

For Internet Game install the .NET 10 SDK and start ./Champions.sh without
--offline. The optional bridge builds locally. Running ps2run directly skips it.
If rooms.url.txt is missing, place the operator's copy next to Champions.sh.
The Linux packager includes the file when present in the project root. Match game builds and use separate test saves.
Linux gameplay and synchronization with Windows still need playtesting.

## Updates

Run ./Champions.sh --update to install a newer stable version. To enable
automatic installation on startup, run ./Champions.sh --auto-update on.
Use --auto-update off to disable it. Offline mode skips automatic checks.
Keep launching the original script and keep your ISO available. Updates
retain older builds in .updates and need space for another full build.
