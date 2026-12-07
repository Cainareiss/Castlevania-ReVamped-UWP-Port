"""Read-only inventory of the installed GameMaker data.win container."""

import mmap
import bz2
import struct
import sys
from pathlib import Path


def main(path: Path) -> None:
    with path.open('rb') as stream:
        data = mmap.mmap(stream.fileno(), 0, access=mmap.ACCESS_READ)
        if data[:4] != b'FORM':
            raise ValueError('Not a GameMaker FORM container')
        print(f'FORM: {len(data):,} bytes')
        offset = 8
        chunks = []
        while offset + 8 <= len(data):
            name = bytes(data[offset:offset + 4]).decode('ascii', 'replace')
            size = struct.unpack_from('<I', data, offset + 4)[0]
            if offset + 8 + size > len(data):
                raise ValueError(f'Invalid chunk {name} at {offset}')
            chunks.append((name, offset + 8, size))
            offset += 8 + size
        for name, start, size in chunks:
            print(f'{name:4}  start={start:>10,}  bytes={size:>10,}')
            if name in ('TXTR', 'TPAG', 'AUDO', 'FONT'):
                print(f'      first 64 bytes: {data[start:start + 64].hex(" ")}')
            if name == 'TXTR':
                count = struct.unpack_from('<I', data, start)[0]
                blobs = []
                for i in range(count):
                    entry = struct.unpack_from('<I', data, start + 4 + i * 4)[0]
                    blob = struct.unpack_from('<I', data, entry + 24)[0]
                    blobs.append(blob)
                    print(f'      page {i}: entry={entry:,} data={data[entry:entry + 28].hex(" ")} blob={data[blob:blob + 32].hex(" ")}')
                for i, blob in enumerate(blobs):
                    try:
                        unpacked = bz2.decompress(data[blob + 12:(blobs[i + 1] if i + 1 < len(blobs) else start + size)])
                        print(f'      decompressed page {i}: {len(unpacked):,} bytes, head={unpacked[:24].hex(" ")}')
                    except (OSError, EOFError) as error:
                        print(f'      decompression page {i}: {error}')
        signature = b'\x89PNG\r\n\x1a\n'
        for name, start, size in chunks:
            hits = []
            pos = start
            while True:
                pos = data.find(signature, pos, start + size)
                if pos < 0:
                    break
                hits.append(pos)
                pos += len(signature)
            if hits:
                print(f'{name}: {len(hits)} embedded PNG signatures; first at {hits[:5]}')
        data.close()


if __name__ == '__main__':
    main(Path(sys.argv[1]))
