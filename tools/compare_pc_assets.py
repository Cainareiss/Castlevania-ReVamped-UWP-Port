"""Compare extracted PC sprite pixels with the open-source GameMaker project."""

from pathlib import Path
from PIL import Image, ImageChops
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'native'))
from import_assets import read_yy

ROOT = Path(__file__).resolve().parents[1]
PC = ROOT / 'native' / 'investigation' / 'pc-extracted' / 'Sprites'

same = changed = missing = 0
differences = []
for metadata in (ROOT / 'sprites').glob('*/*.yy'):
    name = metadata.stem
    try:
        frames = read_yy(metadata)['frames']
    except (KeyError, ValueError):
        continue
    for i, frame in enumerate(frames):
        original = metadata.parent / (frame['name'] + '.png')
        pc = PC / f'{name}_{i}.png'
        if not original.exists() or not pc.exists():
            missing += 1
            differences.append((name, i, 'missing'))
            continue
        with Image.open(original) as a, Image.open(pc) as b:
            if a.size == b.size and ImageChops.difference(a.convert('RGBA'), b.convert('RGBA')).getbbox() is None:
                same += 1
            else:
                changed += 1
                differences.append((name, i, f'{a.size} vs {b.size}'))

print(f'Identical: {same}; changed: {changed}; missing: {missing}')
for font in ('fntHUD', 'fntMessage', 'fntCritical'):
    with Image.open(ROOT / 'fonts' / font / f'{font}.png') as a, Image.open(ROOT / 'native' / 'investigation' / 'pc-extracted' / 'Fonts' / f'{font}.png') as b:
        print(f'{font}: {"identical" if a.size == b.size and ImageChops.difference(a.convert("RGBA"), b.convert("RGBA")).getbbox() is None else "different"}')
print('First 100 differences:')
for item in differences[:100]:
    print(*item)
