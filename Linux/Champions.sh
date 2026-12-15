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
# Keep toolchains outside update stages. Only bootstrapping needs network access.
source Linux/tools.sh
prepare_tools
chmod u+x engine/scripts/*.sh
if [[ -f Linux/Bridge && ! -x Linux/Bridge ]]; then chmod u+x Linux/Bridge; fi
if [[ ${1:-} == --check-tools ]]; then
    probe=$(mktemp -d)
    trap 'rm -f "$probe/probe"; rmdir "$probe"' EXIT
    check_tools "$probe"
    exit
fi
exec python3 Linux/launcher.py "$@"
