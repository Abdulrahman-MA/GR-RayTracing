import sys
import numpy as np


def parse_ppm(file_path):
    with open(file_path, "rb") as f:
        tokens = []
        while len(tokens) < 4:
            ch = f.read(1)
            if not ch:
                raise ValueError("Unexpected EOF while reading PPM header")
            if ch in b" \t\r\n":
                continue
            if ch == b"#":
                f.readline()
                continue
            buf = bytearray(ch)
            while True:
                nxt = f.read(1)
                if not nxt or nxt in b" \t\r\n":
                    break
                if nxt == b"#":
                    f.readline()
                    break
                buf.extend(nxt)
            tokens.append(buf.decode("ascii"))

        magic, width_str, height_str, max_val_str = tokens
        if magic != "P6":
            raise ValueError(f"Unsupported PPM format: {magic}")

        width = int(width_str)
        height = int(height_str)
        max_val = int(max_val_str)
        if width <= 0 or height <= 0:
            raise ValueError(f"Invalid PPM dimensions: {width}x{height}")
        if max_val <= 0 or max_val > 65535:
            raise ValueError(f"Invalid PPM max_val: {max_val}")

        dtype = np.uint8 if max_val < 256 else np.dtype(">u2")
        expected_samples = width * height * 3
        pixel_data = np.frombuffer(f.read(), dtype=dtype)
        if pixel_data.size < expected_samples:
            raise ValueError(
                f"Truncated PPM pixel data: expected {expected_samples} samples, got {pixel_data.size}"
            )
        pixel_data = pixel_data[:expected_samples].reshape((height, width, 3))
        if max_val != 255:
            pixel_data = pixel_data.astype(np.float64) * (255.0 / max_val)
        return pixel_data


def extract_shadow_metrics(pixel_data):
    height, width = pixel_data.shape[:2]
    gray = np.mean(pixel_data, axis=2)
    shadow_mask = gray < 10.0

    area_pixels = int(np.sum(shadow_mask))
    if area_pixels == 0:
        raise ValueError("Empty shadow mask: no shadow pixels found.")

    area_eq_radius = float(np.sqrt(area_pixels / np.pi))

    padded = np.pad(shadow_mask, pad_width=1, mode="constant", constant_values=False)
    interior = (
        padded[:-2, 1:-1]
        & padded[2:, 1:-1]
        & padded[1:-1, :-2]
        & padded[1:-1, 2:]
    )
    edge_mask = shadow_mask & (~interior)
    y_edges, x_edges = np.where(edge_mask)

    x_coords = x_edges.astype(np.float64) + 0.5
    y_coords = y_edges.astype(np.float64) + 0.5

    if x_coords.size >= 3:
        design = np.column_stack([2.0 * x_coords, 2.0 * y_coords, np.ones_like(x_coords)])
        rhs = x_coords**2 + y_coords**2
        cx, cy, c0 = np.linalg.lstsq(design, rhs, rcond=None)[0]
        r0_sq = cx**2 + cy**2 + c0
        if r0_sq > 0.0 and np.isfinite(r0_sq):
            center_x = float(cx)
            center_y = float(cy)
            r0 = float(np.sqrt(r0_sq))
        else:
            center_x = float(np.mean(x_coords))
            center_y = float(np.mean(y_coords))
            r0 = float(np.mean(np.sqrt((x_coords - center_x) ** 2 + (y_coords - center_y) ** 2)))
    else:
        center_x = float(np.mean(x_coords))
        center_y = float(np.mean(y_coords))
        r0 = area_eq_radius

    radii = np.sqrt((x_coords - center_x) ** 2 + (y_coords - center_y) ** 2)
    rms_residual = float(np.sqrt(np.mean((radii - r0) ** 2)) / (r0 + 1e-12))

    return {
        "area_pixels": area_pixels,
        "area_eq_radius": area_eq_radius,
        "center_x": center_x,
        "center_y": center_y,
        "r0": r0,
        "offset_x": center_x - 0.5 * width,
        "offset_y": center_y - 0.5 * height,
        "rms_residual": rms_residual,
    }


def main():
    if len(sys.argv) < 2:
        print("Usage: python analyze_shadow.py <image.ppm>")
        return 1

    img_path = sys.argv[1]
    try:
        pixels = parse_ppm(img_path)
        metrics = extract_shadow_metrics(pixels)
    except (OSError, ValueError) as exc:
        print(f"Error analyzing {img_path}: {exc}", file=sys.stderr)
        return 1

    print(f"Shadow Analysis for {img_path}:")
    print(f"Area-equivalent radius R_A (pixels): {metrics['area_eq_radius']:.3f}")
    print(
        f"Fitted circle center (x, y): ({metrics['center_x']:.3f}, {metrics['center_y']:.3f}), "
        f"R0: {metrics['r0']:.3f}"
    )
    print(f"Centroid offset (dx, dy): ({metrics['offset_x']:+.3f}, {metrics['offset_y']:+.3f})")
    print(f"Circularity residual RMS: {metrics['rms_residual']:.4e}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
