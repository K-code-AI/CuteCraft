#!/usr/bin/env python3
"""Convert a binary PPM to PNG with no third-party modules (pure zlib)."""
import sys, zlib, struct


def read_ppm(path):
    data = open(path, "rb").read()
    if data[:2] != b"P6":
        raise SystemExit("only binary PPM (P6) is supported")
    # header: P6 <w> <h> <maxval>, whitespace separated, comments allowed
    tokens, i = [], 2
    while len(tokens) < 3:
        while data[i] in b" \t\r\n":
            i += 1
        if data[i : i + 1] == b"#":
            while data[i] not in b"\r\n":
                i += 1
            continue
        j = i
        while data[j] not in b" \t\r\n":
            j += 1
        tokens.append(data[i:j])
        i = j
    i += 1
    w, h, _mx = (int(t) for t in tokens)
    px = data[i : i + w * h * 3]
    if len(px) < w * h * 3:
        raise SystemExit("truncated ppm")
    return w, h, px


def write_png(path, w, h, rgb):
    raw = bytearray()
    for y in range(h):
        raw.append(0)  # filter type 0
        raw += rgb[y * w * 3 : (y + 1) * w * 3]

    def chunk(tag, payload):
        return (
            struct.pack(">I", len(payload))
            + tag
            + payload
            + struct.pack(">I", zlib.crc32(tag + payload) & 0xFFFFFFFF)
        )

    png = b"\x89PNG\r\n\x1a\n"
    png += chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(bytes(raw), 6))
    png += chunk(b"IEND", b"")
    open(path, "wb").write(png)


if __name__ == "__main__":
    if len(sys.argv) != 3:
        raise SystemExit("usage: ppm2png.py in.ppm out.png")
    w, h, px = read_ppm(sys.argv[1])
    write_png(sys.argv[2], w, h, px)
    print(f"{sys.argv[2]} {w}x{h}")
