#!/usr/bin/env python3
"""Generate the optional rim_sdf.png distance field for UI_PBR directional rim.

Encoding expected by UI_PBR:
    R = 0.5 + signed_distance / (2 * SDFRange)
    signed_distance is positive inside the icon and negative outside,
    measured in source-texture pixels.

The SDF should describe the same silhouette that the UI material uses.  For a
hollow icon, generate it from the base texture's alpha (or from a mask whose
white area is the complete glass/refraction area), not from the visible ring
alone.

Example:
    python tools/generate_rim_sdf.py base_icon.png rim_sdf.png --range 32
"""
from __future__ import annotations

import argparse
from pathlib import Path

import numpy as np
from PIL import Image


def _edt_1d(f: np.ndarray) -> np.ndarray:
    """Felzenszwalb 1-D squared Euclidean distance transform."""
    n = f.shape[0]
    d = np.empty(n, dtype=np.float64)
    v = np.zeros(n, dtype=np.int32)
    z = np.empty(n + 1, dtype=np.float64)
    k = 0
    v[0] = 0
    z[0] = -np.inf
    z[1] = np.inf
    for q in range(1, n):
        while True:
            p = int(v[k])
            s = ((f[q] + q * q) - (f[p] + p * p)) / (2.0 * (q - p))
            if s > z[k] or k == 0:
                break
            k -= 1
        k += 1
        v[k] = q
        z[k] = s
        z[k + 1] = np.inf
    k = 0
    for q in range(n):
        while z[k + 1] < q:
            k += 1
        p = int(v[k])
        d[q] = (q - p) * (q - p) + f[p]
    return d


def _edt_2d(mask: np.ndarray) -> np.ndarray:
    """Distance from every pixel to the nearest True pixel in mask."""
    inf = 1.0e12
    f = np.where(mask, 0.0, inf).astype(np.float64)
    for y in range(f.shape[0]):
        f[y, :] = _edt_1d(f[y, :])
    for x in range(f.shape[1]):
        f[:, x] = _edt_1d(f[:, x])
    return np.sqrt(f)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("input", type=Path, help="source icon PNG (alpha or aperture mask)")
    parser.add_argument("output", type=Path, help="rim_sdf.png to write")
    parser.add_argument("--range", type=float, default=32.0, help="SDFRange in source pixels (default 32)")
    parser.add_argument("--threshold", type=int, default=128, help="inside alpha threshold (default 128)")
    parser.add_argument(
        "--source",
        choices=("alpha", "luma", "red"),
        default="alpha",
        help="which channel defines the silhouette (default alpha)",
    )
    args = parser.parse_args()

    image = Image.open(args.input).convert("RGBA")
    pixels = np.asarray(image)
    if args.source == "alpha":
        mask = pixels[:, :, 3] >= args.threshold
    elif args.source == "red":
        mask = pixels[:, :, 0] >= args.threshold
    else:
        luma = (0.2126 * pixels[:, :, 0] + 0.7152 * pixels[:, :, 1] + 0.0722 * pixels[:, :, 2])
        mask = luma >= args.threshold

    # Distance from inside pixels to the nearest outside pixel (positive part).
    distance_to_outside = _edt_2d(~mask)
    # Distance from outside pixels to the nearest inside pixel (negative part).
    distance_to_inside = _edt_2d(mask)
    signed_distance = np.where(mask, distance_to_outside, -distance_to_inside)

    range_pixels = max(float(args.range), 1.0)
    encoded = np.clip(0.5 + signed_distance / (2.0 * range_pixels), 0.0, 1.0)
    out = np.rint(encoded * 255.0).astype(np.uint8)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    Image.fromarray(out, mode="L").save(args.output)
    print(f"wrote {args.output} ({image.width}x{image.height}, range={range_pixels:g}px)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
