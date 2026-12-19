# Sourced by Champions.sh after selecting the active installation.
check_tools() {
    local tool
    for tool in ar ranlib python3 clang++ cmake ninja curl unzip pkg-config git; do
        command -v "$tool" >/dev/null || { echo "Missing $tool" >&2; return 1; }
    done
    printf '#include <stdint.h>\nint main(void){return 0;}\n' |
        "$CC" -std=c11 -x c - -o "$1/probe-c" && "$1/probe-c" || return 1
    python3 -c 'import tkinter, ssl, sys; assert sys.version_info >= (3,10)' || return 1
    pkg-config --exists sdl2 || return 1
    printf '#include <format>\nint main(){return std::format("{}",1)!="1";}\n' |
        "$CXX" -std=c++20 -x c++ - -o "$1/probe" && "$1/probe"
}

install_c_driver() (
    set -eu
    local stage
    stage=$(mktemp "$CC.XXXXXX")
    cat > "$stage" <<'EOF'
#!/usr/bin/env bash
exec "$(dirname "$0")/champions-cxx" --driver-mode=gcc "$@"
EOF
    chmod 700 "$stage"
    mv -f "$stage" "$CC"
)

prepare_tools() {
    local base="${XDG_DATA_HOME:-$HOME/.local/share}/ChampionsReborn/Tools"
    local hash=9496f94a8b78c536573c93d946ec9bba74bd9ff79ee55aaa4b546e30db8f511b
    local manager="$base/micromamba-2.3.3" key prefix
    if [[ ${RTA_SYSTEM_TOOLS:-0} == 1 ]]; then
        export CC="${CC:-clang}"
        export CXX="${CXX:-clang++}"
        return
    fi
    key=$(sha256sum Linux/tools.lock)
    prefix="$base/${key:0:16}"
    export MAMBA_ROOT_PREFIX="$base/cache"
    mkdir -p "$base"
    export PATH="$prefix/bin:$PATH" CMAKE_PREFIX_PATH="$prefix" PKG_CONFIG_PATH="$prefix/lib/pkgconfig"
    # Use the same pinned compiler, linker and sysroot for the movie decoder.
    # Older ready caches have only the C++ wrapper.
    export CC="$prefix/bin/champions-cc"
    export CXX="$prefix/bin/champions-cxx"
    if [[ -f "$prefix/.ready" && -x "$CXX" && ! -x "$CC" ]]; then
        install_c_driver
    fi
    if [[ -f "$prefix/.ready" && -x "$CXX" && -x "$prefix/bin/python3" ]]; then return; fi
    (
        set -eu
        umask 077
        flock 9
        if [[ -f "$prefix/.ready" && -x "$CXX" && -x "$prefix/bin/python3" ]]; then exit 0; fi
        echo "Preparing local Linux tools (about 420 MB on first run)..."
        if ! echo "$hash  $manager" | sha256sum -c --status 2>/dev/null; then
            curl -fL --retry 3 --proto '=https' --proto-redir '=https' \
                https://github.com/mamba-org/micromamba-releases/releases/download/2.3.3-0/micromamba-linux-64 \
                -o "$manager.part"
            echo "$hash  $manager.part" | sha256sum -c -
            chmod 700 "$manager.part"
            mv -f "$manager.part" "$manager"
        fi
        "$manager" create --no-rc -y -p "$prefix" -f "$PWD/Linux/tools.lock"
        # Conda ships target-prefixed binutils. CMake also looks up the short names.
        for tool in ar ranlib nm strip objcopy objdump; do
            if [[ ! -e "$prefix/bin/$tool" && -x "$prefix/bin/x86_64-conda-linux-gnu-$tool" ]]; then
                ln -s "x86_64-conda-linux-gnu-$tool" "$prefix/bin/$tool"
            fi
        done
        # Use the packaged sysroot even on hosts without C++ headers or a linker.
        cat > "$prefix/bin/champions-cxx" <<'EOF'
#!/usr/bin/env bash
root=$(cd "$(dirname "$0")/.." && pwd)
exec "$root/bin/clang++" --gcc-toolchain="$root" --sysroot="$root/x86_64-conda-linux-gnu/sysroot" \
    -B"$root/bin" -L"$root/lib" -Wl,-rpath,"$root/lib" -Qunused-arguments "$@"
EOF
        chmod 700 "$prefix/bin/champions-cxx"
        export CXX="$prefix/bin/champions-cxx"
        install_c_driver
        check_tools "$prefix"
        touch "$prefix/.ready"
    ) 9>"$base/install.lock"
    export CXX="$prefix/bin/champions-cxx"
}
