import argparse
import hashlib
import io
import stat
import zipfile
from pathlib import Path


ROOT = Path(__file__).resolve().parents[2]
RUNTIME_FILES = ('KevqDMA.exe', 'vmm.dll', 'leechcore.dll', 'FTD3XX.dll', 'FTD3XXWU.dll')
NOTICES = {
    'LICENSE': 'LICENSE',
    'licenses/imgui.txt': 'src/vendor/imgui/LICENSE.txt',
    'licenses/nlohmann-json.txt': 'src/vendor/json/LICENSE.MIT',
    'licenses/libssh2.txt': 'src/vendor/libssh2/COPYING',
    'licenses/qrcodegen.txt': 'src/vendor/qrcodegen/LICENSE.txt',
    'licenses/bootstrap-icons.txt': 'src/assets/fonts/bootstrap-icons.LICENSE',
    'licenses/lucide-menu.txt': 'src/assets/fonts/lucide-menu.LICENSE',
    'licenses/memprocfs.txt': 'src/vendor/DMALibrary/LICENSE.MemProcFS.txt',
    'licenses/dma-bundle.txt': 'src/vendor/DMALibrary/LICENSE.bundle.txt',
}
MAX_MEMBER = 128 * 1024 * 1024
MAX_TOTAL = 256 * 1024 * 1024


def files_to_package(stage):
    return {**{name: stage / name for name in RUNTIME_FILES},
            **{name: ROOT / path for name, path in NOTICES.items()}}


def file_metadata(files):
    metadata = {}
    for name, path in files.items():
        if not path.is_file() or path.is_symlink():
            raise ValueError(f'Missing or linked release input: {name}')
        size = path.stat().st_size
        if not 0 < size <= MAX_MEMBER:
            raise ValueError(f'Invalid release input size: {name}')
        with path.open('rb') as stream:
            metadata[name] = (size, hashlib.file_digest(stream, 'sha256').digest())
    if sum(size for size, _ in metadata.values()) > MAX_TOTAL:
        raise ValueError('Release exceeds size budget')
    return metadata


def verify(archive, expected):
    with zipfile.ZipFile(archive) as source:
        entries = source.infolist()
        names = [entry.orig_filename for entry in entries]
        if len(names) != len(expected) or set(names) != set(expected):
            raise ValueError('Archive does not exactly match the release allowlist')
        for entry in entries:
            name = entry.orig_filename
            size, digest = expected[name]
            kind = stat.S_IFMT(entry.external_attr >> 16) if entry.create_system == 3 else 0
            if entry.is_dir() or entry.flag_bits & 1 or kind not in (0, stat.S_IFREG):
                raise ValueError(f'Unsupported archive entry: {name}')
            if entry.file_size != size or entry.compress_type not in (zipfile.ZIP_STORED, zipfile.ZIP_DEFLATED):
                raise ValueError(f'Invalid archive member size or method: {name}')
            with source.open(entry) as stream:
                if hashlib.file_digest(stream, 'sha256').digest() != digest:
                    raise ValueError(f'Archive member differs from the clean build: {name}')


def smoke(files, expected):
    def make_archive(extra=None, changed=False):
        buffer = io.BytesIO()
        with zipfile.ZipFile(buffer, 'w', compression=zipfile.ZIP_STORED) as target:
            for name, path in files.items():
                if changed and name == 'KevqDMA.exe':
                    payload = bytearray(path.read_bytes())
                    payload[0] ^= 1
                    target.writestr(name, payload)
                else:
                    target.write(path, name)
            if extra is not None:
                target.writestr(extra, b'diagnostic fixture')
        return buffer

    verify(make_archive(), expected)
    for entry in ('data/config/Profile.json', 'KevqDMA.pdb', 'old-crash.dmp', '../unsafe.txt', 'kevqdma.exe'):
        try:
            verify(make_archive(extra=entry), expected)
        except ValueError:
            continue
        raise ValueError('Archive accepted a disallowed member')
    try:
        verify(make_archive(changed=True), expected)
    except ValueError:
        return
    raise ValueError('Archive accepted a modified build')


def main():
    parser = argparse.ArgumentParser(description='Check a release without extracting or publishing it.')
    parser.add_argument('--stage', type=Path, default=ROOT / 'x64/Release')
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument('--archive', type=Path)
    mode.add_argument('--smoke', action='store_true')
    args = parser.parse_args()
    try:
        files = files_to_package(args.stage)
        expected = file_metadata(files)
        if args.smoke:
            smoke(files, expected)
        else:
            verify(args.archive, expected)
        print(f'Release archive allowlist passed: {len(expected)} members; SHA-256 verified')
    except (OSError, ValueError, zipfile.BadZipFile, RuntimeError) as error:
        parser.exit(1, f'Release archive check failed: {error}\n')


if __name__ == '__main__':
    main()
