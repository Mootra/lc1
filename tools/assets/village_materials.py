"""Build the shared village PBR atlas from the 1K Poly Haven texture sets.

Run with Python 3, Pillow and NumPy. Source images are cached outside the runtime.
"""
import argparse
from pathlib import Path
import json
import urllib.request

import numpy as np
from PIL import Image

FOLDER = Path(__file__).resolve().parents[2] / 'runtime/client/assets/textures/buildings'
# Layout is shared with village.py. Slot 8 is an untextured surface.
TILES = ('rough_wood', 'weathered_planks', 'castle_brick_01',
         'old_stone_wall', 'grey_plaster_03', 'clay_roof_tiles',
         'roof_slates_03', 'thatch_roof_angled')
TILE = 768
PAD = 24


def fetch(url, path):
    if not path.exists():
        request = urllib.request.Request(url, headers={'User-Agent': 'lc1-village-materials/1.0'})
        with urllib.request.urlopen(request, timeout=60) as response:
            path.write_bytes(response.read())
    return path


def build(cache):
    FOLDER.mkdir(parents=True, exist_ok=True)
    for channel, name, neutral in [('Diffuse', 'albedo', (255, 255, 255)),
                                   ('nor_gl', 'normal', (128, 128, 255)),
                                   ('arm', 'arm', (255, 180, 0))]:
        atlas = Image.new('RGB', (3 * TILE, 3 * TILE), neutral)
        for index, key in enumerate(TILES):
            directory = cache / key
            directory.mkdir(parents=True, exist_ok=True)
            info = fetch(f'https://api.polyhaven.com/files/{key}', directory / 'files.json')
            entry = json.loads(info.read_bytes())[channel]['1k']['jpg']
            source = fetch(entry['url'], directory / f'{channel}.jpg')
            tex = Image.open(source).convert('RGB').resize((TILE - 2 * PAD,) * 2, Image.Resampling.LANCZOS)
            values = np.array(tex)
            if key == 'clay_roof_tiles':
                values = np.rot90(values)
                if channel == 'nor_gl':
                    values = np.stack((255 - values[:, :, 1], values[:, :, 0], values[:, :, 2]), 2)
            if channel == 'Diffuse':
                # Neutralise the scan's hue before applying the per-building limewash.
                if key == 'grey_plaster_03':
                    values = np.clip(values.astype(float) * [1.28, 1.36, 1.46], 0, 255).astype('uint8')
                elif key == 'weathered_planks':
                    values = np.clip(values.astype(float) * 1.55, 0, 255).astype('uint8')
            # A wrapped gutter prevents adjacent materials leaking into the mip chain.
            tile = np.pad(values, ((PAD, PAD), (PAD, PAD), (0, 0)), mode='wrap')
            atlas.paste(Image.fromarray(tile), (index % 3 * TILE, index // 3 * TILE))
        atlas.save(FOLDER / (name + '.jpg'), quality=93, subsampling=0, optimize=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('cache', type=Path)
    build(parser.parse_args().cache)
