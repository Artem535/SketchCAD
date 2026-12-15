#!/usr/bin/env python3
"""Generate the original Galaxy speaker artwork.

The two PNG files are original procedural artwork for this project.  They are
not traced from, composited from, or otherwise derived from third-party images.
Regeneration requires Python 3 and Pillow; the application build itself only
reads the committed PNG files.

Run from the repository root:

    python3 tools/generate_galaxy_art.py
"""

from __future__ import annotations

import argparse
import math
from pathlib import Path

from PIL import Image, ImageDraw

SUPERSAMPLE = 3


def star_points(cx: float, cy: float, radius: float, waist: float = 0.66,
                samples: int = 720) -> list[tuple[float, float]]:
    """Return a smooth four-point star outline with concave sides."""
    points: list[tuple[float, float]] = []
    for index in range(samples):
        angle = 2.0 * math.pi * index / samples
        reach = radius * (1.0 - waist * abs(math.sin(2.0 * angle)))
        points.append((SUPERSAMPLE * (cx + reach * math.cos(angle)),
                       SUPERSAMPLE * (cy + reach * math.sin(angle))))
    return points


def draw_star(draw: ImageDraw.ImageDraw, cx: float, cy: float, radius: float,
              fill: int, rotation: float = 0.0) -> None:
    points = star_points(cx, cy, radius)
    if rotation:
        rotated = []
        cosine = math.cos(rotation)
        sine = math.sin(rotation)
        for px, py in points:
            dx = px / SUPERSAMPLE - cx
            dy = py / SUPERSAMPLE - cy
            rotated.append((SUPERSAMPLE * (cx + dx * cosine - dy * sine),
                            SUPERSAMPLE * (cy + dx * sine + dy * cosine)))
        points = rotated
    draw.polygon(points, fill=fill)


def bezier(p0, p1, p2, p3, t):
    u = 1.0 - t
    return (u ** 3 * p0[0] + 3 * u * u * t * p1[0] +
            3 * u * t * t * p2[0] + t ** 3 * p3[0],
            u ** 3 * p0[1] + 3 * u * u * t * p1[1] +
            3 * u * t * t * p2[1] + t ** 3 * p3[1])


def stamp_band(draw: ImageDraw.ImageDraw, p0, p1, p2, p3, width: float,
               fill: int) -> None:
    """Stamp overlapping discs instead of a very wide polyline.

    Pillow's wide-line renderer can produce hatching at large widths; a chain
    of discs gives a clean solid band for the asset.
    """
    radius = SUPERSAMPLE * width / 2.0
    for index in range(601):
        x, y = bezier(p0, p1, p2, p3, index / 600.0)
        x *= SUPERSAMPLE
        y *= SUPERSAMPLE
        draw.ellipse((x - radius, y - radius, x + radius, y + radius),
                     fill=fill)


def stamp_arc(draw: ImageDraw.ImageDraw, cx: float, cy: float, radius: float,
              start: float, end: float, width: float, fill: int) -> None:
    half = SUPERSAMPLE * width / 2.0
    for index in range(241):
        angle = start + (end - start) * index / 240.0
        x = SUPERSAMPLE * (cx + radius * math.cos(angle))
        y = SUPERSAMPLE * (cy + radius * math.sin(angle))
        draw.ellipse((x - half, y - half, x + half, y + half), fill=fill)


def build_galaxy() -> Image.Image:
    """A dark disc split by a white S-shaped arm, with five black stars.

    Black connected components: the two large galaxy halves, one central star
    in the white nucleus and four corner stars.  That is exactly 7 components.
    White details are holes or the background, not foreground inlays.
    """
    width = 1000
    centre = 500
    image = Image.new("L", (width * SUPERSAMPLE, width * SUPERSAMPLE), 255)
    draw = ImageDraw.Draw(image)

    draw.ellipse(
        (SUPERSAMPLE * (centre - 380), SUPERSAMPLE * (centre - 380),
         SUPERSAMPLE * (centre + 380), SUPERSAMPLE * (centre + 380)),
        fill=0)

    # White S-band crossing the whole disc; it separates two connected halves.
    stamp_band(draw, (80, 390), (330, 300), (670, 700), (920, 610), 96, 255)

    # White nucleus and open white arcs; these are holes in the two halves.
    nucleus = 78
    draw.ellipse(
        (SUPERSAMPLE * (centre - nucleus), SUPERSAMPLE * (centre - nucleus),
         SUPERSAMPLE * (centre + nucleus), SUPERSAMPLE * (centre + nucleus)),
        fill=255)
    stamp_arc(draw, 500, 430, 260, math.radians(200), math.radians(330), 26, 255)
    stamp_arc(draw, 500, 570, 260, math.radians(20), math.radians(150), 26, 255)
    stamp_arc(draw, 500, 430, 160, math.radians(210), math.radians(300), 18, 255)
    stamp_arc(draw, 500, 570, 160, math.radians(30), math.radians(120), 18, 255)

    # White four-point star holes inside the two large components.
    for x, y, radius in ((360, 280, 26), (650, 720, 24), (650, 300, 20),
                         (360, 700, 20), (500, 260, 16), (500, 740, 16)):
        draw_star(draw, x, y, radius, 255)

    # Four black stars in the white corners, still inside the disc's square.
    for x, y, radius, rotation in ((155, 155, 30, 0.25), (845, 155, 24, 0.0),
                                   (845, 845, 28, 0.45), (155, 845, 22, 0.15)):
        draw_star(draw, x, y, radius, 0, rotation)

    # The fifth black star sits in the white nucleus.
    draw_star(draw, 500, 500, 32, 0)

    return finish(image, width)


def build_star() -> Image.Image:
    """Two nested black four-point star outlines (exactly 2 components)."""
    width = 980
    centre = 490
    image = Image.new("L", (width * SUPERSAMPLE, width * SUPERSAMPLE), 255)
    draw = ImageDraw.Draw(image)

    # Outer ring: black star with a smaller white star cut out of its centre.
    draw_star(draw, centre, centre, 400, 0)
    draw_star(draw, centre, centre, 360, 255)
    # Inner ring, separate from the outer ring and centred in its white hole.
    draw_star(draw, centre, centre, 165, 0)
    draw_star(draw, centre, centre, 130, 255)

    return finish(image, width)


def finish(image: Image.Image, width: int) -> Image.Image:
    image = image.resize((width, width), Image.Resampling.LANCZOS)
    # One-bit black/white output keeps Otsu tracing deterministic and clean.
    return image.point(lambda value: 0 if value < 128 else 255)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--output-dir",
        type=Path,
        default=Path(__file__).resolve().parent.parent / "assets" /
        "galaxy_speakers",
        help="Directory for galaxy.png and star.png")
    args = parser.parse_args()
    args.output_dir.mkdir(parents=True, exist_ok=True)
    build_galaxy().save(args.output_dir / "galaxy.png", optimize=True)
    build_star().save(args.output_dir / "star.png", optimize=True)
    print(f"Wrote {args.output_dir / 'galaxy.png'} and "
          f"{args.output_dir / 'star.png'}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
