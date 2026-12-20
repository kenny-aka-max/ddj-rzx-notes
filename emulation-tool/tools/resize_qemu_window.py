#!/usr/bin/env python3
"""Resize the QEMU GTK window so its client area matches the guest's real
framebuffer resolution exactly (no black letterbox bars top/bottom/sides).

GTK's display backend letterboxes the framebuffer inside the window's client
area whenever that client area isn't exactly the same aspect ratio as the
framebuffer (or is simply the wrong size). This measures the window's own
chrome (title bar + borders) by comparing GetWindowRect to GetClientRect,
then sets the window's outer size so the *client* area becomes exactly
`--client-size` (default: the real 2400x480 three-screen framebuffer, scaled
by --scale so it fits comfortably on a normal monitor).
"""
import argparse
import ctypes
import ctypes.wintypes as wt
import sys
import time

user32 = ctypes.windll.user32


class RECT(ctypes.Structure):
    _fields_ = [("left", ctypes.c_long), ("top", ctypes.c_long),
                ("right", ctypes.c_long), ("bottom", ctypes.c_long)]


def find_qemu_window(pid, timeout=20.0):
    deadline = time.time() + timeout
    WNDENUMPROC = ctypes.WINFUNCTYPE(ctypes.c_bool, wt.HWND, wt.LPARAM)
    while time.time() < deadline:
        found = []

        def cb(hwnd, lparam):
            p = wt.DWORD()
            user32.GetWindowThreadProcessId(hwnd, ctypes.byref(p))
            if p.value == pid and user32.IsWindowVisible(hwnd):
                title = ctypes.create_unicode_buffer(256)
                user32.GetWindowTextW(hwnd, title, 256)
                if "QEMU" in title.value.upper():
                    found.append(hwnd)
            return True

        user32.EnumWindows(WNDENUMPROC(cb), 0)
        if found:
            return found[0]
        time.sleep(0.3)
    return None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--pid", type=int, required=True)
    ap.add_argument("--client-size", default="2400x480",
                     help="real guest framebuffer resolution, WxH")
    ap.add_argument("--scale", type=float, default=0.5,
                     help="scale factor applied to --client-size")
    ap.add_argument("--pos", default="120,120", help="window position X,Y")
    args = ap.parse_args()

    fb_w, fb_h = (int(v) for v in args.client_size.lower().split("x", 1))
    want_w = max(1, round(fb_w * args.scale))
    want_h = max(1, round(fb_h * args.scale))
    x, y = (int(v) for v in args.pos.split(",", 1))

    hwnd = find_qemu_window(args.pid)
    if not hwnd:
        print("resize_qemu_window: QEMU window not found", flush=True)
        sys.exit(1)

    win_rect = RECT()
    client_rect = RECT()
    user32.GetWindowRect(hwnd, ctypes.byref(win_rect))
    user32.GetClientRect(hwnd, ctypes.byref(client_rect))
    border_w = (win_rect.right - win_rect.left) - (client_rect.right - client_rect.left)
    border_h = (win_rect.bottom - win_rect.top) - (client_rect.bottom - client_rect.top)

    out_w = want_w + border_w
    out_h = want_h + border_h
    user32.ShowWindow(hwnd, 9)  # SW_RESTORE
    user32.SetWindowPos(hwnd, 0, x, y, out_w, out_h, 0x0040)  # HWND_TOP, SWP_SHOWWINDOW
    print("resize_qemu_window: client=%dx%d window=%dx%d+%d+%d" %
          (want_w, want_h, out_w, out_h, x, y), flush=True)


if __name__ == "__main__":
    main()
