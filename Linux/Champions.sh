#!/usr/bin/env bash
set -eu
cd "$(dirname "$0")/.."
if [[ $(uname -s) != Linux || $(uname -m) != x86_64 ]]; then
    echo "This package targets x86-64 Linux." >&2
    exit 1
fi
if [[ -f engine/build/native-rta/ps2run.exe ]]; then
    echo "Extract the Linux package into a separate directory from Windows." >&2
    exit 1
fi
if [[ -f .updates/current ]]; then
    active=$(<.updates/current)
    if [[ $active =~ ^[a-f0-9]{32}$ && -x .updates/$active/Champions.sh ]]; then
        exec ".updates/$active/Champions.sh" "$@"
    fi
fi
for tool in python3 clang++ cmake ninja curl unzip pkg-config; do
    command -v "$tool" >/dev/null || { echo "Missing $tool. See Linux/README.md"; exit 1; }
done
pkg-config --exists sdl2 || { echo "Install SDL2 development files. See Linux/README.md"; exit 1; }
chmod u+x engine/scripts/*.sh
exec python3 Linux/launcher.py "$@"
