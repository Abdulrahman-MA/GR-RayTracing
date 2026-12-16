#!/usr/bin/env python3
"""Zero-dependency binary P6 PPM to 8-bit RGB PNG converter."""

import argparse
import os
import struct
import sys
import zlib


def read_ppm_p6(path):
    """Read a binary P6 PPM file, returning (width, height, rgb_8bit_bytes)."""
    with open(path, "rb") as f:
        tokens = []
        while len(tokens) < 4:
            ch = f.read(1)
            if not ch:
                raise ValueError(f"Unexpected EOF while reading PPM header in {path}")
            if ch in b" \t\r\n":
                continue
            if ch == b"#":
                f.readline()
                continue

            buf = bytearray(ch)
            while True:
                nxt = f.read(1)
                if not nxt:
                    raise ValueError(f"Unexpected EOF inside PPM header token in {path}")
                if nxt in b" \t\r\n":
                    break
                if nxt == b"#" and len(tokens) < 3:
                    f.readline()
                    break
                buf.extend(nxt)
            tokens.append(buf.decode("ascii"))

        magic, width_str, height_str, max_val_str = tokens
        if magic != "P6":
            raise ValueError(f"Unsupported PPM format '{magic}' in {path}; expected 'P6'")

        width = int(width_str)
        height = int(height_str)
        max_val = int(max_val_str)
        if width <= 0 or height <= 0:
            raise ValueError(f"Invalid PPM dimensions {width}x{height} in {path}")
        if max_val <= 0 or max_val > 65535:
            raise ValueError(f"Invalid PPM max_val {max_val} in {path}")

        expected_samples = width * height * 3
        raw = f.read()

    if max_val < 256:
        if len(raw) < expected_samples:
            raise ValueError(
                f"Truncated P6 pixel data in {path}: expected {expected_samples} bytes, got {len(raw)}"
            )
        raw_samples = raw[:expected_samples]
        if max_val == 255:
            rgb_bytes = raw_samples
        else:
            lut = bytes(min(255, (v * 255 + max_val // 2) // max_val) for v in range(max_val + 1))
            if max_val < 255:
                lut = lut + bytes([255]) * (255 - max_val)
            rgb_bytes = raw_samples.translate(lut)
    else:
        expected_bytes = expected_samples * 2
        if len(raw) < expected_bytes:
            raise ValueError(
                f"Truncated 16-bit P6 pixel data in {path}: expected {expected_bytes} bytes, got {len(raw)}"
            )
        samples = struct.unpack(f">{expected_samples}H", raw[:expected_bytes])
        half = max_val // 2
        rgb_bytes = bytes(min(255, (v * 255 + half) // max_val) for v in samples)

    return width, height, rgb_bytes


def _png_chunk(chunk_type, data):
    """Build a single PNG chunk with 4-byte length, type, payload, and CRC32."""
    crc = zlib.crc32(chunk_type)
    crc = zlib.crc32(data, crc) & 0xFFFFFFFF
    return struct.pack(">I", len(data)) + chunk_type + data + struct.pack(">I", crc)


def write_png_rgb8(path, width, height, rgb_bytes):
    """Write 8-bit RGB pixel data to a PNG file using pure stdlib zlib."""
    row_stride = width * 3
    if len(rgb_bytes) != row_stride * height:
        raise ValueError(
            f"RGB buffer size mismatch: expected {row_stride * height}, got {len(rgb_bytes)}"
        )

    scanlines = bytearray(height * (row_stride + 1))
    mv_src = memoryview(rgb_bytes)
    dst_stride = row_stride + 1
    for y in range(height):
        dst_off = y * dst_stride
        scanlines[dst_off] = 0  # Filter type 0 (None)
        scanlines[dst_off + 1 : dst_off + dst_stride] = mv_src[
            y * row_stride : (y + 1) * row_stride
        ]

    ihdr = struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)
    compressed = zlib.compress(bytes(scanlines), level=6)

    png_data = (
        b"\x89PNG\r\n\x1a\n"
        + _png_chunk(b"IHDR", ihdr)
        + _png_chunk(b"IDAT", compressed)
        + _png_chunk(b"IEND", b"")
    )

    out_dir = os.path.dirname(os.path.abspath(path))
    if out_dir:
        os.makedirs(out_dir, exist_ok=True)
    with open(path, "wb") as f:
        f.write(png_data)


def convert_ppm_to_png(input_path, output_path=None):
    """Convert a single binary P6 PPM file to an 8-bit RGB PNG file."""
    if output_path is None:
        base, _ = os.path.splitext(input_path)
        output_path = f"{base}.png"
    width, height, rgb_bytes = read_ppm_p6(input_path)
    write_png_rgb8(output_path, width, height, rgb_bytes)
    return output_path, width, height


def main(argv=None):
    parser = argparse.ArgumentParser(
        description="Convert binary P6 PPM image(s) to 8-bit RGB PNG using Python stdlib only."
    )
    parser.add_argument("input_ppm", nargs="?", help="Input .ppm file path")
    parser.add_argument("output_png", nargs="?", help="Optional output .png file path")
    parser.add_argument(
        "--dir",
        dest="directory",
        help="Convert every *.ppm file in <directory> to *.png",
    )
    args = parser.parse_args(argv)

    if args.directory:
        if args.input_ppm or args.output_png:
            parser.error("Cannot combine --dir with positional input/output paths.")
        if not os.path.isdir(args.directory):
            print(f"Error: directory not found: {args.directory}", file=sys.stderr)
            return 1
        ppm_files = sorted(
            f for f in os.listdir(args.directory) if f.lower().endswith(".ppm")
        )
        if not ppm_files:
            print(f"No .ppm files found in {args.directory}")
            return 0
        for name in ppm_files:
            in_path = os.path.join(args.directory, name)
            out_path, w, h = convert_ppm_to_png(in_path)
            print(f"Converted {in_path} -> {out_path} ({w}x{h})")
        return 0

    if not args.input_ppm:
        parser.error("Provide <input.ppm> [output.png] or --dir <directory>.")

    if not os.path.isfile(args.input_ppm):
        print(f"Error: input file not found: {args.input_ppm}", file=sys.stderr)
        return 1

    try:
        out_path, w, h = convert_ppm_to_png(args.input_ppm, args.output_png)
        print(f"Converted {args.input_ppm} -> {out_path} ({w}x{h})")
    except (OSError, ValueError) as exc:
        print(f"Error converting {args.input_ppm}: {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
