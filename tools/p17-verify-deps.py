"""Verify each extracted regular source file against its retained pinned archive."""
import hashlib
import json
from pathlib import Path, PurePosixPath
import tarfile

root = Path('D:/BRV-Dashboard/Repository/build-p17-deps')
records = json.loads((Path('D:/BRV-Dashboard/Repository/desktop/dependencies.lock.json')).read_text())
result = []
for record in records:
    source = Path(record['source'])
    archive = Path(record['archive'])
    with archive.open('rb') as stream:
        assert hashlib.file_digest(stream, 'sha256').hexdigest() == record['sha256']
    expected_files = set()
    with tarfile.open(archive) as package:
        members = package.getmembers()
        for member in members:
            if not member.isfile():
                continue
            relative = PurePosixPath(member.name).relative_to(f"{record['name']}-{record['commit']}")
            path = source.joinpath(*relative.parts)
            assert path.is_file() and not path.is_symlink(), str(path)
            expected_files.add(relative.as_posix())
            with package.extractfile(member) as expected, path.open('rb') as actual:
                assert hashlib.file_digest(expected, 'sha256').digest() == hashlib.file_digest(actual, 'sha256').digest(), str(path)
    actual_files = {path.relative_to(source).as_posix() for path in source.rglob('*') if path.is_file()}
    assert actual_files == expected_files
    entry = dict(name=record['name'], version=record['version'], commit=record['commit'],
                 archive_sha256=record['sha256'], verified_regular_files=len(expected_files),
                 omitted_aliases=record.get('omitted_android_aliases', {}), result='PASS')
    result.append(entry)
(Path('D:/BRV-Dashboard/Repository/build-desktop-p17-evidence/dependency-source-integrity.json')).write_text(json.dumps(result, indent=2) + '\n', encoding='utf-8')
print(json.dumps(result, indent=2))
print('SOURCE_INTEGRITY_PASS')
