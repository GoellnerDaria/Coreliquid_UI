#!/usr/bin/env bash
#
# Installs everything needed to build and run Coreliquid_UI.
# Arch / CachyOS (pacman) is the primary target; apt, dnf and zypper are
# handled on a best-effort basis.
#
#   ./dependency.sh                 install build + runtime dependencies
#   ./dependency.sh --with-tools    also install the optional dev tools
#   ./dependency.sh --setup-group   also create the 'coreliquid' group and add you to it
#   ./dependency.sh --check         only report what is missing, install nothing
#
set -euo pipefail

WITH_TOOLS=0
SETUP_GROUP=0
CHECK_ONLY=0

for arg in "$@"; do
    case "$arg" in
        --with-tools)  WITH_TOOLS=1 ;;
        --setup-group) SETUP_GROUP=1 ;;
        --check)       CHECK_ONLY=1 ;;
        -h|--help)     sed -n '2,12p' "$0" | sed 's/^# \?//'; exit 0 ;;
        *)             echo "unknown option: $arg (try --help)" >&2; exit 2 ;;
    esac
done

info() { printf '\033[1;34m::\033[0m %s\n' "$*"; }
warn() { printf '\033[1;33m!!\033[0m %s\n' "$*" >&2; }
die()  { printf '\033[1;31mxx\033[0m %s\n' "$*" >&2; exit 1; }

SUDO=()
if [[ $EUID -ne 0 ]]; then
    command -v sudo >/dev/null || die "need root or sudo"
    SUDO=(sudo)
fi

# --- package sets -----------------------------------------------------------
# build   : compiler, cmake, ninja, git
# qt      : Qt 6 modules the CMake build asks for (Widgets, Network, Test, Svg)
#           plus linguist for translations
# tools   : optional - mock daemon (python), socket pokes (socat), debugging
declare -a PKGS

case "$(. /etc/os-release 2>/dev/null && echo "${ID_LIKE:-$ID}")" in
    *arch*)
        PM_INSTALL=("${SUDO[@]}" pacman -S --needed --noconfirm)
        PM_HAVE()  { pacman -Qq "$1" >/dev/null 2>&1; }
        PKGS=(base-devel cmake ninja git qt6-base qt6-svg qt6-tools)
        if [[ $WITH_TOOLS -eq 1 ]]; then PKGS+=(python socat gdb); fi
        ;;
    *debian*|*ubuntu*)
        PM_INSTALL=("${SUDO[@]}" apt-get install -y)
        PM_HAVE()  { dpkg -s "$1" >/dev/null 2>&1; }
        PKGS=(build-essential cmake ninja-build git
              qt6-base-dev qt6-svg-dev qt6-tools-dev qt6-tools-dev-tools libgl1-mesa-dev)
        if [[ $WITH_TOOLS -eq 1 ]]; then PKGS+=(python3 socat gdb); fi
        if [[ $CHECK_ONLY -eq 0 ]]; then "${SUDO[@]}" apt-get update; fi
        ;;
    *fedora*|*rhel*)
        PM_INSTALL=("${SUDO[@]}" dnf install -y)
        PM_HAVE()  { rpm -q "$1" >/dev/null 2>&1; }
        PKGS=(gcc-c++ cmake ninja-build git qt6-qtbase-devel qt6-qtsvg-devel qt6-qttools-devel)
        if [[ $WITH_TOOLS -eq 1 ]]; then PKGS+=(python3 socat gdb); fi
        ;;
    *suse*)
        PM_INSTALL=("${SUDO[@]}" zypper install -y)
        PM_HAVE()  { rpm -q "$1" >/dev/null 2>&1; }
        PKGS=(gcc-c++ cmake ninja git qt6-base-devel qt6-svg-devel qt6-tools-devel)
        if [[ $WITH_TOOLS -eq 1 ]]; then PKGS+=(python3 socat gdb); fi
        ;;
    *)
        die "unsupported distribution - install by hand: a C++20 compiler, cmake >= 3.21, ninja, and the Qt 6 base/svg/tools development packages"
        ;;
esac

# --- packages ---------------------------------------------------------------
MISSING=()
for pkg in "${PKGS[@]}"; do
    PM_HAVE "$pkg" || MISSING+=("$pkg")
done

if [[ ${#MISSING[@]} -eq 0 ]]; then
    info "all packages already installed"
elif [[ $CHECK_ONLY -eq 1 ]]; then
    warn "missing packages: ${MISSING[*]}"
else
    info "installing: ${MISSING[*]}"
    "${PM_INSTALL[@]}" "${MISSING[@]}"
fi

# --- the coreliquid group ---------------------------------------------------
# The control socket is root:coreliquid 0660 - without membership the UI cannot
# even stat() it (interface.md, section 2.1).
GROUP=coreliquid
if getent group "$GROUP" >/dev/null; then
    if id -nG "$USER" | tr ' ' '\n' | grep -qx "$GROUP"; then
        info "you are in the '$GROUP' group"
    else
        warn "the '$GROUP' group exists but your session is not in it"
        if [[ $SETUP_GROUP -eq 1 && $CHECK_ONLY -eq 0 ]]; then
            "${SUDO[@]}" usermod -aG "$GROUP" "$USER"
            warn "added - log out and back in for it to take effect"
        else
            echo "    sudo usermod -aG $GROUP $USER   # then log out and back in"
        fi
    fi
else
    warn "the '$GROUP' group does not exist - the daemon will keep the socket root-only"
    if [[ $SETUP_GROUP -eq 1 && $CHECK_ONLY -eq 0 ]]; then
        "${SUDO[@]}" groupadd -f "$GROUP"
        "${SUDO[@]}" usermod -aG "$GROUP" "$USER"
        warn "created and added - restart the driver service, then log out and back in"
    else
        echo "    sudo groupadd -f $GROUP && sudo usermod -aG $GROUP $USER"
        echo "    sudo systemctl restart my_msi_driver.service   # group is read at daemon start"
    fi
fi

# --- driver daemon ----------------------------------------------------------
if command -v systemctl >/dev/null; then
    state="$(systemctl is-active my_msi_driver.service 2>/dev/null || true)"
    case "$state" in
        active) info "my_msi_driver.service is running" ;;
        "")     warn "my_msi_driver.service is not installed - develop against tools/mock_daemon.py" ;;
        *)      warn "my_msi_driver.service is '$state' - develop against tools/mock_daemon.py" ;;
    esac
fi

info "done. Next: ./build.sh"
