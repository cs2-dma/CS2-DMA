import argparse
import os
import struct
import tempfile
import zlib
from pathlib import Path


def checksum(data):
    padded = data + bytes((-len(data)) % 4)
    return sum(struct.unpack(f'>{len(padded) // 4}I', padded)) & 0xFFFFFFFF


def convert(source, destination):
    maximum_bytes = 64 * 1024 * 1024
    if source.resolve() == destination.resolve() or (destination.exists() and source.samefile(destination)):
        raise ValueError('Source and destination must be different files')
    with source.open('rb') as stream:
        data = stream.read(maximum_bytes + 1)
    if len(data) < 44 or len(data) > maximum_bytes:
        raise ValueError('Invalid WOFF file size')
    signature, flavor, length, count, reserved, sfnt_size = struct.unpack_from('>4sIIHHI', data)
    if (signature != b'wOFF' or length != len(data) or reserved or not 1 <= count <= 4095 or
            44 + count * 20 > len(data) or not 12 + count * 16 <= sfnt_size <= maximum_bytes):
        raise ValueError('Invalid WOFF header')
    directory_end = 44 + count * 20
    records = []
    tags = set()
    ranges = []
    expected_size = 12 + count * 16
    for index in range(count):
        record = struct.unpack_from('>4sIIII', data, 44 + index * 20)
        tag, offset, compressed, original, _ = record
        if (tag in tags or offset % 4 or offset < directory_end or compressed == 0 or
                offset + compressed > len(data) or compressed > original or original > maximum_bytes):
            raise ValueError('Invalid WOFF table directory')
        tags.add(tag)
        ranges.append((offset, offset + compressed))
        expected_size += (original + 3) & ~3
        records.append(record)
    meta_offset, meta_size, meta_original, private_offset, private_size = struct.unpack_from('>IIIII', data, 24)
    for offset, size in ((meta_offset, meta_size), (private_offset, private_size)):
        if bool(offset) != bool(size) or (offset and (offset % 4 or offset < directory_end or offset + size > len(data))):
            raise ValueError('Invalid WOFF metadata range')
        if size:
            ranges.append((offset, offset + size))
    if bool(meta_offset) != bool(meta_original) or meta_original > maximum_bytes or expected_size != sfnt_size:
        raise ValueError('Invalid WOFF output size')
    ranges.sort()
    if any(left[1] > right[0] for left, right in zip(ranges, ranges[1:])):
        raise ValueError('Overlapping WOFF ranges')
    tables = []
    for tag, offset, compressed, original, expected in records:
        payload = data[offset:offset + compressed]
        if compressed != original:
            decoder = zlib.decompressobj()
            payload = decoder.decompress(payload, original + 1)
            if not decoder.eof or decoder.unused_data or decoder.unconsumed_tail:
                raise ValueError('Invalid compressed WOFF table')
        if len(payload) != original:
            raise ValueError('Invalid table size')
        if tag == b'head':
            if len(payload) < 54:
                raise ValueError('Invalid font header')
            payload = payload[:8] + bytes(4) + payload[12:]
        if checksum(payload) != expected:
            raise ValueError(f'Table checksum mismatch: {tag!r}')
        tables.append((tag, payload, expected))
    tables.sort()
    selector = count.bit_length() - 1
    search_range = 16 * (1 << selector)
    result = bytearray(struct.pack('>IHHHH', flavor, count, search_range, selector, 16 * count - search_range))
    offset = 12 + 16 * count
    head_offset = None
    for tag, payload, expected in tables:
        result.extend(struct.pack('>4sIII', tag, expected, offset, len(payload)))
        if tag == b'head':
            head_offset = offset
        offset += (len(payload) + 3) & ~3
    for _, payload, _ in tables:
        result.extend(payload)
        result.extend(bytes((-len(payload)) % 4))
    if len(result) != sfnt_size or head_offset is None:
        raise ValueError('Invalid SFNT layout')
    struct.pack_into('>I', result, head_offset + 8, (0xB1B0AFBA - checksum(result)) & 0xFFFFFFFF)
    if checksum(result) != 0xB1B0AFBA:
        raise ValueError('Invalid SFNT checksum')
    temporary = None
    try:
        with tempfile.NamedTemporaryFile(dir=destination.parent, prefix=destination.name + '.', suffix='.tmp', delete=False) as output:
            temporary = Path(output.name)
            output.write(result)
            output.flush()
            os.fsync(output.fileno())
        temporary.replace(destination)
        temporary = None
    finally:
        if temporary is not None:
            temporary.unlink(missing_ok=True)
    print(f'Validated icon font: {count} tables, {len(result)} bytes')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('source', type=Path)
    parser.add_argument('destination', type=Path)
    args = parser.parse_args()
    convert(args.source, args.destination)
