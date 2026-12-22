#!/usr/bin/env python3
"""Export terrain regions from the present-day map's SVG landshape using the standard library.

Sample mainland and island polygons at cell centres; use terrain washes, excluding political boundaries.
By default, update the checked-in YAML data. Use --check to detect stale data and --preview
for an SVG overlay of the sampled cells and source coastline.
"""

import argparse
import hashlib
import math
from pathlib import Path
import re
import xml.etree.ElementTree as ET


ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / "docs/map/continent-present.svg"
OUTPUT = ROOT / "runtime/server/maps/present-land.yaml"
COLUMNS, ROWS = 2250, 1500
TILE_SIZE = 16
CELL = 2400 / COLUMNS
METRES = TILE_SIZE / CELL
ORIGIN = (-18752, -15744)


def read_outline():
    root = ET.parse(SOURCE).getroot()
    extent = tuple(map(float, root.attrib["viewBox"].split()))
    if extent != (0, 0, 2400, 1600):
        raise ValueError("Map coordinates have changed; review the world scale")
    shape = next(e for e in root.iter() if e.get("id") == "landshape")
    # Accept only absolute M/L/Z paths; reject curves and relative coordinates explicitly.
    path = shape.attrib["d"]
    number = r"-?\d+(?:\.\d+)?"
    pair = rf"({number})\s+({number})"
    polygons = []
    for part in path.split("Z")[:-1]:
        if not re.fullmatch(rf"\s*M{pair}(?:\s+L{pair})+\s*", part):
            raise ValueError("landshape must contain closed polygons using absolute M/L/Z commands")
        polygons.append([(float(x), float(y)) for x, y in re.findall(pair, part)])
    if not polygons or path.split("Z")[-1].strip():
        raise ValueError("landshape is empty or contains an unclosed polygon")
    return polygons


def rasterize(polygons):
    grid = [[False] * COLUMNS for _ in range(ROWS)]
    for row in range(ROWS):
        y = (row + 0.5) * 1600 / ROWS
        for polygon in polygons:
            crossings = []
            for a, b in zip(polygon, polygon[1:] + polygon[:1]):
                if (a[1] <= y < b[1]) or (b[1] <= y < a[1]):
                    crossings.append(a[0] + (y - a[1]) * (b[0] - a[0]) / (b[1] - a[1]))
            crossings.sort()
            if len(crossings) % 2:
                raise ValueError("An outline scanline has an odd number of intersections")
            for left, right in zip(crossings[::2], crossings[1::2]):
                start = max(0, math.ceil(left * COLUMNS / 2400 - 0.5))
                end = min(COLUMNS, math.ceil(right * COLUMNS / 2400 - 0.5))
                for column in range(start, end):
                    grid[row][column] = True
    return grid


def regions(grid):
    # IDs match make_present. Sample the terrain washes, not the faction overlay.
    result = [[int(land) for land in row] for row in grid]
    for path in ET.parse(SOURCE).getroot().iter():
        if "d" not in path.attrib or path.get("filter") not in ("url(#soft)", "url(#softer)"):
            continue
        points = [(float(x), float(y)) for x, y in re.findall(
            r"[ML](-?[0-9.]+) (-?[0-9.]+)", path.get("d"))]
        if path.get("stroke") == "#b39c78":
            radius = float(path.get("stroke-width")) / 2
            for x, y in points:
                for j in range(max(0, int((y-radius)/CELL)), min(ROWS, int((y+radius)/CELL)+1)):
                    for i in range(max(0, int((x-radius)/CELL)), min(COLUMNS, int((x+radius)/CELL)+1)):
                        if grid[j][i] and math.hypot((i+.5)*CELL-x, (j+.5)*CELL-y) <= radius:
                            result[j][i] = 3
            continue
        region = {"#f4f6f1": 6, "#d8ae72": 4, "#8fa566": 2}.get(path.get("fill"))
        if region is None:
            continue
        for j, row in enumerate(rasterize([points])):
            for i, inside in enumerate(row):
                if inside and grid[j][i]:
                    result[j][i] = 7 if region == 2 and result[j][i] in (3, 6) else region
    for j, row in enumerate(result):
        for i, value in enumerate(row):
            if value and (i + .5) * CELL >= 1940:
                row[i] = 8
    return result


def land_runs(grid):
    runs = []
    for row, values in enumerate(grid):
        start = previous = 0
        for column, region in enumerate(values + [0]):
            if region != previous:
                if previous:
                    runs.append((row, start, column, previous))
                previous, start = region, column
    return runs


def land_yaml(runs):
    digest = hashlib.sha256(SOURCE.read_bytes()).hexdigest()
    body = "\n".join(f"  - [{row}, {start}, {end}, {region}]" for row, start, end, region in runs)
    return (f"# Generated from continent-present.svg, SHA256 {digest}\n"
            f"# Row, first column, exclusive end column, region ID. Unlisted cells are sea.\n"
            f"size: [{COLUMNS}, {ROWS}]\nruns:\n{body}\n")


def preview(runs, destination):
    root = ET.parse(SOURCE).getroot()
    shape = next(e for e in root.iter() if e.get("id") == "landshape")
    colors = {1: "#bccc80", 2: "#38654a", 3: "#8d8890", 4: "#d89151",
              6: "#e5eced", 7: "#468281", 8: "#eaca87"}
    rects = "".join(
        f'<rect x="{start * CELL}" y="{row * CELL}" '
        f'width="{(end - start) * CELL}" height="{CELL}" fill="{colors[region]}"/>'
        for row, start, end, region in runs
    )
    destination.parent.mkdir(parents=True, exist_ok=True)
    destination.write_text(
        '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 2400 1600">'
        '<rect width="2400" height="1600" fill="#567e91"/>'
        f'<g shape-rendering="crispEdges">{rects}</g>'
        f'<path d="{shape.attrib["d"]}" fill="none" stroke="#fff" stroke-width="1"/>'
        f'<g transform="translate({-ORIGIN[0]/METRES} {-ORIGIN[1]/METRES}) scale({1/METRES})">'
        '<rect x="-160" y="-384" width="320" height="384" fill="#a57760"/>'
        '<rect x="-64" y="80" width="128" height="116" fill="#daba7d"/>'
        '<circle cx="0" cy="32" r="75" fill="#ffec59" stroke="#493d1d" stroke-width="15"/></g>'
        '<g fill="white" font-size="26" font-family="sans-serif">'
        f'<text x="70" y="70">{COLUMNS * TILE_SIZE} x {ROWS * TILE_SIZE} m / {TILE_SIZE} m cells</text>'
        '<text x="70" y="110">White: source coastline / Yellow: spawn</text>'
        '</g></svg>\n', encoding="utf-8")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--preview", type=Path)
    args = parser.parse_args()
    polygons = read_outline()
    grid = rasterize(polygons)
    runs = land_runs(regions(grid))
    content = land_yaml(runs)
    if args.check:
        if not OUTPUT.exists() or OUTPUT.read_text(encoding="utf-8") != content:
            raise SystemExit("Continent data is stale: run python3 docs/map/export_continent.py")
    else:
        OUTPUT.write_text(content, encoding="utf-8")
    if args.preview:
        preview(runs, args.preview)
    print(f"{len(polygons)} outlines, {sum(map(sum, grid))} land cells, {len(runs)} runs; "
          f"{'data is up to date' if args.check else 'exported'}")


if __name__ == "__main__":
    main()
