"""Stand-in for the DDJ-RZX screens, to try them without the controller.

    pip install pillow
    python preview.py          (then start rekordbox with version.dll installed)

Listens on 127.0.0.1 only. Mouse clicks and drags on a screen act as touches.
No controller buttons: click the deck number box to change the side screen's page.
"""
import io, re, socket, threading, time, tkinter as tk
from PIL import Image, ImageTk

SCREENS = [(45124, "LEFT"), (45123, "MIDDLE"), (45125, "RIGHT")]
frames, counts, conns = {}, {}, {}


def table_crc(data):
    crc = 0xFFFF
    for b in data:
        crc ^= b << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021 if crc & 0x8000 else crc << 1) & 0xFFFF
    return crc


def exact(c, n):
    out = bytearray()
    while len(out) < n:
        part = c.recv(n - len(out))
        if not part:
            raise ConnectionError
        out += part
    return bytes(out)


def serve(port, srv):
    while True:
        c, _ = srv.accept()
        print("connected", port, flush=True)
        conns[port] = c
        try:
            while True:
                head = exact(c, 1024).split(b"\0")[0].decode("ascii", "replace")
                size = re.search(r"size=(\d+)", head)
                if not size:
                    continue
                data = exact(c, int(size.group(1)))
                if port not in frames:  # check the checksum once per screen
                    want = int(re.search(r"crc=(\d+)", head).group(1))
                    print("first frame", port, len(data), "crc ok" if table_crc(data) == want else "CRC BAD", flush=True)
                frames[port] = data
                counts[port] = counts.get(port, 0) + 1
        except (ConnectionError, OSError):
            print("closed", port, flush=True)
            frames.pop(port, None)


for p in range(45123, 45129):
    s = socket.socket()
    s.setsockopt(socket.SOL_SOCKET, socket.SO_EXCLUSIVEADDRUSE, 1)
    try:
        s.bind(("127.0.0.1", p))
    except OSError:
        raise SystemExit("port %d is in use: is another copy of this running?" % p)
    s.listen(1)
    threading.Thread(target=serve, args=(p, s), daemon=True).start()


def beacon():
    u = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    while True:
        try:
            u.sendto(b"PDJ-Netsearch:DDJ-RZX".ljust(256, b"\0"), ("127.0.0.1", 45123))
        except OSError:
            pass
        time.sleep(1)


threading.Thread(target=beacon, daemon=True).start()

root = tk.Tk()
root.title("DDJ-RZX screen preview (left / middle / right)")
root.configure(bg="black")
labels = {}
for col, (port, name) in enumerate(SCREENS):
    tk.Label(root, text=name, fg="white", bg="black").grid(row=0, column=col)
    labels[port] = tk.Label(root, bg="black", borderwidth=0, padx=0, pady=0, image=ImageTk.PhotoImage(Image.new("RGB", (480, 288))))
    labels[port].grid(row=1, column=col, padx=2)


def touch(port, event, down):
    """A mouse press or drag on a screen is a finger on it (800x480 pixels)."""
    x = min(max(int(event.x * 800 / event.widget.winfo_width()), 0), 799)
    y = min(max(int(event.y * 480 / event.widget.winfo_height()), 0), 479)
    if port in conns:
        try:
            conns[port].sendall(b"T %d %d %d\n" % (x, y, down))
        except OSError:
            pass


for port, _ in SCREENS:
    for event, down in (("<ButtonPress-1>", 1), ("<B1-Motion>", 1), ("<ButtonRelease-1>", 0)):
        labels[port].bind(event, lambda e, p=port, d=down: touch(p, e, d))
status = tk.Label(root, fg="gray", bg="black", text="waiting for rekordbox")
status.grid(row=2, column=0, columnspan=3)
last = [time.time(), 0]


def tick():
    for port, _ in SCREENS:
        data = frames.get(port)
        if data:
            img = ImageTk.PhotoImage(Image.open(io.BytesIO(data)).resize((480, 288)))
            labels[port].configure(image=img)
            labels[port].image = img
    if time.time() - last[0] >= 2:
        total = sum(counts.values())
        status.configure(text="%.1f frames/s received per screen (this window redraws slower)" % ((total - last[1]) / 3 / (time.time() - last[0])))
        last[:] = [time.time(), total]
    root.after(5, tick)


tick()
root.mainloop()
