#!/bin/sh
# Install or update Komplete Kontrol S61/S49 MK2 for standalone Akai MPC.
# Works both from a repo checkout and from an unpacked release zip.
# Strictly preserves existing options.txt and samples.txt.
#
# Usage: sh install.sh [--devices-dir PATH] [--arch arm32|arm64] [--restart] [--dry-run]
set -eu

FOLDER="Komplete-Kontrol-S61-MK2"
# shellcheck disable=SC1007 # CDPATH=<empty> scoped to this one `cd`, not an assignment.
SCRIPT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
DEVICES_DIR=""
ARCH_OVERRIDE=""
DO_RESTART=0
DRY_RUN=0

while [ $# -gt 0 ]; do
    case "$1" in
        --devices-dir)
            [ $# -ge 2 ] || { echo "install.sh: --devices-dir requires a path" >&2; exit 2; }
            DEVICES_DIR=$2
            shift 2
            ;;
        --arch)
            [ $# -ge 2 ] || { echo "install.sh: --arch requires arm32 or arm64" >&2; exit 2; }
            ARCH_OVERRIDE=$2
            shift 2
            ;;
        --restart)
            DO_RESTART=1
            shift
            ;;
        --dry-run)
            DRY_RUN=1
            shift
            ;;
        -h|--help)
            sed -n '2,6p' "$0"
            exit 0
            ;;
        *)
            echo "install.sh: unknown option: $1" >&2
            exit 2
            ;;
    esac
done

detect_arch() {
    if [ -n "$ARCH_OVERRIDE" ]; then
        case "$ARCH_OVERRIDE" in
            arm32|arm64) printf '%s\n' "$ARCH_OVERRIDE"; return 0 ;;
            *)
                echo "install.sh: unsupported --arch '$ARCH_OVERRIDE' (use arm32 or arm64)" >&2
                exit 2
                ;;
        esac
    fi
    raw_arch=$(uname -m)
    case "$raw_arch" in
        armv7*|armhf|arm) printf 'arm32\n' ;;
        aarch64|arm64)    printf 'arm64\n' ;;
        *) echo "install.sh: unsupported machine architecture '$raw_arch'" >&2; exit 1 ;;
    esac
}

find_devices_dir() {
    if [ -n "$DEVICES_DIR" ]; then
        printf '%s\n' "$DEVICES_DIR"
        return 0
    fi
    for base in \
        "/media/az01-internal/MPC Documents" \
        "/media/az01-internal-sd/MPC Documents" \
        "/media/MPC Documents" \
        "/root/MPC Documents"; do
        if [ -d "$base" ]; then
            printf '%s/Devices\n' "$base"
            return 0
        fi
    done
    echo "install.sh: could not locate 'MPC Documents' (pass --devices-dir PATH)" >&2
    exit 1
}

resolve_file() {
    for cand in "$@"; do
        if [ -f "$cand" ]; then
            printf '%s\n' "$cand"
            return 0
        fi
    done
    echo "install.sh: missing required file (tried: $*)" >&2
    exit 1
}

ARCH=$(detect_arch)
TARGET_DEVICES=$(find_devices_dir)
TARGET_DIR="$TARGET_DEVICES/$FOLDER"

if [ "$ARCH" = "arm32" ]; then
    LAUNCHER_NAME="libs61launch.so"
    HELPER_NAME="s61helper"
else
    LAUNCHER_NAME="libs61launch64.so"
    HELPER_NAME="s61helper64"
fi

SRC_INI1=$(resolve_file \
    "$SCRIPT_DIR/kompleteKontrolS61.ini" \
    "$SCRIPT_DIR/$FOLDER/kompleteKontrolS61.ini")
SRC_LUA1=$(resolve_file \
    "$SCRIPT_DIR/kompleteKontrolS61.lua" \
    "$SCRIPT_DIR/$FOLDER/kompleteKontrolS61.lua")
SRC_INI2=$(resolve_file \
    "$SCRIPT_DIR/kompleteKontrolS61Controls.ini" \
    "$SCRIPT_DIR/$FOLDER/kompleteKontrolS61Controls.ini")
SRC_LUA2=$(resolve_file \
    "$SCRIPT_DIR/kompleteKontrolS61Controls.lua" \
    "$SCRIPT_DIR/$FOLDER/kompleteKontrolS61Controls.lua")
SRC_LIC=$(resolve_file \
    "$SCRIPT_DIR/LICENSE" \
    "$SCRIPT_DIR/$FOLDER/LICENSE")
SRC_FONT=$(resolve_file \
    "$SCRIPT_DIR/helper/fonts/OFL-TitilliumWeb.txt" \
    "$SCRIPT_DIR/OFL-TitilliumWeb.txt" \
    "$SCRIPT_DIR/$FOLDER/OFL-TitilliumWeb.txt")
SRC_LAUNCH=$(resolve_file \
    "$SCRIPT_DIR/helper/out/$LAUNCHER_NAME" \
    "$SCRIPT_DIR/$LAUNCHER_NAME" \
    "$SCRIPT_DIR/$FOLDER/$LAUNCHER_NAME")
SRC_HELPER=$(resolve_file \
    "$SCRIPT_DIR/helper/out/$HELPER_NAME" \
    "$SCRIPT_DIR/$HELPER_NAME" \
    "$SCRIPT_DIR/$FOLDER/$HELPER_NAME")

echo "install.sh: target=$TARGET_DIR arch=$ARCH"
if [ "$DRY_RUN" -eq 1 ]; then
    echo "install.sh: [dry-run] would install 8 files and preserve options.txt and samples.txt"
    exit 0
fi

mkdir -p "$TARGET_DIR"

# Remove stale files except preserved user state (options.txt, samples.txt).
for existing in "$TARGET_DIR"/*; do
    [ -e "$existing" ] || continue
    base=$(basename -- "$existing")
    case "$base" in
        options.txt|samples.txt) continue ;;
        *) rm -rf -- "$existing" ;;
    esac
done

cp "$SRC_INI1" "$TARGET_DIR/kompleteKontrolS61.ini"
cp "$SRC_LUA1" "$TARGET_DIR/kompleteKontrolS61.lua"
cp "$SRC_INI2" "$TARGET_DIR/kompleteKontrolS61Controls.ini"
cp "$SRC_LUA2" "$TARGET_DIR/kompleteKontrolS61Controls.lua"
cp "$SRC_LIC" "$TARGET_DIR/LICENSE"
cp "$SRC_FONT" "$TARGET_DIR/OFL-TitilliumWeb.txt"
cp "$SRC_LAUNCH" "$TARGET_DIR/$LAUNCHER_NAME"
cp "$SRC_HELPER" "$TARGET_DIR/$HELPER_NAME"
chmod 0755 "$TARGET_DIR/$LAUNCHER_NAME" "$TARGET_DIR/$HELPER_NAME"

if [ -f "$SCRIPT_DIR/uninstall.sh" ]; then
    cp "$SCRIPT_DIR/uninstall.sh" "$TARGET_DIR/uninstall.sh"
    chmod 0755 "$TARGET_DIR/uninstall.sh"
fi

echo "install.sh: installed successfully (preserved options.txt and samples.txt)"
if [ "$DO_RESTART" -eq 1 ] && command -v systemctl >/dev/null 2>&1; then
    echo "install.sh: restarting MPC service (acvs)..."
    systemctl restart acvs
else
    echo "install.sh: restart the MPC or run 'systemctl restart acvs' to load the scripts."
fi
