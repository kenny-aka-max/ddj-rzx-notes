#!/usr/bin/env python3
"""Make rekordbox 6 drive the DDJ-RZX QEMU emulator's screens.

NOT run automatically by boot_ddjrzx.sh - this is a separate, optional,
manual tool, run by hand after the emulator and rekordbox are both up.
VirtualDJ needs none of this and is the fully-supported, tested path; this
script is an experimental best-effort for rekordbox specifically, with
known, unresolved issues - see KNOWN ISSUES below before relying on it.

rekordbox only starts its DdjManager (the PDJ-Netsearch UDP handshake and
the six screen TCP connections boot_ddjrzx.sh's relay bridges into the
guest) once Windows reports a network adapter named exactly "DDJ-RZX" -
normally created by the real DDJ-RZX's i.MX6 USB-Ethernet gadget (USB
vendor/product 2b73:000f). This script instead injects a fake adapter
answer via Frida and forces DdjManager::start directly - a real, standards-
compliant alternative (a second USB/IP device implementing that gadget)
was also built and gets further in some ways, but has its own serious
unresolved issues (see KNOWN ISSUES); neither approach is a clean,
finished recipe yet.

This targets rekordbox 6.8.8's exact code addresses (RVAs). A different
rekordbox build will need new RVAs re-derived the same way (ghidra,
matching the DdjManager/DdjDetect/ddj_detect_impl functions) - this script
does not try to detect or adapt to a version mismatch, it will just
silently do nothing useful if the RVAs no longer point at the right code.

KNOWN ISSUES (none of these are fixed - use at your own risk)
---------------------------------------------------------------
- Crashes rekordbox when it tries to display the side screens (not just
  the center one): EXCEPTION_ACCESS_VIOLATION at a fixed address inside
  rekordbox.exe, root-caused to a null field on an internal singleton that
  only rekordbox's own real device-enumeration path (which this hook
  bypasses) would normally populate. The center screen alone has been seen
  working; loading a second deck or otherwise reaching the side screens
  has reproduced the crash.
- rekordbox can show two rekordbox.exe processes at once (a thin launcher/
  splash process plus the real engine); this script already tries every
  matching PID rather than assuming the first one is right, and retries
  attaching for up to 30 seconds since the real engine process can spawn
  a few seconds after the launcher one appears - but a slow or unusual
  startup may still need a manual retry.
- USB-MIDI control does not come up through this path either way.

Usage: run after rekordbox is open and its window is visible.
    python rb6_frida_attach.py [--pid <pid>] [--duration <seconds>]
Finds rekordbox.exe's PID automatically unless --pid is given. Prints
progress and exits when rekordbox closes or --duration elapses (default:
until rekordbox exits, checked every few seconds - effectively "forever").
"""
import argparse
import json
import os
import subprocess
import sys
import time

try:
    import frida
except ImportError:
    # A vendored frida copy, if pip install frida isn't available in this
    # environment - adjust FRIDA_VENDORED_PATH below for your own setup.
    FRIDA_VENDORED_PATH = os.path.join(
        os.environ.get("LOCALAPPDATA", ""), "Temp", "opencode", "frida_pkg")
    sys.path.insert(0, FRIDA_VENDORED_PATH)
    import frida

# Fakes a Windows IP_ADAPTER_INFO node (GetAdaptersInfo's linked list) named
# "DDJ-RZX" on 127.0.0.1/8, which is all DdjDetect's polling loop checks for.
JS = r'''
function writeFakeAdapter(cur) {
  cur.writePointer(ptr(0));
  cur.add(12).writeUtf8String('{32AFE5B2-4CDD-4154-B646-4E6C05BD823F}');
  cur.add(272).writeUtf8String('DDJ-RZX');
  cur.add(404).writeU32(6);
  let mac=[0x0E,0x17,0xAC,0x10,0x0D,0x01]; for (let i=0;i<6;i++) cur.add(408+i).writeU8(mac[i]);
  cur.add(416).writeU32(16); cur.add(420).writeU32(6); cur.add(424).writeU32(1);
  cur.add(432).writePointer(ptr(0));
  cur.add(440).writePointer(ptr(0)); cur.add(448).writeUtf8String('127.0.0.1'); cur.add(464).writeUtf8String('255.0.0.0'); cur.add(480).writeU32(0);
  cur.add(488).writePointer(ptr(0)); cur.add(496).writeUtf8String('127.0.0.1'); cur.add(512).writeUtf8String(''); cur.add(528).writeU32(0);
  cur.add(536).writePointer(ptr(0)); cur.add(544).writeUtf8String('127.0.0.1'); cur.add(560).writeUtf8String(''); cur.add(576).writeU32(0);
  cur.add(584).writeU32(0);
}
const out = {events: [], errors: [], started: false};
function ev(s) { if (out.events.length < 100) out.events.push(s); }
const m = Process.findModuleByName('iphlpapi.dll');
if (m) {
  const exps = {}; m.enumerateExports().forEach(function(e){ exps[e.name] = e.address; });
  const a = exps['GetAdaptersInfo'];
  if (a) {
    Interceptor.attach(a, {
      onEnter: function(args) { this.p = args[0]; },
      onLeave: function(ret) {
        if (ret.toInt32() === 0 && !this.p.isNull()) {
          try { writeFakeAdapter(this.p); ev('fake DDJ-RZX adapter written'); }
          catch (e) { out.errors.push('writeFakeAdapter: ' + e); }
        }
      }
    });
  } else { out.errors.push('no GetAdaptersInfo export'); }
} else { out.errors.push('no iphlpapi.dll'); }

const rb = Process.findModuleByName('rekordbox.exe');
const base = rb.base;
setTimeout(function () {
  try {
    const fnMgr = new NativeFunction(base.add(0xe246c0), 'pointer', []);
    const mgr = fnMgr();
    const fnStart = new NativeFunction(base.add(0x131e760), 'void', ['pointer']);
    fnStart(mgr);
    out.started = true;
    ev('DdjManager::start called on ' + mgr.toString());
  } catch (e) { out.errors.push('start: ' + e); }
}, 1200);
rpc.exports = { getOut: function () { return JSON.stringify(out, null, 1); } };
'''


def find_rekordbox_pids():
    """Every rekordbox.exe PID tasklist sees. There can be more than one -
    a thin launcher/splash process alongside the real engine - and frida
    can enumerate but not attach to the wrong one (ProcessNotFoundError),
    so callers should try them all rather than assume the first."""
    out = subprocess.run(
        ["tasklist", "/FI", "IMAGENAME eq rekordbox.exe", "/FO", "CSV", "/NH"],
        capture_output=True, text=True, check=False).stdout.strip()
    pids = []
    for line in out.splitlines():
        # Real rows are quoted CSV ("rekordbox.exe","1234",...); anything
        # else (an "INFO: no tasks" message, a blank line, a process that
        # exited mid-list) isn't one - skip it rather than crash on it.
        if not line.startswith('"'):
            continue
        fields = line.split(",")
        if len(fields) < 2:
            continue
        try:
            pids.append(int(fields[1].strip('"')))
        except ValueError:
            continue
    return pids


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--pid", type=int, help="rekordbox.exe PID (default: found automatically)")
    ap.add_argument("--duration", type=float, default=0,
                     help="seconds to stay attached (default: until rekordbox exits)")
    args = ap.parse_args()

    device = frida.get_local_device()
    pid = None
    session = None
    # rekordbox can show up as a thin launcher/stub process (attachable to
    # tasklist, but frida.ProcessNotFoundError on attach) seconds before its
    # real engine process spawns - so this isn't a one-shot attempt, it
    # retries against whatever tasklist reports for a while.
    attach_deadline = time.monotonic() + 30.0
    tried = set()
    while session is None and time.monotonic() < attach_deadline:
        candidates = [args.pid] if args.pid else find_rekordbox_pids()
        if not candidates:
            print("rb6_frida_attach: rekordbox.exe is not running - start it first", flush=True)
            sys.exit(1)
        for candidate in candidates:
            tried.add(candidate)
            try:
                session = device.attach(candidate)
                pid = candidate
                break
            except frida.ProcessNotFoundError:
                continue
        if session is None:
            time.sleep(1.0)
    if session is None:
        print("rb6_frida_attach: could not attach to any rekordbox.exe process "
              "(%s)" % ", ".join(str(c) for c in sorted(tried)), flush=True)
        sys.exit(1)
    script = session.create_script(JS)
    errors = []

    def on_message(message, data):
        if message.get("type") == "send":
            print("rb6_frida_attach:", message["payload"], flush=True)
        else:
            errors.append(str(message))

    script.on("message", on_message)
    script.load()
    print("rb6_frida_attach: attached to rekordbox.exe pid=%d" % pid, flush=True)

    deadline = time.monotonic() + args.duration if args.duration else None
    try:
        while True:
            time.sleep(2)
            if deadline and time.monotonic() >= deadline:
                break
            if pid not in find_rekordbox_pids():
                print("rb6_frida_attach: rekordbox.exe (pid=%d) is gone, stopping" % pid, flush=True)
                break
    except KeyboardInterrupt:
        pass
    finally:
        try:
            dump = json.loads(script.exports_sync.get_out())
            for e in dump.get("events", []):
                print("rb6_frida_attach:", e, flush=True)
            for e in dump.get("errors", []) + errors:
                print("rb6_frida_attach error:", e, flush=True)
        except Exception as e:
            print("rb6_frida_attach: could not read script state:", e, flush=True)
        try:
            session.detach()
        except Exception:
            pass


if __name__ == "__main__":
    main()
