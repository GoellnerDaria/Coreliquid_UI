#!/usr/bin/env bash
#
# Configure + build Coreliquid_UI.
#
#   ./build.sh                     RelWithDebInfo build into build/relwithdebinfo
#   ./build.sh --debug             debug build into build/debug
#   ./build.sh --release           optimised build into build/release
#   ./build.sh --clean             wipe the build directory first
#   ./build.sh --test              build, then run the unit tests
#   ./build.sh --run               build, then launch the app
#   ./build.sh --run --mock        build, launch against tools/mock_daemon.py
#   ./build.sh --install [PREFIX]  build, then install (default prefix /usr/local)
#   ./build.sh -j8                 limit parallelism
#
# Anything after `--` is passed straight to cmake at configure time, e.g.
#   ./build.sh -- -DCORELIQUID_WARNINGS_AS_ERRORS=ON
#
set -euo pipefail

cd "$(dirname "$(readlink -f "$0")")"

BUILD_TYPE=RelWithDebInfo
CLEAN=0
RUN_TESTS=0
RUN_APP=0
USE_MOCK=0
DO_INSTALL=0
INSTALL_PREFIX=/usr/local
JOBS=""
CMAKE_EXTRA=()

while [[ $# -gt 0 ]]; do
    case "$1" in
        --debug)    BUILD_TYPE=Debug ;;
        --release)  BUILD_TYPE=Release ;;
        --relwithdebinfo) BUILD_TYPE=RelWithDebInfo ;;
        --clean)    CLEAN=1 ;;
        --test|--tests) RUN_TESTS=1 ;;
        --run)      RUN_APP=1 ;;
        --mock)     USE_MOCK=1 ;;
        --install)  DO_INSTALL=1
                    if [[ ${2:-} == /* ]]; then INSTALL_PREFIX="$2"; shift; fi ;;
        -j*)        JOBS="${1#-j}" ;;
        --)         shift; CMAKE_EXTRA=("$@"); break ;;
        -h|--help)  sed -n '2,20p' "$0" | sed 's/^# \?//'; exit 0 ;;
        *)          echo "unknown option: $1 (try --help)" >&2; exit 2 ;;
    esac
    shift
done

info() { printf '\033[1;34m::\033[0m %s\n' "$*"; }
die()  { printf '\033[1;31mxx\033[0m %s\n' "$*" >&2; exit 1; }

# --- toolchain --------------------------------------------------------------
CMAKE="$(command -v cmake || true)"
if [[ -z $CMAKE ]]; then
    # CLion ships its own cmake; use it rather than failing outright.
    CMAKE="$(ls -d "$HOME"/.local/share/JetBrains/Toolbox/apps/clion*/bin/cmake/linux/*/bin/cmake 2>/dev/null | head -1 || true)"
fi
[[ -n $CMAKE ]] || die "cmake not found - run ./dependency.sh first"
CTEST="$(command -v ctest || true)"
[[ -n $CTEST ]] || CTEST="$(dirname "$CMAKE")/ctest"   # bundled cmake ships ctest next to it

GENERATOR=()
if command -v ninja >/dev/null; then GENERATOR=(-G Ninja); fi

BUILD_DIR="build/$(echo "$BUILD_TYPE" | tr '[:upper:]' '[:lower:]')"
if [[ $CLEAN -eq 1 && -d $BUILD_DIR ]]; then
    info "removing $BUILD_DIR"
    rm -rf "$BUILD_DIR"
fi

# --- configure --------------------------------------------------------------
info "configuring $BUILD_TYPE in $BUILD_DIR ($("$CMAKE" --version | head -1))"
"$CMAKE" -S . -B "$BUILD_DIR" "${GENERATOR[@]}" \
    -DCMAKE_BUILD_TYPE="$BUILD_TYPE" \
    -DCMAKE_INSTALL_PREFIX="$INSTALL_PREFIX" \
    -DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
    ${CMAKE_EXTRA+"${CMAKE_EXTRA[@]}"}

# compile_commands.json where clangd and the IDE look for it
ln -sfn "$BUILD_DIR/compile_commands.json" compile_commands.json 2>/dev/null || true

# --- build ------------------------------------------------------------------
BUILD_ARGS=(--build "$BUILD_DIR")
if [[ -n $JOBS ]]; then BUILD_ARGS+=(-j "$JOBS"); fi
info "building"
"$CMAKE" "${BUILD_ARGS[@]}"

BINARY="$BUILD_DIR/src/coreliquid-ui"
[[ -x $BINARY ]] || BINARY="$(find "$BUILD_DIR" -name coreliquid-ui -type f -perm -u+x | head -1)"
info "built $BINARY"

# --- test -------------------------------------------------------------------
if [[ $RUN_TESTS -eq 1 ]]; then
    info "running tests"
    "$CTEST" --test-dir "$BUILD_DIR" --output-on-failure
fi

# --- install ----------------------------------------------------------------
if [[ $DO_INSTALL -eq 1 ]]; then
    info "installing to $INSTALL_PREFIX"
    # A new prefix may be ours to create, and then needs no sudo
    if mkdir -p "$INSTALL_PREFIX" 2>/dev/null && [[ -w $INSTALL_PREFIX ]]; then
        "$CMAKE" --install "$BUILD_DIR"
    else
        sudo "$CMAKE" --install "$BUILD_DIR"
    fi
fi

# --- run --------------------------------------------------------------------
if [[ $RUN_APP -eq 1 ]]; then
    if [[ $USE_MOCK -eq 1 ]]; then
        export CORELIQUID_SOCKET="${CORELIQUID_SOCKET:-/tmp/coreliquid-mock.sock}"
        if [[ ! -S $CORELIQUID_SOCKET ]]; then
            info "starting mock daemon on $CORELIQUID_SOCKET"
            python3 tools/mock_daemon.py "$CORELIQUID_SOCKET" &
            MOCK_PID=$!
            trap 'kill $MOCK_PID 2>/dev/null || true' EXIT
            sleep 0.3
        fi
        info "CORELIQUID_SOCKET=$CORELIQUID_SOCKET"
    fi
    info "running $BINARY"
    "$BINARY"
fi
