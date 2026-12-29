"""What this project never touches in the game: its platform layer and a few of its members. The generator leaves them out
of the headers, and no hook may be put on them. Which ones they are stands in a private list, ../local/re/off-limits.json,
which is not part of this repository. Without it nothing is left out, and the generator says so.

    python tools/bindgen/off_limits.py <files or folders>    is anything of the list named in them?

Of a git repository it takes the files that git would publish. ZIP files are opened, and a finished library of the mod is
also asked what it refers to in the game. The list, in JSON:

    assemblies      names of files; nothing of them is generated
    words           in the name of a type or a member of the game's own assemblies, in capitals or not
    members         "Class.member" in these assemblies
    no_hooks_in     how the names of the assemblies begin in which nothing may be hooked
    not_in_public   regular expressions: what nothing that is published may say, in capitals or not
"""
import argparse
import io
import json
import os
import re
import struct
import subprocess
import sys
import zipfile

import metadata

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
LIST = 'off-limits.json'
MADE = {'build', 'dist', 'gen', 'target', '__pycache__'}  # folders with what the tools make


class OffLimits:
    """The list; empty when there is none."""

    def __init__(self, path):
        data = {}
        if os.path.exists(path):
            with open(path, encoding='utf-8') as f:
                data = json.load(f)
        self.known = bool(data)
        self.assemblies = frozenset(data.get('assemblies', ()))
        self.members = frozenset(data.get('members', ()))
        self._words = self._any(map(re.escape, data.get('words', ())))
        self._no_hooks_in = tuple(data.get('no_hooks_in', ()))
        self._not_in_public = self._any(data.get('not_in_public', ()))

    @staticmethod
    def _any(expressions):
        return re.compile('|'.join(f'(?:{e})' for e in expressions) or '(?!)', re.I)

    def word_in(self, name):
        return bool(self._words.search(name))

    def has(self, owner, member):
        """A member of a class of the game's own assemblies."""
        return self.word_in(member) or f'{owner}.{member}' in self.members

    def for_the_mod(self, model):
        """gen/off_limits.inc: what src/il2/hook.cpp refuses to hook, as hashes."""
        names = {i for i in model.md.images if i.startswith(self._no_hooks_in)}
        for d in model.md.types:
            if d.image in model.game_images:
                names |= {f'{model.class_path(d)[2]}.{m.name}' for m in d.methods if self.has(d.name, m.name)}
        return ''.join(f'0x{h:016x},\n' for h in sorted(hash64(n.encode()) for n in names))

    def named_in(self, data):
        """Places in a file that name something of the list: (line or byte, text)."""
        if b'\0' not in data:
            text = data.decode('utf-8', 'replace')
            return [(f'line {text.count(chr(10), 0, m.start()) + 1}', m[0]) for m in self._not_in_public.finditer(text)]
        texts = [(0, 1, data), (0, 2, data[::2]), (1, 2, data[1::2])]  # the last two: two bytes for each letter
        return [(f'byte {first + step * m.start()}', m[0]) for first, step, part in texts for m in self._not_in_public.finditer(part.decode('latin-1'))]

    def used_by(self, library):
        """What a finished library of the mod refers to although it is on the list."""
        for image, owner, member in references(library):
            if image in self.assemblies or self.word_in(owner) or self.has(owner.split('/')[-1], member):
                yield f'{image} {owner} {member}'


def references(library):
    """What a library of ours refers to in the game: (assembly, class, member or ''). It goes through the slots of
    src/il2/bind.hpp where the linker has collected them, as src/il2/symbols.cpp does when the mod starts."""
    data = library.bytes
    table = struct.unpack_from('<Q', data, 40)[0]
    size, count, names = struct.unpack_from('<3H', data, 58)
    rows = [struct.unpack_from('<IIQQQQ', data, table + i * size) for i in range(count)]
    sections = {}
    for name, _, _, address, _, length in rows:
        at = rows[names][4] + name
        sections[data[at:data.index(b'\0', at)].decode()] = address, address + length

    def slots(section, size):
        at, end = sections.get(section, (0, 0))
        while at < end:
            first = library.u64(at)  # never zero in a slot; between them can be gaps
            if first:
                yield at
            at += size if first else 8

    def owner(at):
        while library.unpack('<B', at)[0] != 1:  # not a class with a name: go to the generic type, or to what the array is made of
            at = library.u64(at + 32)
        return library.cstring(library.u64(at + 8)), library.cstring(library.u64(at + 24))

    for section, size in (('il2_classes', 64), ('il2_constants', 72)):
        for at in slots(section, size):
            yield *owner(at), ''
    for section, size in (('il2_methods', 88), ('il2_fields', 56)):
        for at in slots(section, size):
            yield *owner(library.u64(at)), library.cstring(library.u64(at + 8))


def hash64(data):
    """XXH64, the same as coop::hash64 (src/base/hash.cpp)."""
    p1, p2, p3, p4, p5 = 0x9E3779B185EBCA87, 0xC2B2AE3D27D4EB4F, 0x165667B19E3779F9, 0x85EBCA77C2B2AE63, 0x27D4EB2F165667C5
    ones = (1 << 64) - 1

    def turned(v, by):
        v &= ones
        return (v << by | v >> (64 - by)) & ones

    def stir(lane, word):
        return turned(lane + word * p2, 31) * p1 & ones

    at, h, lanes = 0, p5, [p1 + p2, p2, 0, -p1]
    while len(data) - at >= 32:
        lanes = [stir(lane, word) for lane, word in zip(lanes, struct.unpack_from('<4Q', data, at))]
        at += 32
    if at:
        h = sum(turned(lane, by) for lane, by in zip(lanes, (1, 7, 12, 18))) & ones
        for lane in lanes:
            h = ((h ^ stir(0, lane)) * p1 + p4) & ones
    h = (h + len(data)) & ones
    while len(data) - at >= 8:
        h = (turned(h ^ stir(0, struct.unpack_from('<Q', data, at)[0]), 27) * p1 + p4) & ones
        at += 8
    if len(data) - at >= 4:
        h = (turned(h ^ (struct.unpack_from('<I', data, at)[0] * p1 & ones), 23) * p2 + p3) & ones
        at += 4
    for byte in data[at:]:
        h = turned(h ^ (byte * p5 & ones), 11) * p1 & ones
    h = (h ^ (h >> 33)) * p2 & ones
    h = (h ^ (h >> 29)) * p3 & ones
    return h ^ (h >> 32)


# If the two did not agree, the mod would refuse nothing and say nothing. The first one stands in src/il2/hook.cpp as well.
assert hash64(b'Nobody.MayHookThis') == 0x7232a3b56c3b92ea
assert hash64(b'The quick brown fox jumps over the lazy dog') == 0x0b242d361fda71bc


def files_in(folder):
    if os.path.exists(os.path.join(folder, '.git')):
        listed = subprocess.run(['git', '-C', folder, 'ls-files', '-co', '--exclude-standard', '-z'], capture_output=True, check=True).stdout
        yield from filter(os.path.isfile, (os.path.join(folder, n) for n in listed.decode().split('\0')))
        return
    for top, folders, names in os.walk(folder):
        folders[:] = [f for f in folders if f not in MADE]
        yield from (os.path.join(top, n) for n in names)


def look_at(limits, name, data):
    """Everything in one file, and in those that are packed in it."""
    yield from (f'{name}, {where}: {text}' for where, text in limits.named_in(data))
    if data.startswith(b'\x7fELF') and b'\0il2_methods\0' in data:
        yield from (f'{name} uses {what}' for what in limits.used_by(metadata.Library(data)))
    if data.startswith(b'PK\3\4'):
        with zipfile.ZipFile(io.BytesIO(data)) as z:
            for n in z.namelist():
                yield from look_at(limits, f'{name}/{n}', z.read(n))


def main():
    sys.stdout.reconfigure(encoding='utf-8')
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--list', default=os.path.join(ROOT, '..', 'local', 're', LIST))
    parser.add_argument('where', nargs='+')
    options = parser.parse_args()
    limits = OffLimits(options.list)
    if not limits.known:
        print('there is no list of what is off limits, so nothing was looked for')
        return 0
    files = [f for w in options.where for f in (files_in(w) if os.path.isdir(w) else [w])]
    found = []
    for file in files:
        with open(file, 'rb') as f:
            found += look_at(limits, os.path.relpath(file, ROOT) if os.path.abspath(file).startswith(ROOT) else file, f.read())
        found += [f'{file}: its name' for _ in limits.named_in(os.path.basename(file).encode())]
    for line in found:
        print(' ', line)
    print(f'OFF LIMITS {"NAMED" if found else "OK"} | {len(files)} files, {len(found)} places')
    return 1 if found else 0


if __name__ == '__main__':
    sys.exit(main())
