"""Draws the program icon, a small Mondrian composition, as a Windows .ico.

    python scripts/make_icon.py desktop_app/platform/windows/mondrian.ico

Needs only the standard library. Each size is drawn on its own pixel grid, so
the black lines stay sharp, and stored as PNG inside the .ico (Windows Vista
and later read that).
"""
import struct
import sys
import zlib

PAPER = (0xF2, 0xEF, 0xE6)
BLACK = (0x14, 0x13, 0x0F)
RED = (0xD3, 0x26, 0x1D)
BLUE = (0x1C, 0x4A, 0x9C)
YELLOW = (0xF2, 0xC6, 0x1B)

# Cells, in units of the icon's width: (x0, y0, x1, y1, colour)
CELLS = [
    (0.00, 0.00, 0.64, 0.64, RED),
    (0.00, 0.64, 0.30, 1.00, BLUE),
    (0.64, 0.82, 1.00, 1.00, YELLOW),
]
# Lines: ("v", x, y0, y1) or ("h", y, x0, x1), in the same units
LINES = [
    ("v", 0.64, 0.00, 1.00),
    ("h", 0.64, 0.00, 1.00),
    ("v", 0.30, 0.64, 1.00),
    ("h", 0.82, 0.64, 1.00),
    ("h", 0.30, 0.64, 1.00),
]
SIZES = [16, 24, 32, 48, 64, 128, 256]


def draw(n):
    w = max(1, round(n * 0.055))  # line width
    frame = max(1, round(n * 0.04))  # outer black frame
    px = [[PAPER] * n for _ in range(n)]

    def fill(x0, y0, x1, y1, c):
        for y in range(max(0, y0), min(n, y1)):
            row = px[y]
            for x in range(max(0, x0), min(n, x1)):
                row[x] = c

    for x0, y0, x1, y1, c in CELLS:
        fill(round(x0 * n), round(y0 * n), round(x1 * n), round(y1 * n), c)
    for kind, a, b0, b1 in LINES:
        p = round(a * n) - w // 2
        if kind == "v":
            fill(p, round(b0 * n), p + w, round(b1 * n), BLACK)
        else:
            fill(round(b0 * n), p, round(b1 * n), p + w, BLACK)
    fill(0, 0, n, frame, BLACK)
    fill(0, n - frame, n, n, BLACK)
    fill(0, 0, frame, n, BLACK)
    fill(n - frame, 0, n, n, BLACK)
    return px


def png(px):
    n = len(px)
    raw = b"".join(
        b"\x00" + bytes(v for p in row for v in (*p, 255)) for row in px)

    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(
            ">I",
            zlib.crc32(tag + data) & 0xFFFFFFFF)

    return (b"\x89PNG\r\n\x1a\n" +
            chunk(b"IHDR", struct.pack(">IIBBBBB", n, n, 8, 6, 0, 0, 0)) +
            chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


def ico(images):
    head = struct.pack("<HHH", 0, 1, len(images))
    offset = 6 + 16 * len(images)
    entries, data = b"", b""
    for n, blob in images:
        entries += struct.pack("<BBBBHHII", n % 256, n % 256, 0, 0, 1, 32,
                               len(blob), offset + len(data))
        data += blob
    return head + entries + data


if __name__ == "__main__":
    out = sys.argv[1] if len(sys.argv) > 1 else "mondrian.ico"
    with open(out, "wb") as f:
        f.write(ico([(n, png(draw(n))) for n in SIZES]))
    print(out)
