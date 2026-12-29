"""What the machine code of a method allows: its size from the unwind table of libil2cpp.so, how many
methods share it, and whether a hook can move its first instructions. The rules are those of
src/il2/hook_arm64.cpp, applied at build time so that a hopeless hook does not even compile;
lab/il2 compares the two for every method of the game."""
import bisect
import collections
import struct

PATCH = 20  # bytes a hook overwrites at most


class Machine:
    def __init__(self, md):
        self.library = md.library
        self.uses = collections.Counter(m.address for m in md.methods if m.address)
        self._functions()

    def _functions(self):
        lib = self.library
        phoff, phentsize, phnum = struct.unpack_from('<Q', lib.bytes, 32)[0], *struct.unpack_from('<HH', lib.bytes, 54)
        head = next(va for i in range(phnum) for t, _, _, va in [struct.unpack_from('<IIQQ', lib.bytes, phoff + i * phentsize)] if t == 0x6474E550)
        at = lib.offset(head)
        if lib.bytes[at + 2:at + 4] != b'\x03\x3b':
            raise ValueError('unwind table header in another encoding')
        count = struct.unpack_from('<I', lib.bytes, at + 8)[0]
        pairs = struct.unpack_from(f'<{2 * count}i', lib.bytes, at + 12)
        self.head, self.starts, self.records = head, [head + s for s in pairs[::2]], pairs[1::2]

    def size(self, address):
        """Bytes of the function that starts here; 0 when none is known to start here."""
        i = bisect.bisect_right(self.starts, address) - 1
        if i < 0 or self.starts[i] != address:
            return 0
        return struct.unpack_from('<I', self.library.bytes, self.library.offset(self.head + self.records[i]) + 12)[0]

    def hookable(self, method):
        """Name of the il2::Hookable value."""
        if method.owner.generic or method.generic:
            return 'Generic'
        if not method.address:
            return 'NoCode'
        size = self.size(method.address)
        if size < PATCH:
            return 'TooShort'
        if self.uses[method.address] > 1:
            return 'Shared'
        code = struct.unpack_from(f'<{size // 4}I', self.library.bytes, self.library.offset(method.address))
        for i, w in enumerate(code[:PATCH // 4]):
            kind, _ = branch(w)
            if kind == 'calls' or kind == 'ends' and i + 1 < PATCH // 4 or registers(w) & {16, 17} or w & 0x3B000000 == 0x18000000:
                return 'BadStart'
        for i, w in enumerate(code):
            _, distance = branch(w)
            if distance and 0 <= i * 4 + distance < PATCH:
                return 'BadStart'
        return 'Yes'


def signed(value, bits):
    return value - (1 << bits) if value >> (bits - 1) & 1 else value


def branch(w):
    """(kind, distance in bytes): kind is None, 'conditional', 'ends' or 'calls'."""
    if w & 0xFC000000 == 0x14000000:
        return 'ends', signed(w & 0x3FFFFFF, 26) * 4
    if w & 0xFC000000 == 0x94000000 or w & 0xFFFFFC1F == 0xD63F0000:
        return 'calls', 0
    if w & 0xFFFFFC1F in (0xD61F0000, 0xD65F0000) or w & 0xFFE0001F == 0xD4200000 or w < 0x10000:
        return 'ends', 0
    if w & 0xFF000010 == 0x54000000 or w & 0x7E000000 == 0x34000000:
        return 'conditional', signed(w >> 5 & 0x7FFFF, 19) * 4
    if w & 0x7E000000 == 0x36000000:
        return 'conditional', signed(w >> 5 & 0x3FFF, 14) * 4
    return None, 0


def registers(w):
    """Numbers of the general registers an instruction names. The way back from the moved instructions goes
    through x17, so they must not have put anything in there."""
    d, n, m, a = w & 31, w >> 5 & 31, w >> 16 & 31, w >> 10 & 31
    group, vector = w >> 25 & 15, w >> 26 & 1
    if group in (8, 9):  # with an immediate
        kind = w >> 23 & 7
        return {d} if kind in (0, 1, 5) else {d, n, m} if kind == 7 else {d, n}
    if group in (10, 11):  # branches and system
        if w & 0x7C000000 == 0x34000000 or w & 0xFFD00000 == 0xD5100000:  # cbz, tbz; mrs, msr
            return {d}
        return {n} if w & 0xFE000000 == 0xD6000000 else set()
    if group & 5 == 4:  # loads and stores
        kind, data = w >> 28 & 3, set() if vector else {d}
        if kind == 1:  # from an address in the code
            return data
        if kind == 2:  # pairs
            return {n} | (set() if vector else {d, a})
        if kind == 3:
            return data | {n} | ({m} if w & 0x01200C00 == 0x00200800 else set())
        return {n, m} if vector else {d, n, m, a}
    if group & 7 == 5:  # with registers
        if w >> 21 & 0xFF == 0xD2:  # ccmp, ccmn
            return {n} if w & 0x800 else {n, m}
        if w >> 21 & 0x3FF == 0x2D6:  # one source
            return {d, n}
        return {d, n, m, a} if w >> 24 & 31 == 27 else {d, n, m}
    if w & 0x5F20FC00 == 0x1E200000 or w & 0x5F200000 == 0x1E000000:  # between float and general registers
        return {n} if w >> 16 & 7 in (2, 3, 7) else {d}
    if w & 0x9FE08400 == 0x0E000400:  # vector elements from and to general registers
        return {1: {n}, 3: {n}, 5: {d}, 7: {d}}.get(w >> 11 & 15, set())
    return set()
