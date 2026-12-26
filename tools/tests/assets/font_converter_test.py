import importlib.util
import struct
import sys
import tempfile
import zlib
from pathlib import Path

sys.dont_write_bytecode = True
root = Path(__file__).resolve().parents[3]
spec = importlib.util.spec_from_file_location('font_converter', root / 'tools/assets/fonts/woff_to_ttf.py')
converter = importlib.util.module_from_spec(spec)
spec.loader.exec_module(converter)
font = (root / 'src/assets/fonts/bootstrap-icons.ttf').read_bytes()
flavor, count = struct.unpack_from('>IH', font)
records = []
original_tables = {}
offset = 44 + count * 20
payloads = bytearray()
sfnt_size = 12 + count * 16
for index in range(count):
    tag, expected, table_offset, length = struct.unpack_from('>4sIII', font, 12 + index * 16)
    payload = font[table_offset:table_offset + length]
    original_tables[tag] = payload
    compressed = zlib.compress(payload)
    if len(compressed) >= length:
        compressed = payload
    records.append(struct.pack('>4sIIII', tag, offset, len(compressed), length, expected))
    payloads.extend(compressed)
    payloads.extend(bytes((-len(compressed)) % 4))
    offset += (len(compressed) + 3) & ~3
    sfnt_size += (length + 3) & ~3
header = struct.pack('>4sIIHHIHHIIIII', b'wOFF', flavor, offset, count, 0, sfnt_size, 1, 0, 0, 0, 0, 0, 0)
woff = header + b''.join(records) + payloads
with tempfile.TemporaryDirectory(prefix='kevq-font-check-') as directory:
    folder = Path(directory).resolve()
    assert folder.parent == Path(tempfile.gettempdir()).resolve()
    source, output = folder / 'source.woff', folder / 'output.ttf'
    source.write_bytes(woff)
    converter.convert(source, output)
    restored = output.read_bytes()
    converter.convert(source, output)
    assert output.read_bytes() == restored
    assert converter.checksum(restored) == 0xB1B0AFBA
    for index in range(count):
        tag, _, table_offset, length = struct.unpack_from('>4sIII', restored, 12 + index * 16)
        payload = restored[table_offset:table_offset + length]
        original = original_tables[tag]
        if tag == b'head':
            payload = payload[:8] + bytes(4) + payload[12:]
            original = original[:8] + bytes(4) + original[12:]
        assert payload == original, tag
    duplicate = bytearray(woff)
    duplicate[64:68] = duplicate[44:48]
    overlap = bytearray(woff)
    overlap[68:72] = overlap[48:52]
    huge = bytearray(woff)
    struct.pack_into('>I', huge, 16, 0xffffffff)
    bad_checksum = bytearray(woff)
    bad_checksum[63] ^= 1
    for invalid in (woff[:12], woff[:50], duplicate, overlap, huge, bad_checksum):
        source.write_bytes(invalid)
        try:
            converter.convert(source, output)
        except (ValueError, zlib.error, struct.error):
            pass
        else:
            raise AssertionError('Invalid WOFF accepted')
        assert output.read_bytes() == restored
print('Real icon-font roundtrip, deterministic output and malformed-input guards passed')
