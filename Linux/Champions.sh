#!/usr/bin/env bash
set -eu
script=$(realpath "$0")
cd "$(dirname "$0")/.."
if [[ $(uname -s) != Linux || $(uname -m) != x86_64 ]]; then
    echo "This package targets x86-64 Linux." >&2
    exit 1
fi
if [[ -f engine/build/native-rta/ps2run.exe ]]; then
    echo "Extract the Linux package into a separate directory from Windows." >&2
    exit 1
fi
if [[ -f .updates/current && -f project.json && ! -e .git ]]; then
    active=$(<.updates/current)
    if [[ $active =~ ^[a-f0-9]{32}$ && -x .updates/$active/Champions.sh ]] && cmp -s project.json ".updates/$active/project.json"; then
        exec ".updates/$active/Champions.sh" "$@"
    fi
fi
# Keep toolchains outside update stages. Only bootstrapping needs network access.
source Linux/tools.sh
# Before our private Python and Tk exist, use a desktop progress dialog or
# terminal. Keep explicit command-line tasks noninteractive.
if [[ $# == 0 && -n ${DISPLAY:-}${WAYLAND_DISPLAY:-} && ${RTA_SYSTEM_TOOLS:-0} != 1 ]]; then
    data="${XDG_DATA_HOME:-$HOME/.local/share}/ChampionsReborn"
    key=$(sha256sum Linux/tools.lock)
    prefix="$data/Tools/${key:0:16}"
    if [[ ! -f "$prefix/.ready" || ! -x "$prefix/bin/champions-cxx" || ! -x "$prefix/bin/python3" ]]; then
        umask 077
        mkdir -p "$data"
        log="$data/setup.log"
        if command -v zenity >/dev/null; then
            # Wait for setup even if the user dismisses the progress window.
            set +e
            { bash "$script" --check-tools >"$log" 2>&1 && echo 100; } |
                zenity --progress --pulsate --no-cancel --auto-close --width=430 \
                    --title="Champions Reborn" --text="Preparing Linux tools (about 420 MB). The launcher will open when ready."
            result=${PIPESTATUS[0]}
            set -e
            if (( result != 0 )) && [[ ! -f "$prefix/.ready" ]]; then
                zenity --error --title="Champions Reborn" --text="Setup failed. See $log" --no-markup
                exit 1
            fi
        elif command -v konsole >/dev/null; then
            exec konsole --nofork -e bash "$script" --desktop-setup
        elif command -v x-terminal-emulator >/dev/null; then
            exec x-terminal-emulator -e bash "$script" --desktop-setup
        elif command -v xterm >/dev/null; then
            exec xterm -e bash "$script" --desktop-setup
        fi
    fi
fi
if [[ ${1:-} == --desktop-setup ]]; then
    shift
    echo "Champions Reborn | First-time setup"
    trap 'echo "Setup failed. Press Enter to close."; read -r || true' ERR
fi
prepare_tools
chmod u+x engine/scripts/*.sh
if [[ -f Linux/Bridge && ! -x Linux/Bridge ]]; then chmod u+x Linux/Bridge; fi
if [[ ${1:-} == --check-tools ]]; then
    probe=$(mktemp -d)
    trap 'rm -f "$probe/probe" "$probe/probe-c"; rmdir "$probe"' EXIT
    check_tools "$probe"
    exit
fi
exec python3 Linux/launcher.py "$@"
