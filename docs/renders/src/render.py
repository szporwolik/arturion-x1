#!/usr/bin/env python3
"""Render the key ARTURION-X1 CAD parts for docs/renders.

Each scene is rendered twice on pure white and pure black backgrounds with the
same OpenSCAD colours. The pair gives an exact alpha matte, which lets the
presentation backdrop and glow be tuned without touching the CAD itself.
"""
from __future__ import annotations

import argparse
import json
import math
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np
from PIL import Image, ImageFilter

ROOT = Path(__file__).resolve().parents[3]
SRC = Path(__file__).resolve().parent
OUT = ROOT / "docs" / "renders"

# name, source, extra OpenSCAD args, camera centre, look-from direction, distance
SCENES = [
    {
        "name": "drive-rear-wheel",
        "source": "docs/renders/src/drive_rear.scad",
        "extra": [],
        "center": (5, -65, 0),
        "dir": (0.68, -1.0, 0.28),
        "dist": 450,
        "accent": "#2f8cff",
        "accent2": "#ff7a1a",
        "bloom": 0.35,
    },
    {
        "name": "drive-front-wheel",
        "source": "docs/renders/src/drive_front.scad",
        "extra": [],
        "center": (0, -32, 0),
        "dir": (0.68, -1.0, 0.32),
        "dist": 390,
        "accent": "#2f8cff",
        "accent2": "#25c9b0",
        "bloom": 0.25,
    },
    {
        "name": "enclosure-main",
        "source": "docs/renders/src/enclosure_main.scad",
        "extra": [],
        "center": (0, 25, 52),
        "dir": (0.55, 1.0, 0.32),
        "dist": 560,
        "accent": "#2f8cff",
        "accent2": "#25c9b0",
        "bloom": 0.2,
    },
    {
        "name": "panel-front-sonar-led",
        "source": "docs/renders/src/panel_front.scad",
        "extra": [],
        "center": (0, -9, 18),
        "dir": (0.36, 1.0, 0.28),
        "dist": 300,
        "accent": "#16b8d4",
        "accent2": "#ffbe55",
        "bloom": 1.1,
    },
    {
        "name": "panel-rear-led",
        "source": "docs/renders/src/panel_rear.scad",
        "extra": [],
        "center": (0, -9, 18),
        "dir": (0.36, 1.0, 0.28),
        "dist": 300,
        "accent": "#4066ff",
        "accent2": "#ff3b4a",
        "bloom": 1.0,
    },
    {
        "name": "nerf-dart-holder",
        "source": "mechanical/openscad/accessories.scad",
        "extra": ["-D", 'part="dart_holder"'],
        "center": (0, 0, 13),
        "dir": (0.38, -1.0, 0.85),
        "dist": 280,
        "accent": "#13c4c9",
        "accent2": "#f0a92e",
        "bloom": 0.15,
    },
    {
        "name": "cargo-basket",
        "source": "mechanical/openscad/accessories.scad",
        "extra": ["-D", 'part="basket"'],
        "center": (0, 0, 21),
        "dir": (0.52, -1.0, 0.78),
        "dist": 440,
        "accent": "#13c4c9",
        "accent2": "#f0a92e",
        "bloom": 0.15,
    },
    {
        "name": "servo-connector-box",
        "source": "docs/renders/src/servo_box.scad",
        "extra": [],
        "center": (0, 10, 18),
        "dir": (0.48, -0.8, 1.35),
        "dist": 385,
        "accent": "#2f8cff",
        "accent2": "#25c9b0",
        "bloom": 0.3,
    },
]


def find_openscad() -> str:
    candidates = [
        os.environ.get("OPENSCAD"),
        r"C:\Program Files\OpenSCAD\openscad.com",
        r"C:\Program Files\OpenSCAD\openscad.exe",
        shutil.which("openscad"),
        shutil.which("openscad.com"),
    ]
    for c in candidates:
        if c and Path(c).exists():
            return c
    raise SystemExit("OpenSCAD not found; set OPENSCAD to the executable")


def install_schemes() -> None:
    if sys.platform.startswith("win"):
        targets = [
            Path(os.environ.get("LOCALAPPDATA", "")) / "OpenSCAD" / "color-schemes" / "render",
            Path(os.environ.get("APPDATA", "")) / "OpenSCAD" / "color-schemes",
        ]
    elif sys.platform == "darwin":
        targets = [Path.home() / "Library" / "Application Support" / "OpenSCAD" / "color-schemes"]
    else:
        targets = [Path.home() / ".local" / "share" / "OpenSCAD" / "color-schemes"]
    for target in targets:
        if not str(target):
            continue
        target.mkdir(parents=True, exist_ok=True)
        for scheme in (SRC / "schemes").glob("*.json"):
            shutil.copyfile(scheme, target / scheme.name)


def camera_arg(scene: dict, scale: float = 1.0) -> str:
    dx, dy, dz = scene["dir"]
    n = math.sqrt(dx * dx + dy * dy + dz * dz)
    cx, cy, cz = scene["center"]
    d = scene["dist"] * scale
    ex, ey, ez = cx + dx / n * d, cy + dy / n * d, cz + dz / n * d
    return f"{ex:.3f},{ey:.3f},{ez:.3f},{cx},{cy},{cz}"


def render_raw(openscad: str, scene: dict, scheme: str, size: tuple[int, int],
               out: Path, scale: float) -> None:
    cmd = [
        openscad, "-o", str(out), "--render",
        f"--imgsize={size[0]},{size[1]}",
        f"--colorscheme={scheme}",
        "--projection=perspective",
        "--camera=" + camera_arg(scene, scale),
        "--quiet",
        str(ROOT / scene["source"]),
    ] + scene["extra"]
    res = subprocess.run(cmd, cwd=ROOT, capture_output=True, text=True)
    if res.returncode != 0 or not out.exists():
        raise RuntimeError(f"OpenSCAD failed for {scene['name']}:\n{res.stderr}\n{res.stdout}")


def hex_rgb(value: str) -> np.ndarray:
    value = value.lstrip("#")
    return np.array([int(value[i:i + 2], 16) for i in (0, 2, 4)], dtype=np.float32) / 255.0


def smoothstep(edge0: float, edge1: float, x: np.ndarray) -> np.ndarray:
    t = np.clip((x - edge0) / (edge1 - edge0), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def gaussian(mask: np.ndarray, radius: float) -> np.ndarray:
    im = Image.fromarray(np.clip(mask * 255.0, 0, 255).astype(np.uint8), mode="L")
    im = im.filter(ImageFilter.GaussianBlur(radius))
    return np.asarray(im, dtype=np.float32) / 255.0


def backdrop(w: int, h: int, accent: np.ndarray, accent2: np.ndarray) -> np.ndarray:
    yy, xx = np.mgrid[0:h, 0:w].astype(np.float32)
    u = xx / (w - 1)
    v = yy / (h - 1)
    aspect = w / h

    top = np.array([0.050, 0.090, 0.165], dtype=np.float32)
    bottom = np.array([0.012, 0.019, 0.040], dtype=np.float32)
    t = np.clip(0.65 * v + 0.35 * (0.6 * u + 0.4 * v), 0, 1)[..., None]
    bg = top * (1 - t) + bottom * t

    # Large soft glow behind the part, plus a low complementary bounce.
    rx = (u - 0.5) * aspect
    ry = v - 0.47
    r = np.sqrt(rx * rx + (ry * 1.05) ** 2) / 0.72
    glow = np.exp(-(r * 1.5) ** 2)[..., None]
    bg += glow * accent * 0.30

    r2 = np.sqrt(((u - 0.57) * aspect) ** 2 + (v - 0.86) ** 2) / 0.50
    glow2 = np.exp(-(r2 * 1.8) ** 2)[..., None]
    bg += glow2 * accent2 * 0.14

    return np.clip(bg, 0, 1)


def composite(white: np.ndarray, black: np.ndarray, accent: np.ndarray,
              accent2: np.ndarray, bloom: float) -> np.ndarray:
    h, w, _ = black.shape
    diff = np.clip((white - black).mean(axis=2), 0.0, 1.0)
    alpha = 1.0 - diff
    # Remove sub-pixel matte noise before un-premultiplying.
    alpha = np.where(alpha < 0.008, 0.0, alpha)
    fg = np.zeros_like(black)
    valid = alpha > 0.01
    fg[valid] = black[valid] / alpha[valid, None]
    fg = np.clip(fg, 0, 1)

    # A little lift and vibrance on the part itself so dark renders stay punchy.
    fg = np.clip(fg, 0, 1) ** 0.88
    lum = (fg * np.array([0.2126, 0.7152, 0.0722], dtype=np.float32)).sum(axis=2, keepdims=True)
    fg = np.clip(lum + (fg - lum) * 1.12, 0, 1)

    bg = backdrop(w, h, accent, accent2)
    scale = max(w, h) / 3840.0

    # Rim/back glow gives dark tyres and rims a silhouette against the backdrop.
    halo = gaussian(alpha, 70 * scale)
    halo_layer = halo[..., None] * accent * 0.50
    bg = 1 - (1 - bg) * (1 - np.clip(halo_layer, 0, 1))

    # Soft contact shadow.
    shift_y = int(round(26 * scale))
    shadow_src = np.roll(alpha, shift_y, axis=0)
    shadow_src[:shift_y, :] = 0
    shadow = gaussian(shadow_src, 34 * scale)
    bg *= (1 - 0.50 * shadow[..., None])

    comp = fg * alpha[..., None] + bg * (1 - alpha[..., None])

    if bloom > 0:
        bright = np.clip((comp.max(axis=2) - 0.78) / 0.16, 0.0, 1.0)
        light = comp * bright[..., None]
        glow_tight = np.stack(
            [gaussian(light[..., c], 16 * scale) for c in range(3)], axis=2)
        glow_wide = np.stack(
            [gaussian(light[..., c], 48 * scale) for c in range(3)], axis=2)
        bloom_layer = (glow_tight * 0.55 + glow_wide * 0.45) * bloom
        comp = 1 - (1 - comp) * (1 - np.clip(bloom_layer, 0, 1))

    # Vignette.
    yy, xx = np.mgrid[0:h, 0:w].astype(np.float32)
    u = (xx / (w - 1) - 0.5) * 2.0
    v = (yy / (h - 1) - 0.5) * 2.0
    vig = 1.0 - 0.34 * smoothstep(0.55, 1.35, np.sqrt(u * u + v * v))
    comp *= vig[..., None]

    return np.clip(comp, 0, 1)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--preview", action="store_true", help="fast 1280x720 output")
    parser.add_argument("--only", help="comma-separated scene names")
    parser.add_argument("--outdir", type=Path, default=None)
    args = parser.parse_args()

    size = (1280, 720) if args.preview else (3840, 2160)
    scale_factor = 1.0
    outdir = args.outdir or (Path(tempfile.gettempdir()) / "arturion-renders-preview" if args.preview else OUT)
    outdir.mkdir(parents=True, exist_ok=True)

    openscad = find_openscad()
    install_schemes()
    selected = set(args.only.split(",")) if args.only else None

    with tempfile.TemporaryDirectory(prefix="arturion-render-") as tmp:
        tmpdir = Path(tmp)
        for scene in SCENES:
            if selected and scene["name"] not in selected:
                continue
            name = scene["name"]
            white_path = tmpdir / f"{name}-white.png"
            black_path = tmpdir / f"{name}-black.png"
            render_raw(openscad, scene, "ArcWhite", size, white_path, scale_factor)
            render_raw(openscad, scene, "ArcBlack", size, black_path, scale_factor)
            white = np.asarray(Image.open(white_path).convert("RGB"), dtype=np.float32) / 255.0
            black = np.asarray(Image.open(black_path).convert("RGB"), dtype=np.float32) / 255.0
            result = composite(white, black, hex_rgb(scene["accent"]),
                               hex_rgb(scene["accent2"]), scene["bloom"])
            out = outdir / f"{name}.png"
            im = Image.fromarray((result * 255.0 + 0.5).astype(np.uint8), mode="RGB")
            im.save(out, optimize=True)
            print(f"{name}: {out} ({out.stat().st_size / 1024:.0f} KiB)")


if __name__ == "__main__":
    main()
