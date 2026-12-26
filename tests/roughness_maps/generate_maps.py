from pathlib import Path

from PIL import Image
import numpy as np

root = Path(__file__).resolve().parent
w = h = 512
x = np.linspace(0, 1, w, dtype=np.float32)[None, :]
y = np.linspace(0, 1, h, dtype=np.float32)[:, None]
lo, hi = 0.04, 1.0


def save(name, roughness):
    roughness = np.clip(roughness, 0, 1)
    value = np.rint(roughness * 255).astype(np.uint8)
    image = Image.fromarray(
        np.dstack([value, value, value, np.full_like(value, 255)]), "RGBA"
    )
    image.save(root / name)


save("A_sharp.png", np.where(x < 0.5, lo, hi))
save("B_smooth_gradient.png", lo + (hi - lo) * x)
save("C_reverse_gradient.png", hi + (lo - hi) * x)

multi = lo + (hi - lo) * np.clip((x - 0.05) / 0.35, 0, 1)
multi = np.where(
    x > 0.55,
    np.where(((np.floor(x * 16) % 2) == 0), lo, hi),
    multi,
)
circle = ((x - 0.8) ** 2 + (y - 0.5) ** 2) < 0.08 ** 2
multi = np.where(circle, 0.75, multi)
save("D_multi_region.png", multi)
save(
    "E_high_frequency.png",
    np.where(((np.floor(x * 128) + np.floor(y * 128)) % 2) == 0, lo, hi),
)

print("created", len(list(root.glob("*.png"))), "maps in", root)
