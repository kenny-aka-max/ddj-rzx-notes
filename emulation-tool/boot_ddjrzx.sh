#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
#
# One-command DDJ-RZX QEMU boot: given your own firmware update file and its
# decryption key, clones the cdj-nxs2-qemu emulation framework (if not
# already present), drops in the DDJ-RZX-specific model profile and the two
# custom device stand-ins this project wrote, builds everything, and boots
# the real player binary with all three screens visible.
#
# This script takes NO firmware, key, or binary from this repository - you
# supply your own, from your own, lawfully-owned unit's update.
#
#   usage: ./boot_ddjrzx.sh --firmware <DDJRZX.UPD path> --key <key file> \
#                           [--cdj-dir <path>] [--rebuild] [--skip-build] \
#                           [--no-net] [--no-usb] [--win-scale <factor>]
#
#   --firmware <file>   your own DDJRZX.UPD (or DDJ-RZX_UP.upd), unmodified
#   --key <file>        the AES key file from your own unit's own extracted
#                        firmware (see docs/firmware-decryption.md for where
#                        that key legitimately comes from) - never typed in,
#                        never logged, never stored by this script
#   --cdj-dir <path>    where to clone/use cdj-nxs2-qemu (default:
#                        ~/cdj-nxs2-qemu)
#   --rebuild           force a rebuild of the QEMU/kernel/stand-in trees
#                        even if they already look built
#   --skip-build        skip the build step entirely (you built it already)
#   --no-net            boot with no virtual network plane (no VirtualDJ /
#                        rekordbox screen content, idle boot screen only)
#   --no-usb            do not start/attach the USB-IP virtual device (no
#                        DJ software will recognize a controller at all)
#   --usbip-exe <path>  path to usbip.exe from usbip-win2 (default: looks
#                        in PATH, then "C:\Program Files\USBip\usbip.exe")
#   --win-scale <n>     QEMU window size as a fraction of the real 2400x480
#                        three-screen framebuffer (default 0.5); 0 disables
#                        the resize entirely
#   --music <folder>    a rekordbox USB export folder, imaged onto the
#                        player's virtual USB stick (passed straight through
#                        to setup.sh; omit for an empty stick)
#   --tracks <folder>   a plain folder of your own music to image instead
#   -h, --help          this text
#
# Requires an MSYS2 MINGW64 shell on Windows (plain Git Bash cannot build
# QEMU - see https://www.msys2.org). On first run, missing build
# prerequisites are reported with the exact `pacman` command to install
# them; run this script again after that.
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

# A double-clicked .bat runs C:\msys64\usr\bin\bash.exe directly, which
# inherits whatever MSYSTEM this user's shell profile sets (UCRT64, say) -
# never MINGW64, which only the MSYS2 MINGW64 shortcut's own wrapper sets.
# cdj-nxs2-qemu's own setup.py checks MSYSTEM itself and refuses to run
# under anything else, even though the actual build (build_windows.sh)
# only ever needed /mingw64/bin on PATH, which it adds itself. Set both
# here so every step - build and setup alike - sees the environment this
# project expects, regardless of how this script was launched.
case "$(uname -s 2>/dev/null)" in
    MINGW*|MSYS*)
        export MSYSTEM=MINGW64
        export PATH="/mingw64/bin:$PATH"
        ;;
esac

# The plain MSYS2 bash a double-clicked .bat launches (as opposed to an
# MSYS2 MINGW64/UCRT64 shell) has no python3/python on PATH at all, which
# makes cdj-nxs2-qemu's own launcher (setup.sh, and the zig fetch below)
# fail with "no Python 3.8 or newer found". If nothing is already on PATH,
# fall back to the newest native Windows Python install under this user's
# AppData, the common place one ends up after installing python.org's
# installer (not through MSYS2's pacman).
if [ -z "${CDJ_PYTHON:-}" ] && ! command -v python3 >/dev/null 2>&1 && ! command -v python >/dev/null 2>&1; then
    for _py in $(ls -1 "$HOME/../"*/AppData/Local/Programs/Python/Python3*/python.exe \
                       "/c/Users/$(whoami)/AppData/Local/Programs/Python/Python3"*/python.exe \
                       2>/dev/null | sort -rV); do
        if "$_py" -c 'import sys; sys.exit(sys.version_info < (3, 8))' >/dev/null 2>&1; then
            export CDJ_PYTHON="$_py"
            break
        fi
    done
    unset _py
fi

CDJ_DIR="${HOME}/cdj-nxs2-qemu"
FIRMWARE=""
KEY=""
REBUILD=0
SKIP_BUILD=0
NET=1
USB=1
NET_PORT=45240
WIN_SCALE=0.5
USBIP_EXE=""
MUSIC=""
TRACKS=""

while [ $# -gt 0 ]; do
    case "$1" in
        --firmware) FIRMWARE="$2"; shift 2 ;;
        --key) KEY="$2"; shift 2 ;;
        --cdj-dir) CDJ_DIR="$2"; shift 2 ;;
        --rebuild) REBUILD=1; shift ;;
        --skip-build) SKIP_BUILD=1; shift ;;
        --no-net) NET=0; shift ;;
        --no-usb) USB=0; shift ;;
        --usbip-exe) USBIP_EXE="$2"; shift 2 ;;
        --win-scale) WIN_SCALE="$2"; shift 2 ;;
        --music) MUSIC="$2"; shift 2 ;;
        --tracks) TRACKS="$2"; shift 2 ;;
        -h|--help) sed -n '2,45p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'; exit 0 ;;
        *) echo "Unknown argument: $1" >&2; exit 2 ;;
    esac
done

if [ -z "$FIRMWARE" ] || [ -z "$KEY" ]; then
    echo "Usage: $0 --firmware <DDJRZX.UPD> --key <key file> [--cdj-dir <path>]" >&2
    exit 2
fi
if [ ! -f "$FIRMWARE" ]; then
    echo "Firmware file not found: $FIRMWARE" >&2
    exit 1
fi
if [ ! -f "$KEY" ]; then
    echo "Key file not found: $KEY" >&2
    exit 1
fi

echo "== Step 1: framework =="
if [ ! -d "$CDJ_DIR/.git" ]; then
    echo "Cloning cdj-nxs2-qemu into $CDJ_DIR ..."
    git clone https://github.com/Stijn-Jacobs/cdj-nxs2-qemu.git "$CDJ_DIR"
else
    echo "Using existing clone at $CDJ_DIR"
fi

echo "== Step 2: DDJ-RZX-specific files =="
mkdir -p "$CDJ_DIR/models" "$CDJ_DIR/linux/standin/kinds" \
         "$CDJ_DIR/linux/families/imx6-pdj/overlay"

cp "$HERE/ddjrzx.conf" "$CDJ_DIR/models/ddjrzx.conf"
cp "$HERE/standin-kinds/spidev.c" "$CDJ_DIR/linux/standin/kinds/spidev.c"
cp "$HERE/standin-kinds/ipu.c" "$CDJ_DIR/linux/standin/kinds/ipu.c"
cp "$HERE/ddjrzx-version.info" \
   "$CDJ_DIR/linux/families/imx6-pdj/overlay/ddjrzx-version.info"

# The model profile ships with a placeholder MODEL_UPD_SHA256 (this
# repository never contains your firmware's real checksum). A Linux-player
# profile like this one accepts any firmware version it can unpack anyway
# (a mismatch is only ever a warning here, never a hard failure) - but the
# setup tooling still requires MODEL_UPD_SHA256 to parse as exactly one
# whitespace-free token, matching MODEL_UPD's one filename. Fill it in with
# your firmware's real SHA-256 so that parsing succeeds and the one warning
# you do get, if any, is meaningful rather than a parse error.
# Read via stdin, not by filename: GNU coreutils' sha256sum prefixes its
# output with a literal backslash (and escapes backslashes in the shown
# filename) whenever the filename contains one - as a Windows-style path
# passed in from a .bat launcher always does. That stray leading backslash
# would otherwise land in the sed replacement below as a bogus backreference
# (sed: invalid reference \N) because it's followed by a digit.
if command -v sha256sum >/dev/null 2>&1; then
    FW_SHA256="$(sha256sum < "$FIRMWARE" | cut -d' ' -f1)"
else
    FW_SHA256="$(openssl dgst -sha256 < "$FIRMWARE" | awk '{print $NF}')"
fi
sed -i "s/^MODEL_UPD_SHA256=.*/MODEL_UPD_SHA256=\"$FW_SHA256\"/" \
    "$CDJ_DIR/models/ddjrzx.conf"

# The framework patch (core.c/standin.h registration for the two new device
# kinds, fbdev.c multi-tile support for the three screens, tsc.c debug
# logging, the ddjrzx standins.tbl rows) applies cleanly on top of the
# upstream commit this project was developed against. Detected by content,
# not by `git apply`'s own idempotency check, since line-ending
# normalization between a plain shell and an MSYS2 shell can make the
# latter report a false "doesn't apply" on an already-patched tree.
if grep -q "standin_spidev" "$CDJ_DIR/linux/standin/core.c" 2>/dev/null; then
    echo "Framework patch already applied."
else
    pushd "$CDJ_DIR" >/dev/null
    if git apply --check "$HERE/ddjrzx-framework.patch" 2>/dev/null; then
        git apply "$HERE/ddjrzx-framework.patch"
        echo "Framework patch applied."
    else
        echo "WARNING: ddjrzx-framework.patch did not apply cleanly (the"
        echo "upstream cdj-nxs2-qemu tree has likely moved on since this"
        echo "patch was made). Apply it by hand, or resolve conflicts with:"
        echo "  git apply --reject $HERE/ddjrzx-framework.patch"
        echo "and fix up any .rej files."
    fi
    popd >/dev/null
fi

echo "== Step 3: build =="
if [ "$SKIP_BUILD" = 1 ]; then
    echo "Skipping build (--skip-build)."
else
    pushd "$CDJ_DIR" >/dev/null
    # The "linux" build target compiles linux/standin/ with zig cc, but only
    # ./setup.sh's own run fetches zig - which otherwise doesn't happen until
    # Step 4, after this build already needed it. Fetch it first on a fresh
    # clone so the build doesn't stall on "no zig".
    if ! command -v zig >/dev/null 2>&1 && [ ! -x "tools/zig/zig" ]; then
        echo "Fetching zig (one-time, for the Linux players' stand-in)..."
        # setup.sh hardcodes "setup" as the launcher command, so it can't be
        # told "zig" - call the launcher's own "zig" command directly instead.
        # cdj_launcher execs its Python, so it runs in a subshell here rather
        # than replacing this script.
        ( . ./scripts/cdj_python.sh; cdj_launcher zig )
    fi
    BUILD_ARGS="source patches vm linux"
    if [ "$REBUILD" = 1 ]; then
        ./build.sh --help >/dev/null 2>&1 || true
        echo "Rebuilding (this can take 10-30 minutes the first time)..."
    fi
    bash ./build.sh $BUILD_ARGS
    popd >/dev/null
fi

echo "== Step 4: install your firmware =="
pushd "$CDJ_DIR" >/dev/null
# Re-running with --firmware/--key every time re-triggers a decrypt-key
# lookup step (cdj-nxs2-qemu's own launcher/setup.py, picking a Python with
# the `cryptography` package) that, on this project's own setup, returns a
# POSIX-style path a native Windows Python child process cannot open -
# harmless the first time (nothing installed yet to compare against) but a
# hard failure on a repeat run. Once your firmware is already unpacked here,
# skip naming it again; setup.sh's own "already installed" check (used by
# plain `./setup.sh --model ddjrzx`) takes over instead.

# setup.py's own USB-stick step always needs a music source the first time
# (-y makes it non-interactive, so it can't just ask): without --music or
# --tracks, and with no USB image built yet, it dies outright. Default to an
# empty folder so a first run with neither flag gets a blank stick instead
# of stopping here; any later run (once extract/usbmedia3.img exists) skips
# this because neither MUSIC_ARGS condition applies.
MUSIC_ARGS=()
if [ -n "$MUSIC" ]; then
    MUSIC_ARGS=(--music "$MUSIC")
elif [ -n "$TRACKS" ]; then
    MUSIC_ARGS=(--tracks "$TRACKS")
elif [ ! -f "$CDJ_DIR/extract/usbmedia3.img" ]; then
    # --music (the plain rekordbox-export path), not --tracks: --tracks
    # reads tags from real audio files via collection_xml.py, which fails
    # outright on an empty folder. --music only warns about the missing
    # PIONEER/ folder and images whatever is there, empty folder included.
    EMPTY_MUSIC_DIR="$HERE/tools/empty-usb-stick"
    mkdir -p "$EMPTY_MUSIC_DIR"
    MUSIC_ARGS=(--music "$EMPTY_MUSIC_DIR")
fi

if [ -f "$CDJ_DIR/extract/ddjrzx/initramfs.cpio" ]; then
    echo "Firmware already installed in extract/ddjrzx/; not re-unpacking."
    ./setup.sh -y --model ddjrzx --skip-dsp "${MUSIC_ARGS[@]}"
else
    ./setup.sh -y --model ddjrzx --firmware "$FIRMWARE" --key "$KEY" --skip-dsp "${MUSIC_ARGS[@]}"
fi
popd >/dev/null

echo "== Step 5: boot =="
echo "Starting QEMU - all three screens render side by side in one window."
echo "Close the window, or Ctrl-C here, to stop."

# ./start.sh itself is not used for this step: its generic launcher (shared
# with every other player in this framework) sizes the virtio-gpu display
# from the model's single MODEL_SCREEN value and passes no guest-side video=
# hint, so the guest kernel falls back to a default (640x480) mode and the
# three screens' tiles land on the wrong canvas. The invocation below mirrors
# the one this project verified produces the correct 3x800x480 layout:
# an explicit 2400x480 virtio-gpu framebuffer plus a matching video= kernel
# parameter, with fb0 (center), fb2 (left) and fb4 (right) tiled across it
# (see linux/families/imx6-pdj/standins.tbl's ddjrzx rows, tile=0/1/2 tiles=3).
QEMU_BASE="$(grep '^QEMU_BUILD=' "$CDJ_DIR/cdj.conf" 2>/dev/null | cut -d= -f2- | tr -d "'\"")"
QEMU_BASE="${QEMU_BASE:-$HOME/qemu-build-mingw}"
QEMU_BIN="${QEMU_BASE}-vm/qemu-system-arm"
[ -f "${QEMU_BIN}.exe" ] && QEMU_BIN="${QEMU_BIN}.exe"
if [ ! -f "$QEMU_BIN" ]; then
    echo "Could not find qemu-system-arm next to the build tree ($QEMU_BIN)." >&2
    exit 1
fi

# qemu-system-arm.exe is a native Windows program: an MSYS2-style path
# (/c/tmp/...) passed to it fails to open, so every path handed to it is
# converted to Windows form first.
native() { command -v cygpath >/dev/null 2>&1 && cygpath -w "$1" || echo "$1"; }

mkdir -p "$CDJ_DIR/logs"

# guest-initrd.cpio (the installed firmware plus the current overlay) and
# emmc.img (a blank sparse disk, the first time) are normally built by
# launcher/vm.py's own prepare(), called from ./start.sh's own run - which
# this step deliberately doesn't use (see above). Call prepare() directly
# instead, so the direct QEMU invocation below has both files; it's a no-op
# once they already exist.
(
    cd "$CDJ_DIR"
    for _py in "${CDJ_PYTHON:-}" python3 python; do
        [ -n "$_py" ] || continue
        if "$_py" -c 'import sys; sys.exit(sys.version_info < (3, 8))' >/dev/null 2>&1; then
            "$_py" -c "
import sys, os
sys.path.insert(0, '.')
from launcher import model, vm
from launcher.layout import Layout
vm.prepare(Layout(), model.load('ddjrzx'), dict(os.environ))
"
            break
        fi
    done
)

EXTRACT_DIR="$(native "$CDJ_DIR/extract/ddjrzx")"
KERNEL="$(native "$CDJ_DIR/extract/linux/arm/Image")"
SERIAL_LOG="$(native "$CDJ_DIR/logs/ddjrzx.log")"
QEMU_BIN="$(native "$QEMU_BIN")"

APPEND="console=ttyAMA0 rdinit=/init logo.nologo vt.global_cursor_default=0 video=Virtual-1:2400x480"
QEMU_ARGS=(-M virt -cpu cortex-a15 -m 1G -smp 4 -name "QEMU (DDJ-RZX three screens)"
    -kernel "$KERNEL" -initrd "$EXTRACT_DIR/guest-initrd.cpio"
    -drive "file=$EXTRACT_DIR/emmc.img,if=none,format=raw,id=emmc,cache=unsafe"
    -device virtio-blk-device,drive=emmc
    -device virtio-gpu-pci,xres=2400,yres=480
    -device virtio-keyboard-pci -device virtio-tablet-pci
    -device virtio-serial-pci
    -serial "file:$SERIAL_LOG"
    -display gtk,zoom-to-fit=on -monitor none -no-reboot)

if [ "$NET" = 1 ]; then
    # lcdapp builds its interface name as "usb%d"; the standin's constructor
    # hook renames eth0 to usb0 via CDJ_NET_RENAME. This is what lets
    # VirtualDJ/rekordbox discover the guest and stream screen content to it.
    APPEND="$APPEND net.ifnames=0 cdj.djlink CDJ_NET_RENAME=usb0 ip=192.168.110.1::192.168.110.2:255.255.255.0::eth0:off"
    QEMU_ARGS+=(-device "virtio-net-pci,netdev=net0,mac=52:54:00:12:34:56"
                -netdev "socket,id=net0,listen=127.0.0.1:$NET_PORT")
fi
QEMU_ARGS=(-append "$APPEND" "${QEMU_ARGS[@]}")

RELAY_PID=""
USBIP_SERVER_PID=""
ATTACHED_PORT=""

cleanup() {
    if [ -n "$ATTACHED_PORT" ] && [ -n "$USBIP_EXE" ]; then
        "$USBIP_EXE" detach -p "$ATTACHED_PORT" >/dev/null 2>&1 || true
    fi
    [ -n "$USBIP_SERVER_PID" ] && kill "$USBIP_SERVER_PID" >/dev/null 2>&1 || true
    [ -n "$RELAY_PID" ] && kill "$RELAY_PID" >/dev/null 2>&1 || true
}
trap cleanup EXIT

"$QEMU_BIN" "${QEMU_ARGS[@]}" &
QEMU_PID=$!
echo "QEMU started (pid=$QEMU_PID)."

# MSYS2's $! is its own virtual PID, not the real Windows PID the resize
# helper's Win32 EnumWindows/GetWindowThreadProcessId needs. /proc/<pid>/winpid
# doesn't exist for a plain exec'd native .exe under the plain (non-MINGW64)
# bash.exe the .bat launches - confirmed by testing - so translate via
# `ps -W`'s WINPID column instead, which does.
QEMU_WINPID="$(ps -W 2>/dev/null | awk -v p="$QEMU_PID" '$1 == p { print $4 }')"
QEMU_WINPID="${QEMU_WINPID:-$QEMU_PID}"

if [ "$WIN_SCALE" != 0 ]; then
    ( sleep 4; "${CDJ_PYTHON:-python3}" "$HERE/tools/resize_qemu_window.py" --pid "$QEMU_WINPID" \
        --scale "$WIN_SCALE" 2>/dev/null || true ) &
fi

mkdir -p "$HERE/tools/logs"

if [ "$NET" = 1 ]; then
    echo "== Step 6: network (VirtualDJ / rekordbox screen content) =="
    : > "$HERE/tools/logs/ddjrzx_net_relay.log"
    python3 "$HERE/tools/ddjrzx_net_relay.py" --qemu-port "$NET_PORT" \
        --log "$HERE/tools/logs/ddjrzx_net_relay.log" &
    RELAY_PID=$!
    echo "Net relay started (pid=$RELAY_PID), log: tools/logs/ddjrzx_net_relay.log"
fi

if [ "$USB" = 1 ]; then
    echo "== Step 7: USB-IP (controller identity for VirtualDJ / rekordbox) =="
    if [ -z "$USBIP_EXE" ]; then
        if command -v usbip.exe >/dev/null 2>&1; then
            USBIP_EXE="$(command -v usbip.exe)"
        elif [ -f "/c/Program Files/USBip/usbip.exe" ]; then
            USBIP_EXE="/c/Program Files/USBip/usbip.exe"
        fi
    fi
    if [ -z "$USBIP_EXE" ]; then
        echo "WARNING: usbip.exe not found. Install usbip-win2's client driver"
        echo "(https://github.com/vadimgrn/usbip-win2) and pass --usbip-exe"
        echo "<path> or add it to PATH. Skipping USB-IP device attach - the"
        echo "DJ software will not detect a controller without it."
    else
        : > "$HERE/tools/logs/ddjrzx_usbip_device.log"
        python3 "$HERE/tools/ddjrzx_usbip_device.py" --listen 127.0.0.1:3240 \
            --log >"$HERE/tools/logs/ddjrzx_usbip_device.log" 2>&1 &
        USBIP_SERVER_PID=$!
        echo "USB-IP server started (pid=$USBIP_SERVER_PID)."
        for _ in $(seq 1 20); do
            grep -q "listening on" "$HERE/tools/logs/ddjrzx_usbip_device.log" 2>/dev/null && break
            sleep 0.3
        done
        if "$USBIP_EXE" attach -r 127.0.0.1 -b 1-1 2>&1 | tee /tmp/ddjrzx_usbip_attach.out; then
            ATTACHED_PORT="$(grep -oE 'port [0-9]+' /tmp/ddjrzx_usbip_attach.out | head -1 | grep -oE '[0-9]+')"
            [ -z "$ATTACHED_PORT" ] && ATTACHED_PORT="1"
            echo "DDJ-RZX USB device attached (port $ATTACHED_PORT)."
        else
            echo "WARNING: usbip attach failed; the DJ software will not see a controller."
        fi
    fi
fi

echo "Ready. Close the QEMU window, or Ctrl-C here, to stop everything."
wait "$QEMU_PID" 2>/dev/null || true
