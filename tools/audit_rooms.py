"""Inventory GameMaker rooms and instance types before native implementation."""

from collections import Counter
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'native'))
from import_assets import read_yy

rooms = []
objects = Counter()
for file in (ROOT / 'rooms').glob('*/*.yy'):
    if file.stem != file.parent.name:
        continue
    room = read_yy(file)
    names = Counter()
    def visit(layer):
        for child in layer.get('layers', []):
            visit(child)
        if layer.get('resourceType') == 'GMRInstanceLayer':
            for item in layer.get('instances', []):
                names[item['objectId']['name']] += 1
    for layer in room.get('layers', []):
        visit(layer)
    objects.update(names)
    rooms.append((file.stem, room['roomSettings']['Width'], room['roomSettings']['Height'], sum(names.values()), names))

print(f'Rooms: {len(rooms)}; unique placed objects: {len(objects)}; total instances: {sum(objects.values())}')
print('Top 30 placed object types:')
for name, count in objects.most_common(30):
    print(f'  {name}: {count}')
print('Front gate objects:')
for name, count in next(row[4] for row in rooms if row[0] == 'entFrontGate').most_common():
    print(f'  {name}: {count}')
print('Largest 15 rooms by instance count:')
for name, width, height, count, _ in sorted(rooms, key=lambda row: row[3], reverse=True)[:15]:
    print(f'  {name}: {width}x{height}, {count} instances')
