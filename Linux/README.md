# Champions Reborn for Linux and Steam Deck (experimental)

You need your own unmodified **Champions: Return to Arms** ISO (USA v2.00 or Europe v1.01), several GB of free space and internet access for the first build.

The target system is Ubuntu 24.04 x86-64 with Vulkan graphics drivers. Setup needs Bash, curl, sha256sum, flock and glibc 2.35 or newer. It downloads about 420 MB of tools automatically. Run it as your normal user.

## Install and play

1. Extract `Champions-Setup-Linux.tar.gz` into a writable folder on a Linux filesystem. Keep it separate from any Windows installation.
2. Open a terminal in the extracted `Champions-Reborn` folder and run `./Champions.sh`. On Steam Deck, use Desktop Mode for setup.
3. On **Discs**, select **Choose ISO** under **Return to Arms**, select your ISO and click **Build**. The first build can take several minutes. Keep the ISO and installation folder in place.
4. Go to **Home** and select **Play**. If **Update** appears, install it first. Use the same `./Champions.sh` each time you play.

To add **Champions of Norrath** (experimental), first build Return to Arms. On **Discs**, select your Norrath ISO and language, then click **Build** in that section. Keep both ISOs available. Choose **Champions of Norrath** under **Campaign** in game.

## Controls and Steam Deck

- Connect gamepads before selecting **Play**. Change bindings in **Options → Controls** and select **Apply controls**. F11 toggles fullscreen.
- In Steam Deck Desktop Mode, hold the **Menu** button (☰) until Steam shows **Gamepad** mode. Hold it again to switch back.
- To use Steam Input, add `Champions.sh` as a non-Steam game and choose a **Gamepad** layout. If the sticks only move the mouse, check that layout first.
- To share player one with a gamepad, enable **Mix keyboard and mouse with gamepad** in **Controls** and apply the change.

## Multiplayer

For local co-op, choose **Modes** and select the player count. To change who controls each hero, pause and open **Options → Controls → Assign controllers**.

For online play (experimental), use the same game version on every device. Choose **New Game → Online Multiplayer**. One player creates a room and shares the four-digit code privately with the others.

### Online CON (experimental)

For Champions of Norrath, everyone needs both campaigns built. The host chooses **Select Mode → New Campaign → Champions of Norrath** or **Load Campaign** to resume. Everyone creates or imports a character before the host selects **Start Game**.

## Saves and troubleshooting

Activate a savepoint and wait for **Game saved**. Online, the host activates the savepoint. Only the first game window on each device saves permanently. Choose **Continue** for the latest save or **Load Saved Game** to pick another.

The data folder is `~/.local/share/ChampionsReborn` or `$XDG_DATA_HOME/ChampionsReborn` if you set that variable.

- **Back up saves** — Close the game and copy the entire `Saves/Reborn/Universal` folder from the data folder.
- **Permission denied** — In the extracted folder, run `chmod +x Champions.sh` and try `./Champions.sh` again.
- **Setup or build failed** — Check `setup.log` or `launcher.log` in the data folder. Select **Discord** on Home or [ask the community](https://discord.gg/bpEzrgAEjr).
