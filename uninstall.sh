#!/bin/sh
# Uninstall Komplete Kontrol S61/S49 MK2 from a standalone Akai MPC.
#
# Usage: sh uninstall.sh [--devices-dir PATH] [--keep-options] [--restart] [--dry-run]
set -eu

FOLDER="Komplete-Kontrol-S61-MK2"
DEVICES_DIR=""
KEEP_OPTIONS=0
DO_RESTART=0
DRY_RUN=0

while [ $# -gt 0 ]; do
    case "$1" in
        --devices-dir)
            [ $# -ge 2 ] || { echo "uninstall.sh: --devices-dir requires a path" >&2; exit 2; }
            DEVICES_DIR=$2
            shift 2
            ;;
        --keep-options)
            KEEP_OPTIONS=1
            shift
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
            sed -n '2,4p' "$0"
            exit 0
            ;;
        *)
            echo "uninstall.sh: unknown option: $1" >&2
            exit 2
            ;;
    esac
done

find_target_dir() {
    if [ -n "$DEVICES_DIR" ]; then
        printf '%s/%s\n' "$DEVICES_DIR" "$FOLDER"
        return 0
    fi
    for base in \
        "/media/az01-internal/MPC Documents/Devices/$FOLDER" \
        "/media/az01-internal-sd/MPC Documents/Devices/$FOLDER" \
        "/media/MPC Documents/Devices/$FOLDER" \
        "/root/MPC Documents/Devices/$FOLDER"; do
        if [ -d "$base" ]; then
            printf '%s\n' "$base"
            return 0
        fi
    done
    echo "uninstall.sh: installation folder '$FOLDER' not found" >&2
    exit 1
}

TARGET_DIR=$(find_target_dir)
echo "uninstall.sh: target=$TARGET_DIR"

if [ "$DRY_RUN" -eq 1 ]; then
    echo "uninstall.sh: [dry-run] would stop helper and remove $TARGET_DIR"
    exit 0
fi

if command -v pkill >/dev/null 2>&1; then
    pkill -TERM -x s61helper 2>/dev/null || true
    pkill -TERM -x s61helper64 2>/dev/null || true
fi

if [ "$KEEP_OPTIONS" -eq 1 ]; then
    for existing in "$TARGET_DIR"/*; do
        [ -e "$existing" ] || continue
        base=$(basename -- "$existing")
        case "$base" in
            options.txt|samples.txt) continue ;;
            *) rm -rf -- "$existing" ;;
        esac
    done
    echo "uninstall.sh: removed scripts and binaries (kept options.txt and samples.txt)"
else
    rm -rf -- "$TARGET_DIR"
    echo "uninstall.sh: removed $TARGET_DIR"
fi

if [ "$DO_RESTART" -eq 1 ] && command -v systemctl >/dev/null 2>&1; then
    echo "uninstall.sh: restarting MPC service (acvs)..."
    systemctl restart acvs
else
    echo "uninstall.sh: switch the MPC off and on (or run 'systemctl restart acvs') to finish."
fi
