"""Import original room data and the first native-playable slice assets.

The game logic is implemented by the native runtime; GML is never executed.
"""
import json
from pathlib import Path
import shutil
import struct
import zlib

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'native' / 'build'


def read_yy(path):
    # Remove trailing commas only outside JSON strings.
    text = path.read_text(encoding='utf-8-sig')
    result, quoted, escaped = [], False, False
    next_nonspace = [''] * len(text)
    following = ''
    for i in range(len(text) - 1, -1, -1):
        next_nonspace[i] = following
        if not text[i].isspace():
            following = text[i]
    for i, char in enumerate(text):
        if quoted:
            result.append(char)
            if escaped:
                escaped = False
            elif char == '\\':
                escaped = True
            elif char == '"':
                quoted = False
        elif char == '"':
            quoted = True
            result.append(char)
        elif char != ',' or next_nonspace[i] not in (']', '}'):
            result.append(char)
    return json.loads(''.join(result))


def decode_tiles(data, expected):
    values, index = [], 0
    while index < len(data):
        count = data[index]
        index += 1
        if count < 0:
            if index >= len(data):
                raise ValueError('Truncated repeated tile run')
            values.extend([data[index]] * -count)
            index += 1
        elif count > 0:
            if index + count > len(data):
                raise ValueError('Truncated literal tile run')
            values.extend(data[index:index+count])
            index += count
        else:
            raise ValueError('Zero-length tile run')
        if len(values) > expected:
            raise ValueError('Tile run exceeds room dimensions')
    if len(values) != expected:
        raise ValueError(f'Tile count {len(values)} != {expected}')
    return values


def icon(path, size):
    def chunk(kind, payload):
        return struct.pack('>I', len(payload)) + kind + payload + struct.pack('>I', zlib.crc32(kind + payload))
    rows = b''.join(b'\0' + bytes((70, 15, 30, 255)) * size for _ in range(size))
    path.write_bytes(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', size, size, 8, 6, 0, 0, 0)) + chunk(b'IDAT', zlib.compress(rows)) + chunk(b'IEND', b''))


def export(room_name='entFrontGate'):
    assets = OUT / 'package' / 'Assets'
    assets.mkdir(parents=True, exist_ok=True)
    textures, texture_ids, animation_ids, fonts, draws, solids, entities, omitted = [], {}, {}, {}, [], [], [], []
    entity_kinds = {
        'objCandle': 'Candle', 'objCandleTorch': 'Candle',
        'objItemHeartBig': 'HeartBig', 'objEnemyAxeKnight': 'AxeKnight',
        'objItemSubKnife': 'SubKnife', 'objItemSubRosary': 'SubRosary',
        'objUpgradeHeartMaxUp': 'HeartUpgrade', 'objUpgradeLifeMaxUp': 'LifeUpgrade',
        'objBlockMorningstar': 'BlockMorningstar',
        'objEnemyZombie': 'Zombie', 'objEnemyBlackLeopard': 'BlackLeopard',
        'objItemSubHolyWater': 'SubHolyWater',
    }

    def sprite(name):
        return read_yy(ROOT / 'sprites' / name / (name + '.yy'))

    def texture(name, frame_index=0, key=None):
        key = key or name
        if key not in texture_ids:
            meta = sprite(name)
            frame = meta['frames'][frame_index]['name']
            source = ROOT / 'sprites' / name / (frame + '.png')
            shutil.copyfile(source, assets / (key + '.png'))
            texture_ids[key] = len(textures)
            textures.append(key)
        return texture_ids[key]

    def animation(name):
        if name not in animation_ids:
            meta = sprite(name)
            animation_ids[name] = [texture(name, index, f'{name}_{index}') for index in range(len(meta['frames']))]
        return animation_ids[name]

    def font(name):
        shutil.copyfile(ROOT / 'fonts' / name / (name + '.png'), assets / (name + '.png'))
        texture_ids[name] = len(textures)
        textures.append(name)
        meta = read_yy(ROOT / 'fonts' / name / (name + '.yy'))
        fonts[name] = [meta['glyphs'].get(str(code), {}) for code in range(128)]

    room = read_yy(ROOT / 'rooms' / room_name / (room_name + '.yy'))
    def visit(layer):
        if not layer.get('visible', True):
            return
        for child in layer.get('layers', []):
            visit(child)
        kind, depth = layer['resourceType'], layer.get('depth', 0)
        if kind == 'GMRTileLayer':
            tile = layer['tiles']
            cols, rows = tile['SerialiseWidth'], tile['SerialiseHeight']
            values = decode_tiles(tile['TileCompressedData'], cols * rows)
            ts = read_yy(ROOT / layer['tilesetId']['path'])
            name = ts['spriteId']['name']
            meta = sprite(name)
            tex = texture(name)
            w, h = ts['tileWidth'], ts['tileHeight']
            atlas_cols = (meta['width'] - ts['tilexoff'] + ts['tilehsep']) // (w + ts['tilehsep'])
            for cell, raw in enumerate(values):
                raw &= 0xffffffff
                idx = raw & 0x7ffff
                if raw == 0x80000000 or idx == 0:
                    continue
                sx = ts['tilexoff'] + (idx % atlas_cols) * (w + ts['tilehsep'])
                sy = ts['tileyoff'] + (idx // atlas_cols) * (h + ts['tilevsep'])
                if sx + w > meta['width'] or sy + h > meta['height']:
                    raise ValueError(f'Tile outside atlas: {name}:{idx}')
                draws.append((depth, tex, cell % cols * w + layer.get('x', 0), cell // cols * h + layer.get('y', 0), w, h, sx, sy, w, h, raw >> 28 & 7))
        elif kind == 'GMRInstanceLayer':
            for inst in layer['instances']:
                obj = read_yy(ROOT / inst['objectId']['path'])
                if inst.get('hasCreationCode'):
                    creation = ROOT / 'rooms' / room_name / ('InstanceCreationCode_' + inst['name'] + '.gml')
                    if creation.exists() and 'if !global.dash' in creation.read_text(encoding='utf-8-sig') and obj['name'] == 'objEnemyAxeKnight':
                        omitted.append(inst['name'] + ': Axe Knight requires dash upgrade')
                        continue
                if obj['name'] in ('objBlock', 'objBlockStairL', 'objBlockStairR'):
                    block = sprite('sprBlock')
                    solids.append((inst['x'], inst['y'], block['width'] * inst.get('scaleX', 1), block['height'] * inst.get('scaleY', 1)))
                ref = obj.get('spriteId')
                if not ref or not obj.get('visible', True):
                    omitted.append(inst['objectId']['name'])
                    continue
                name = ref['name']
                meta = sprite(name)
                xs, ys = inst.get('scaleX', 1), inst.get('scaleY', 1)
                if xs <= 0 or ys <= 0 or inst.get('rotation', 0):
                    omitted.append(inst['name'] + ': transformed instance')
                    continue
                seq = meta['sequence']
                if obj['name'] in entity_kinds:
                    entities.append((entity_kinds[obj['name']], texture(name), inst['x'] - seq['xorigin']*xs, inst['y'] - seq['yorigin']*ys, meta['width']*xs, meta['height']*ys, 'HeartSmall'))
                    continue
                draws.append((depth, texture(name), inst['x'] - seq['xorigin']*xs, inst['y'] - seq['yorigin']*ys, meta['width']*xs, meta['height']*ys, 0, 0, meta['width'], meta['height'], 0))
        else:
            omitted.append(layer['name'] + ': ' + kind)
    for layer in room['layers']:
        visit(layer)
    # GameMaker lets a candle absorb an overlapping placed item on creation.
    # It must be hidden until the candle is broken, not drawn as a pickup.
    hidden = set()
    for i, item in enumerate(entities):
        if item[0] not in ('HeartBig', 'SubKnife', 'SubRosary', 'SubHolyWater'):
            continue
        for j, candle in enumerate(entities):
            if candle[0] != 'Candle':
                continue
            if item[2] < candle[2] + candle[4] and item[2] + item[4] > candle[2] and item[3] < candle[3] + candle[5] and item[3] + item[5] > candle[3]:
                entities[j] = (*candle[:6], item[0])
                hidden.add(i)
                break
    entities = [entity for i, entity in enumerate(entities) if i not in hidden]
    front_draws, front_solids, front_entities = draws, solids, entities
    front_width, front_height = room['roomSettings']['Width'], room['roomSettings']['Height']
    front_omitted, front_hidden = omitted, hidden
    room_name = 'entFoyer'
    room = read_yy(ROOT / 'rooms' / room_name / (room_name + '.yy'))
    draws, solids, entities, omitted = [], [], [], []
    for layer in room['layers']:
        visit(layer)
    hidden = set()
    for i, item in enumerate(entities):
        if item[0] not in ('HeartBig', 'SubKnife', 'SubRosary', 'SubHolyWater'):
            continue
        for j, candle in enumerate(entities):
            if candle[0] != 'Candle':
                continue
            if item[2] < candle[2] + candle[4] and item[2] + item[4] > candle[2] and item[3] < candle[3] + candle[5] and item[3] + item[5] > candle[3]:
                entities[j] = (*candle[:6], item[0])
                hidden.add(i)
                break
    entities = [entity for i, entity in enumerate(entities) if i not in hidden]
    foyer_draws, foyer_solids, foyer_entities = draws, solids, entities
    foyer_width, foyer_height = room['roomSettings']['Width'], room['roomSettings']['Height']
    foyer_omitted, foyer_hidden = omitted, hidden
    # These are deliberately requested by the native runtime rather than by a
    # visible room instance: Simon is normally created by objGame's GML.
    for name in ('sprSimonIdleR', 'sprSimonIdleL', 'sprSimonJumpR', 'sprSimonJumpL', 'sprItemHeart', 'bgTitle', 'bgIntro'):
        texture(name)
    for name in ('sprSimonWalkR', 'sprSimonWalkL', 'sprSimonWhipR', 'sprSimonWhipL', 'sprSimonDamageR', 'sprSimonDamageL', 'sprWhipLeather', 'sprWhipMorningstar', 'sprWhipFlame', 'sprWhipIce', 'sprWhipThunder', 'sprAxeKnight', 'sprAxeKnightThrow', 'sprAxeKnightThrowLow', 'sprAxeKnightAxe', 'sprZombieGoo', 'sprZombieSpawn', 'sprZombie', 'sprZombieCharge', 'sprZombieMelt', 'sprBlackLeopardMove', 'sprSubHolyWater', 'sprSubHolyWaterFlame', 'sprSubKnife', 'sprSubRosary', 'sprCandleTorch', 'sprCandleBasic', 'sprCandleSub', 'sprSmallEx', 'sprExplosion', 'sprHUDBase', 'sprHealthbar', 'sprHUDSubweapons', 'sprHUDWhip', 'sprEndingCardsSmall', 'sprEndingCardsSelector', 'sprCastlevania', 'sprIntroSimon', 'sprIntroSimonPose', 'sprFadeInShutter', 'sprFadeOutShutter', 'sprItemIcons'):
        animation(name)
    for name in ('sprMoney1', 'sprMoney5'):
        texture(name)
    for name in ('fntHUD', 'fntMessage'):
        font(name)
    for sound in ('bgmCastlevania', 'bgmUnderground', 'bgmFanfarePrologue', 'bgmVampireKiller', 'bgmFanfarePlayerMiss', 'sndMenuSelect', 'sndWeaponWhip', 'sndWeaponKnife', 'sndRosary', 'sndMenuReject', 'sndPickupHeart', 'sndPickupHeartSmall', 'sndPickupUpgrade', 'sndPickupMoney', 'sndEnemyHit1', 'sndEnemyHit2', 'sndEnemyBoom0', 'sndBlockBreak', 'sndWeaponAxe', 'sndSimonJump', 'sndSimonLand', 'sndSimonDamage'):
        shutil.copyfile(ROOT / 'native' / 'assets' / 'pc-audio' / (sound + '.wav'), assets / (sound + '.wav'))
    for sound in ('sndWeaponHolyWater', 'sndWeaponHolyWaterCrash'):
        shutil.copyfile(ROOT / 'sounds' / sound / (sound + '.wav'), assets / (sound + '.wav'))
    front_draws.sort(key=lambda d: -d[0])
    foyer_draws.sort(key=lambda d: -d[0])
    header = ['// Generated by import_assets.py. Static preview; no GML execution.', '#pragma once', 'struct Draw { int texture; float x,y,w,h,sx,sy,sw,sh; unsigned flags; };', 'struct Glyph { int x,y,w,h,offset,shift; };', 'enum class EntityKind { Candle, HeartSmall, HeartBig, Gold1, Gold5, AxeKnight, Zombie, BlackLeopard, SubKnife, SubRosary, SubHolyWater, HeartUpgrade, LifeUpgrade, BlockMorningstar };', 'struct EntityData { EntityKind kind; int texture; float x,y,w,h; EntityKind drop; };', 'inline const wchar_t* textures[] = {']
    header += ['L"Assets/' + name + '.png",' for name in textures]
    header += ['};']
    header += ['inline constexpr EntityData initialEntities[] = {']
    for kind, tex, x, y, w, h, drop in front_entities:
        header.append('{EntityKind::' + kind + ',' + str(tex) + ',' + ','.join(str(float(n)) + 'f' for n in (x, y, w, h)) + ',EntityKind::' + drop + '},')
    header += ['};']
    header += ['struct SolidRect { float x,y,w,h; };', 'inline constexpr SolidRect solidRects[] = {']
    for solid in front_solids:
        header.append('{' + ','.join(str(float(n)) + 'f' for n in solid) + '},')
    header += ['};']
    for name, index in texture_ids.items():
        header.append(f'inline constexpr int Texture_{name} = {index};')
    for name, indices in animation_ids.items():
        header.append(f'inline constexpr int Frames_{name}[] = {{' + ','.join(str(index) for index in indices) + '};')
    for name, glyphs in fonts.items():
        header.append(f'inline constexpr Glyph Glyphs_{name}[] = {{')
        for glyph in glyphs:
            header.append('{' + ','.join(str(glyph.get(field, 0)) for field in ('x', 'y', 'w', 'h', 'offset', 'shift')) + '},')
        header.append('};')
    header += ['inline Draw draws[] = {']
    for d in front_draws:
        header.append('{' + str(d[1]) + ',' + ','.join(str(float(n))+'f' for n in d[2:10]) + ',' + str(d[10]) + '},')
    header += ['};', f'inline constexpr float roomWidth={float(front_width)}f, roomHeight={float(front_height)}f;']
    header += ['inline constexpr EntityData foyerEntities[] = {']
    for kind, tex, x, y, w, h, drop in foyer_entities:
        header.append('{EntityKind::' + kind + ',' + str(tex) + ',' + ','.join(str(float(n)) + 'f' for n in (x, y, w, h)) + ',EntityKind::' + drop + '},')
    header += ['};', 'inline constexpr SolidRect foyerSolids[] = {']
    for solid in foyer_solids:
        header.append('{' + ','.join(str(float(n)) + 'f' for n in solid) + '},')
    header += ['};', 'inline Draw foyerDraws[] = {']
    for d in foyer_draws:
        header.append('{' + str(d[1]) + ',' + ','.join(str(float(n))+'f' for n in d[2:10]) + ',' + str(d[10]) + '},')
    header += ['};', f'inline constexpr float foyerWidth={float(foyer_width)}f, foyerHeight={float(foyer_height)}f;']
    (OUT / 'scene.h').write_text('\n'.join(header), encoding='utf-8')
    for size in (44, 50, 150):
        icon(assets / f'Logo{size}.png', size)
    shutil.copyfile(ROOT / 'native' / 'AppxManifest.xml', OUT / 'package' / 'AppxManifest.xml')
    shutil.copyfile(ROOT / 'README.md', OUT / 'package' / 'UpstreamCredits.txt')
    report = {'room': 'entFrontGate + entFoyer', 'textures': len(textures), 'draws': len(front_draws) + len(foyer_draws), 'solids': len(front_solids) + len(foyer_solids), 'interactive_entities': len(front_entities) + len(foyer_entities), 'hidden_candle_items': len(front_hidden) + len(foyer_hidden), 'omitted': front_omitted + foyer_omitted, 'limitations': ['GML is reimplemented incrementally in the native runtime', 'Foyer enemy behavior is approximate; later rooms, saves, palettes and parallax are not implemented yet']}
    (OUT / 'import-report.json').write_text(json.dumps(report, indent=2), encoding='utf-8')
    print(json.dumps({k:v for k,v in report.items() if k != 'omitted'}))


if __name__ == '__main__':
    export()
