"""Read-only memory probe for a running rekordbox, used to (re)find field offsets.

    python -X utf8 rbprobe.py class .?AVRowDataTrack@db@@ [sub-object offset]
    python -X utf8 rbprobe.py dump  <vtable rva hex> [size hex] [text to look for]
    python -X utf8 rbprobe.py refs  <address hex>

As a module: rd(addr, n), q(addr), s(ptr), find(qword), vtable(classname, at).
"""
import ctypes as C, struct, subprocess, sys

k = C.WinDLL("kernel32", use_last_error=True)
k.OpenProcess.restype = C.c_void_p
class MBI(C.Structure):
    _fields_ = [("base", C.c_void_p), ("alloc_base", C.c_void_p), ("alloc_prot", C.c_uint32), ("part", C.c_uint16),
                ("size", C.c_size_t), ("state", C.c_uint32), ("prot", C.c_uint32), ("type", C.c_uint32)]
k.VirtualQueryEx.argtypes = [C.c_void_p, C.c_void_p, C.c_void_p, C.c_size_t]
k.VirtualQueryEx.restype = C.c_size_t
k.ReadProcessMemory.argtypes = [C.c_void_p, C.c_void_p, C.c_void_p, C.c_size_t, C.c_void_p]

pid, base = map(int, subprocess.check_output(["powershell", "-NoProfile", "-c",
    'Get-Process rekordbox | % { "{0} {1}" -f $_.Id, [int64]$_.MainModule.BaseAddress }']).split()[:2])
h = k.OpenProcess(0x410, False, pid)          # read and query only

def rd(a, n):
    b = C.create_string_buffer(n)
    return b.raw if k.ReadProcessMemory(h, a, b, n, None) else None

def q(a):
    r = rd(a, 8)
    return struct.unpack("<Q", r)[0] if r else 0

def s(p):
    """UTF-8 string at p, or None."""
    if not 0x10000 < p < 0x7FFFFFFFFFFF:
        return None
    r = rd(p, 260) or rd(p, 32)
    try:
        t = r.split(b"\0")[0].decode("utf-8")
    except Exception:
        return None
    return t if t and t.isprintable() else None

def regions():
    a, m = 0x10000, MBI()
    while k.VirtualQueryEx(h, a, C.byref(m), C.sizeof(m)):
        start = m.base or 0
        if m.state == 0x1000 and m.type == 0x20000 and m.prot == 4 and m.size <= 1 << 28:
            yield start, m.size
        if start + m.size <= a:
            break
        a = start + m.size

def find(value):
    """Addresses of every aligned qword equal to value in private memory."""
    pat, out = struct.pack("<Q", value), []
    for start, size in regions():
        d = rd(start, size)
        i = d.find(pat) if d else -1
        while i >= 0:
            if i % 8 == 0:
                out.append(start + i)
            i = d.find(pat, i + 8)
    return out

def image():
    pe = struct.unpack("<I", rd(base + 0x3C, 4))[0]
    size = struct.unpack("<I", rd(base + pe + 24 + 56, 4))[0]
    img = bytearray(size)
    for at in range(0, size, 4096):
        r = rd(base + at, min(4096, size - at))
        if r:
            img[at:at + len(r)] = r
    return bytes(img)

def vtable(name, at=0):
    """RVA of a class's vtable from its MSVC RTTI name, or None."""
    img = image()
    n = img.find(name.encode() + b"\0")
    if n < 16:
        return None
    type_rva = n - 16
    pos = img.find(struct.pack("<I", type_rva))
    while pos >= 0:
        loc = pos - 12
        if loc % 4 == 0 and loc >= 0:
            w = struct.unpack_from("<6I", img, loc)
            if w[0] == 1 and w[1] == at and w[3] == type_rva and w[5] == loc:
                p = img.find(struct.pack("<Q", base + loc))
                return p + 8 if p >= 0 else None
        pos = img.find(struct.pack("<I", type_rva), pos + 1)
    return None

if __name__ == "__main__":
    cmd, args = sys.argv[1], sys.argv[2:]
    if cmd == "class":
        v = vtable(args[0], int(args[1]) if len(args) > 1 else 0)
        print("not found" if v is None else "vtable rva %x, %d instances" % (v, len(find(base + v))))
    elif cmd == "refs":
        for a in find(int(args[0], 16))[:40]:
            print(hex(a))
    elif cmd == "dump":
        size = int(args[1], 16) if len(args) > 1 else 0x480
        shown = 0
        for a in find(base + int(args[0], 16)):
            r = rd(a, size)
            if not r:
                continue
            fields = [(o, s(struct.unpack_from("<Q", r, o)[0])) for o in range(8, size - 7, 8)]
            if len(args) > 2 and not any(v and args[2].lower() in v.lower() for _, v in fields):
                continue
            print("object", hex(a))
            for o, v in fields:
                if v and len(v) > 1:
                    print("  +%03x %r" % (o, v[:80]))
            shown += 1
            if shown == 3:
                break
