# Champions Reborn for Linux (experimental)

Target system: Ubuntu 24.04 on x86-64 with a Vulkan-capable driver. Use a
fresh writable folder on a Linux filesystem. The build downloads pinned
graphics libraries and recompiles from your own USA v2.00 or Europe v1.01 disc locally.
Use ./Champions.sh --choose to switch discs. USA keeps its existing saves.
Europe uses Saves/Profiles/eu-1.01 for separate progress and snapshots.
Both editions include the enhanced menus, camera patches and Internet Game
rooms. Run ./Champions.sh --rebuild after replacing an older setup. European
support is experimental. Use matching disc editions for multiplayer tests.
Keep the ISO in place after building. No Wine or Windows installation is needed.

The release sets up a private Linux compiler, Python, Tk, SDL and build tools
on first launch. Allow about 420 MB of tool downloads and several GB of free
space for the tools and game build. Use a normal user account. Bash, curl,
sha256sum, flock, standard Linux utilities, glibc 2.35 or newer and working
graphics drivers must be available. No sudo or changes to system packages
are required on a desktop with these prerequisites.

Tools live under `$XDG_DATA_HOME/ChampionsReborn/Tools` (default
`~/.local/share/ChampionsReborn/Tools`). The launcher verifies micromamba
and uses the conda-forge URLs and SHA-256 hashes in Linux/tools.lock.
Updates reuse the same tools while that list stays unchanged. Run
`./Champions.sh --check-tools` to install and test them without an ISO.
For an existing complete development environment use
`RTA_SYSTEM_TOOLS=1 ./Champions.sh` to skip the download.

From the extracted Champions-Reborn folder:

    ./Champions.sh

For multiplayer tests, build once and run ./Champions.sh in up to four
terminals. Host an Internet Game in one window and join its room code in
the others before starting. Focus a window to control it. Additional
instances use Instances/2 through Instances/4 inside the data directory
for their own settings, logs and snapshots. Each window reads the same
edition's progress on startup. Only the first window saves permanently.
Use the first window as host. USA v2.00 uses the same relay flow for
local and remote Internet Game sessions.
Close games before rebuilding.

Choose the ISO on first launch. You can also supply it explicitly:

    ./Champions.sh "/path/to/your disc.iso"

Run the same launcher for future sessions. Options include --choose,
--build-only, --rebuild, --resume and --offline. Use --rebuild after an
update. F1 opens the runtime menu. Use Options > Display in game.
Opening Champions.sh without arguments shows Play, Display, Controls and
Saves. The first setup uses Zenity or a terminal such as Konsole while the
private Python and Tk download. Choose an ISO and press Play to build it.
The launcher shows build progress and returns when you quit the game.
Use --play to launch directly. Existing command-line options still run directly.
If setup fails, check setup.log or launcher.log in the data folder.

Saves, snapshots and preferences live in ~/.local/share/ChampionsReborn
(or under XDG_DATA_HOME). Keep the Linux and Windows build trees separate.

For Internet Game start ./Champions.sh without --offline. The release includes
a self-contained .NET bridge. Source checkouts can build it with the .NET 10 SDK. Running ps2run directly skips it.
If rooms.url.txt is missing, place the operator's copy next to Champions.sh.
The Linux packager includes the file when present in the project root. Match game builds and use separate test saves.
Use the same ./Champions.sh launcher for setup and every play mode.
In New Game > Internet Game, create a room or join using the host's code.
USA v2.00 uses the original online gameplay loop over the relay by default.
Start a fresh session with matching builds and disc editions. At character
selection, create a character or import a saved one. Import shares that
character with the room. Each player saves separately at a checkpoint.

## Updates

Run ./Champions.sh --update to install a newer stable version. To enable
automatic installation on startup, run ./Champions.sh --auto-update on.
Use --auto-update off to disable it. Offline mode skips automatic checks.
Keep launching the original script and keep your ISO available. Updates
retain older builds in .updates. The first build with 0.1.6 creates a local
cache per ISO edition in .rta-build. Updates and --rebuild reuse unchanged
files. A new compiler or missing cache can require a full build.
Use ./Champions.sh --clean-rebuild to start fresh. To reclaim cache space,
close games and launchers and remove .rta-build. Installed games and saves
stay in place. The next build takes longer.
