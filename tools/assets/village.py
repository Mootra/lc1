"""Assemble the checked-in Modular Village kit. Run with uv run --with numpy tools/assets/village.py."""
from functools import cache
import json
from pathlib import Path
import struct
from zipfile import ZipFile

import numpy as np

runtime = Path(__file__).resolve().parents[2] / "runtime"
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
        axes = (np.argmax(abs(normal), axis=1)[:, None] + [1, 2]) % 3
        uv = np.take_along_axis(p[valid], axes[:, None, :], axis=2)
        uv = (uv - uv.min((0, 1))) / np.maximum(np.ptp(uv, axis=(0, 1)), .01)
        uv[:, :, 1] = 1 - uv[:, :, 1]
        tiles = np.broadcast_to(tile, len(p))[valid]
        uv = (np.stack([tiles % 3, tiles // 3], axis=1)[:, None] + (24 + 720 * uv) / 768) / 3
        colors = np.broadcast_to(tint, (len(p), 3))[valid]
        self.faces.append(np.concatenate([p[valid], np.repeat(normal[:, None], 3, axis=1),
                                          uv, np.repeat(colors[:, None], 3, axis=1)], axis=2))

    def place(self, name, scale, offset=(0, 0, 0), turns=0):
        points, tiles, colors = part(name)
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


def save(name, walls, roof):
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

    for label, mesh in (("Walls", walls), ("Roof", roof)):
        if not mesh.faces:
            continue
        vertices, indices = np.unique(np.concatenate(mesh.faces).reshape(-1, 11).astype("<f4"),
                                      axis=0, return_inverse=True)
        attributes = dict(POSITION=accessor(vertices[:, :3], "VEC3"),
                          NORMAL=accessor(vertices[:, 3:6], "VEC3"),
                          TEXCOORD_0=accessor(vertices[:, 6:8], "VEC2"),
                          COLOR_0=accessor(vertices[:, 8:], "VEC3"))
        idx = len(doc["nodes"])
        doc["nodes"].append(dict(name=label, mesh=idx, translation=[0, idx, 0]))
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
    walls, roof = Mesh(), Mesh()
    if name == "waterwheel":
        walls.place("Waterwheel_1", (.96, .81, .81))
    elif name == "well":
        walls.place("Prop_Well_1", (1, .66, 1))
    elif name == "tent":
        walls.place("Canopy_Full", (.88, .825, .77))
    else:
        tower = name in ("keep_tower", "watchtower", "gatehouse", "belfry")
        open_sides = name in ("market", "canopy", "pavilion", "workshop", "smithy")
        floors = 3 if tower else 2 if name in ("town", "town_end", "inn", "guildhall") else 1
        stone = tower or name in ("guildhall", "mill")
        wood = name in ("warehouse", "harbour", "woodcutter")
        if not open_sides:
            walls.box((0, .5, 0), (.966, 1, .966), 2 if stone else 1 if wood else 4, (1, .94, .86))
            walls.box((0, .07, 0), (1, .14, 1), 3, (1, 1, 1))
            for level in range(floors):
                walls.box((0, (level + .95) / floors, 0), (1, .065 / floors, 1))
                for side in range(4):
                    for u in (-.29, 0, .29):
                        if level == 0 and side == 3 and u == 0:
                            walls.place("Wall_Prop_Door_Simple", (.15, .55 / floors, .32),
                                        (0, 0, .453), side)
                            continue
                        if u == 0 or (tower and level == 0):
                            continue
                        x, z = [(.47, u), (u, -.47), (-.47, -u), (-u, .47)][side]
                        walls.place("Stucco_Window_Double_Narrow_Tall", (.075, .41 / floors, .2),
                                    (x, (level + .12) / floors, z), side)
        for x in (-.48, .48):
            for z in (-.48, .48):
                walls.box((x, .5, z), (.052, 1, .052))
            walls.box((x, .96, 0), (.064, .08, 1.06))
            walls.box((0, .96, x), (1.06, .08, .064))
        if name in ("market", "workshop"):
            walls.box((0, .17, .26), (.94, .34, .36), 1)
            walls.place("Prop_Crate_1", (.23, .28, .25), (.24, .34, .25))
        if name in ("shop", "shop_end", "inn"):
            walls.place("Wall_Prop_Sign_1", (.21, .28, .12), (.32, .48, .54), 3)
        if name == "smithy":
            # The forge opens along local +Z. Match the hearth, chimney and anvil in layout.cpp.
            walls.box((0, .5, -.385), (1, 1, .23), 2, (1, 1, 1))
            walls.box((-.445, .5, 0), (.11, 1, 1), 2, (1, 1, 1))
            walls.box((0, .215, -.29), (.333, .43, .27), 3, (1, 1, 1))
            walls.box((.0556, 1.325, -.3846), (.22, 2.65, .154), 2, (1, 1, 1))
            walls.box((-.011, .115, .208), (.13, .23, .093))
            walls.box((-.011, .29, .208), (.06, .16, .045), 8, (.08, .08, .08))
            walls.box((-.011, .34, .223), (.11, .06, .16), 8, (.13, .14, .15))
            walls.box((-.322, .155, .019), (.089, .31, .27), 1)
        if tower or name == "pavilion":
            for turn in range(4):
                p = np.array([[[-.58, 0, .58], [.58, 0, .58], [0, 1, 0]]])
                for _ in range(turn):
                    p = p[:, :, [2, 1, 0]] * [1, 1, -1]
                roof.add(p, 6)
        else:
            for turn in (0, 2):
                for z in (-.375, -.125, .125, .375):
                    roof.place("Roof_Straight_Side_Eave", (.50, .88, .25),
                               (.25 if turn == 0 else -.25, -.055, z), turn)
            if not open_sides:
                for z in (-.493, .493):
                    p = [[-.50, 0, z], [.50, 0, z], [0, .91, z]]
                    roof.add([p if z > 0 else p[::-1]], 1 if wood else 4)
            if name.endswith("_end") or name in ("guildhall", "homestead", "smithy"):
                for faces in roof.faces:
                    faces[:, :, [0, 2, 3, 5]] = faces[:, :, [2, 0, 5, 3]] * [1, -1, 1, -1]
    save(name, walls, roof)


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
