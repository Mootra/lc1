"""Assemble the checked-in Modular Village kit. Run with uv run --with numpy tools/assets/village.py."""
from functools import cache
import json
from pathlib import Path
import struct
from zipfile import ZipFile

import numpy as np

runtime = Path(__file__).resolve().parents[2] / "runtime/client"
folder = runtime / "assets/models/buildings"
output = folder / "village"
output.mkdir(exist_ok=True)
kit = ZipFile(folder / "source/modular_village_collection.zip")

# Tile indices follow village_materials.py. Window panes and hardware use the neutral tile.
materials = {
    "Stucco": (4, (1, .94, .84)), "Wood_Light": (1, (1, .88, .72)),
    "Wood_Medium": (0, (1, .89, .74)), "Wood_Dark": (0, (.61, .46, .37)),
    "Wood_Darker": (0, (.38, .29, .23)), "Window": (8, (.045, .083, .105)),
    "Canvas": (8, (.68, .29, .13)), "Burlap": (7, (.8, .7, .5)),
    "Red_Roof": (5, (1, 1, 1)), "Dark_Red_Roof": (5, (.83, .8, .75)),
    "Candlelight": (8, (1, .73, .3)),
}


@cache
def part(name):
    vertices, triangles, tiles, colors = [], [], [], []
    for line in kit.read(f"Modular Village/{name}.obj").decode().splitlines():
        fields = line.split()
        if not fields:
            continue
        if fields[0] == "v":
            vertices.append(list(map(float, fields[1:4])))
        elif fields[0] == "usemtl":
            mat = fields[1]
            if mat.startswith("Stone"):
                tile, tint = 3, (1, 1, 1)
            elif mat.startswith("Iron"):
                tile, tint = 8, (.12, .13, .14)
            else:
                tile, tint = materials[mat]
        elif fields[0] == "f":
            a, b, c = [int(f.split("/")[0]) - 1 for f in fields[1:]]
            triangles.append([a, b, c])
            tiles.append(tile)
            colors.append(tint)
    return np.array(vertices)[triangles], np.array(tiles), np.array(colors)


class Mesh:
    def __init__(self):
        self.faces = []

    def add(self, points, tile, tint=(1, 1, 1)):
        # Project each face along its dominant normal. This covers unwrapped and
        # zero-area source UVs and keeps each sample inside one atlas gutter.
        p = np.asarray(points, dtype=np.float32)
        normal = np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0])
        length = np.linalg.norm(normal, axis=1)
        valid = length > 0
        normal = normal[valid] / length[valid, None]
        tiles = np.broadcast_to(tile, len(p))[valid]
        # Keep vertical courses upright on both X and Z walls. Normalise in
        # object space so that thin beams don't flatten the UVs of other faces.
        coords = (p[valid] - p.min((0, 1))) / np.maximum(np.ptp(p, axis=(0, 1)), .001)
        axes = np.array([[2, 1], [0, 2], [0, 1]])[np.argmax(abs(normal), axis=1)]
        uv = np.take_along_axis(coords, axes[:, None, :], axis=2)
        uv[:, :, 1] = 1 - uv[:, :, 1]
        uv = (np.stack([tiles % 3, tiles // 3], axis=1)[:, None] + (24 + 720 * uv) / 768) / 3
        colors = np.broadcast_to(tint, (len(p), 3))[valid]
        self.faces.append(np.concatenate([p[valid], np.repeat(normal[:, None], 3, axis=1),
                                          uv, np.repeat(colors[:, None], 3, axis=1)], axis=2))

    def place(self, name, scale, offset=(0, 0, 0), turns=0, roof_tile=5):
        points, tiles, colors = part(name)
        if name.startswith("Stucco_"):
            # Reuse the frames and glazing without their modular plaster wall.
            keep = tiles != 4
            points, tiles, colors = points[keep], tiles[keep], colors[keep]
        if roof_tile != 5:
            tiles = np.where(tiles == 5, roof_tile, tiles)
        p = points * scale
        for _ in range(turns % 4):
            p = p[:, :, [2, 1, 0]] * [1, 1, -1]
        self.add(p + offset, tiles, colors)

    def box(self, center, size, tile=0, tint=(.62, .48, .4)):
        corners = np.array([[x, y, z] for x in (-.5, .5) for y in (-.5, .5) for z in (-.5, .5)])
        faces = np.array([[0, 1, 3, 2], [4, 6, 7, 5], [0, 4, 5, 1],
                          [2, 3, 7, 6], [0, 2, 6, 4], [1, 5, 7, 3]])
        points = (corners * size + center)[faces[:, [0, 1, 2, 0, 2, 3]].reshape(-1, 3)]
        self.add(points, tile, tint)


def save(name, walls, roof, door):
    doc = dict(asset={"version": "2.0"}, scenes=[{"nodes": []}], scene=0, nodes=[],
               meshes=[], bufferViews=[], accessors=[])
    data = bytearray()

    def accessor(array, kind):
        array = np.ascontiguousarray(array)
        idx = len(doc["accessors"])
        doc["bufferViews"].append(dict(buffer=0, byteOffset=len(data), byteLength=array.nbytes))
        data.extend(array.tobytes())
        entry = dict(bufferView=idx, componentType=5125 if kind == "SCALAR" else 5126,
                     count=len(array), type=kind)
        if kind == "VEC3":
            entry.update(min=array.min(0).tolist(), max=array.max(0).tolist())
        doc["accessors"].append(entry)
        return idx

    for label, mesh, origin in (("Walls", walls, [0, 0, 0]), ("Roof", roof, [0, 1, 0]),
                                ("Door", door, [0, 0, .5])):
        if not mesh.faces:
            continue
        vertices, indices = np.unique(np.concatenate(mesh.faces).reshape(-1, 11).astype("<f4"),
                                      axis=0, return_inverse=True)
        attributes = dict(POSITION=accessor(vertices[:, :3], "VEC3"),
                          NORMAL=accessor(vertices[:, 3:6], "VEC3"),
                          TEXCOORD_0=accessor(vertices[:, 6:8], "VEC2"),
                          COLOR_0=accessor(vertices[:, 8:], "VEC3"))
        idx = len(doc["nodes"])
        doc["nodes"].append(dict(name=label, mesh=idx, translation=origin))
        doc["scenes"][0]["nodes"].append(idx)
        doc["meshes"].append(dict(primitives=[dict(attributes=attributes,
            indices=accessor(indices.reshape(-1).astype("<u4"), "SCALAR"))]))
    doc["buffers"] = [dict(byteLength=len(data))]
    header = json.dumps(doc, separators=(",", ":")).encode()
    header += b" " * (-len(header) % 4)
    (output / f"{name}.glb").write_bytes(
        struct.pack("<4sIII4s", b"glTF", 2, 28 + len(header) + len(data), len(header), b"JSON")
        + header + struct.pack("<I4s", len(data), b"BIN\0") + data)


def build(name):
    walls, roof, door = Mesh(), Mesh(), Mesh()
    if name == "waterwheel":
        # The water simulation samples immersion at the bottom paddle.
        radius_scale = 2.57 / np.max(abs(part("Waterwheel_1")[0][:, :, 1]))
        walls.place("Waterwheel_1", (.96, radius_scale, radius_scale))
        # Continue the kit's short hub through the bank into the mill wall.
        walls.box((1.39, 0, 0), (2.16, .32, .32))
    elif name == "well":
        walls.place("Prop_Well_1", (1, .66, 1))
    elif name == "tent":
        walls.place("Canopy_Full", (.88, .825, .77))
    else:
        tower = name in ("keep_tower", "watchtower", "gatehouse", "belfry")
        open_sides = name in ("market", "canopy", "pavilion", "workshop", "smithy")
        floors = 3 if tower or name == "guildhall" else 2 if name in (
            "town", "town_end", "inn", "shop", "shop_end") else 1
        stone = tower or name in ("guildhall", "mill")
        wood = name in ("warehouse", "harbour", "woodcutter")
        if not open_sides:
            finish = 2 if stone else 1 if wood else 4
            wash = (1, .84, .64) if name in ("inn", "shop", "cottage_end") else (1, .96, .92)
            body = 15 / 19.5 if name == "belfry" else 1
            walls.box((0, body / 2, 0), (.966, body, .966), finish, wash)
            if name == "belfry":
                for x in (-.417, .417):
                    for z in (-.417, .417):
                        walls.box((x, .88, z), (.166, .24, .166), 3, wash)
                for side, anchor in enumerate(((.417, .84, -.166), (-.166, .84, -.417),
                                               (-.417, .84, .166), (.166, .84, .417))):
                    walls.place("Stone_Arch", (.166, .05, .334), anchor, side)
            walls.box((0, .085 / floors, 0), (1, .17 / floors, 1), 3, (1, 1, 1))
            if not tower:
                for x in (-.155, .155):
                    walls.box((x, .5, 0), (.021, 1, .991))
                    walls.box((0, .5, x), (.991, 1, .021))
            # Both kit parts share the same anchor and opening. The runtime
            # preserves these metre dimensions regardless of the lot's aspect.
            sill = .75 if name == "mill" else 0
            door.place("Stucco_Doorway_Narrow_Tall", (.75, 1.44, 1.72), (0, sill, -.254), 3)
            door.place("Wall_Prop_Door_Simple", (.75, 1.60, 1.72), (0, sill, -.254), 3)
            door.box((0, sill + 1.08, -.22), (1.71, 2.16, .44))
            for level in range(floors):
                storey = body / floors
                walls.box((0, (level + .95) * storey, 0), (1, .065 * storey, 1))
                for side in range(4):
                    if tower and level == 0:
                        continue
                    for u in (-.305, .305):
                        x, z = [(.47, u), (u, -.47), (-.47, -u), (-u, .47)][side]
                        width = .16 if name in ("mill", "belfry") else .083 if tower else .115
                        walls.place("Stucco_Window_Double_Narrow_Tall", (.048, .49 * storey, width),
                                    (x, (level + .055) * storey, z), side)
        for x in (-.48, .48):
            for z in (-.48, .48):
                walls.box((x, .5, z), (.052, 1, .052))
            walls.box((x, .96, 0), (.064, .08, 1.06))
            walls.box((0, .96, x), (1.06, .08, .064))
        if name in ("market", "workshop"):
            walls.box((0, .17, .26), (.94, .34, .36), 1)
            walls.place("Prop_Crate_1", (.23, .28, .25), (.24, .34, .25))
        if name in ("shop", "shop_end", "inn"):
            door.place("Wall_Prop_Sign_1", (1.45, 1.20, 1.20), (1.42, 1.57, .61), 3)
        if name in ("shop", "shop_end"):
            # Match the two solid shop posts and counter in the city lanes.
            for x in (-3, 3):
                door.box((x, 1.575, 2.3), (.2, 3.15, .2))
            door.box((0, 3.2, 1.1), (6.75, .16, 2.7), 8, (.52, .22, .12))
            door.box((2, .47, 2.3), (2, .94, .84), 1)
            door.place("Prop_Crate_1_Open", (.63, .52, .61), (2.44, .94, 2.3))
        if name == "smithy":
            # The forge opens along local +Z. Match the hearth, chimney and anvil in layout.cpp.
            walls.box((0, .5, -.385), (1, 1, .23), 2, (1, 1, 1))
            walls.box((-.445, .5, 0), (.11, 1, 1), 2, (1, 1, 1))
            walls.box((0, .215, -.29), (.333, .43, .27), 3, (1, 1, 1))
            walls.place("Stone_Arch_Outer", (.093, .19, .13), (.065, .43, -.215), 3)
            walls.place("Roof_Prop_Chimney_Stone", (.44, .98, .308), (.0556, .93, -.3846))
            for z in (-.25, -.06, .13, .32):
                walls.box((0, .93, z), (.98, .092, .022))
            walls.box((-.011, .115, .208), (.13, .23, .093))
            walls.box((-.011, .29, .208), (.06, .16, .045), 8, (.08, .08, .08))
            walls.box((-.011, .34, .223), (.11, .06, .16), 8, (.13, .14, .15))
            walls.box((-.322, .285, .019), (.089, .05, .27), 1)
            for x in (-.352, -.292):
                for z in (-.10, .138):
                    walls.box((x, .13, z), (.022, .26, .015))
            walls.place("Prop_Crate_1_Open", (.069, .125, .045), (-.32, .31, -.062))
            walls.place("Prop_Barrel_2", (.18, .47, .126), (.24, 0, -.21))
        if tower or name == "pavilion":
            roof.box((0, -.017, 0), (1.165, .04, 1.165))
            for turn in range(4):
                p = np.array([[[-.58, 0, .58], [.58, 0, .58], [0, 1, 0]]])
                for _ in range(turn):
                    p = p[:, :, [2, 1, 0]] * [1, 1, -1]
                roof.add(p, 6)
        else:
            tile = 7 if name == "woodcutter" else 6 if name in (
                "inn", "mill", "guildhall", "warehouse", "harbour", "town_end") else 5
            for turn in (0, 2):
                for z in (-.375, -.125, .125, .375):
                    roof.place("Roof_Straight_Side_Eave", (.50, .88, .25),
                               (.25 if turn == 0 else -.25, -.055, z), turn, tile)
            roof.box((0, 1, 0), (.045, .055, 1.05))
            if not open_sides:
                for z in (-.502, .502):
                    p = [[-.51, -.06, z], [.51, -.06, z], [0, .975, z]]
                    roof.add([p if z > 0 else p[::-1]], finish, wash)
                    roof.box((0, -.015, z), (1.04, .066, .034))
                    for x in (-.25, 0, .25):
                        h = .94 - 2 * abs(x)
                        roof.box((x, h / 2, z), (.025, h, .026))
                if name not in ("warehouse", "mill", "guildhall"):
                    roof.place("Roof_Prop_Chimney_Stone", (.18, .65, .18), (-.21, .025, -.29))
            # Street-facing doors are local +Z. A quarter turn onto a north-south
            # lane swaps the axes of the ridge in the world.
            if name in ("shop", "town", "merchant", "cottage", "inn", "guildhall",
                        "warehouse", "harbour", "smithy"):
                for faces in roof.faces:
                    faces[:, :, [0, 2, 3, 5]] = faces[:, :, [2, 0, 5, 3]] * [1, -1, 1, -1]
    save(name, walls, roof, door)


names = """gatehouse keep_tower shop_end shop town_end gabled_home town merchant guildhall
market cottage_end inn cottage smithy well belfry tent woodcutter warehouse harbour
homestead canopy workshop watchtower pavilion mill waterwheel""".split()
for key in names:
    build(key)
config = """material:
  metallic: 0
  roughness: 1
  base_color_texture: textures/buildings/albedo.jpg
  metallic_roughness_texture: textures/buildings/arm.jpg
  normal_texture: textures/buildings/normal.jpg
models:
"""
(runtime / "presentation/buildings.yaml").write_text(config + "".join(
    f"  {key}: models/buildings/village/{key}.glb\n" for key in names))
