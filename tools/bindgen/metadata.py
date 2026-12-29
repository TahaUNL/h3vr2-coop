"""Reads the game's own metadata: `global-metadata.dat` (version 39) and the registration tables in
`libil2cpp.so`. This is what the running game uses, so names, namespaces, generics, tokens, offsets
and sizes are exact. The dumps made by other tools are only used to check the result (verify.py).

Sizes of the records depend on how many types and generic containers there are (indices are stored in
one, two or four bytes); the code derives them from the table counts and checks them against the
section sizes, so a changed format fails loudly instead of giving nonsense.
"""
import struct

# Il2CppTypeEnum
VOID, BOOLEAN, CHAR, I1, U1, I2, U2, I4, U4, I8, U8, R4, R8, STRING, PTR, BYREF, VALUETYPE, CLASS, VAR, ARRAY, \
    GENERICINST, TYPEDBYREF = range(1, 0x17)
I, U = 0x18, 0x19
OBJECT, SZARRAY, MVAR = 0x1C, 0x1D, 0x1E

# TypeAttributes, FieldAttributes, MethodAttributes, ParamAttributes (ECMA-335)
TYPE_INTERFACE, TYPE_ABSTRACT, TYPE_SEALED, TYPE_EXPLICIT_LAYOUT = 0x20, 0x80, 0x100, 0x10
FIELD_STATIC, FIELD_LITERAL = 0x10, 0x40
METHOD_STATIC, METHOD_FINAL, METHOD_VIRTUAL, METHOD_NEWSLOT, METHOD_ABSTRACT = 0x10, 0x20, 0x40, 0x100, 0x400
PARAM_IN, PARAM_OUT = 1, 2

NONE = 0xFFFFFFFF
SECTIONS = ('stringLiteral stringLiteralData string events properties methods parameterDefaultValues fieldDefaultValues '
            'defaultValueData fieldMarshaledSizes parameters fields genericParameters genericParameterConstraints '
            'genericContainers nestedTypes interfaces vtableMethods interfaceOffsets typeDefinitions images assemblies '
            'fieldRefs referencedAssemblies attributeData attributeDataRange unresolvedTypes unresolvedRanges '
            'windowsRuntimeNames windowsRuntimeStrings exportedTypes').split()


class FormatError(Exception):
    pass


class Library:
    """`libil2cpp.so`, or another library, with its relative relocations applied."""

    def __init__(self, content):
        self.bytes = b = content
        phoff, phentsize, phnum = struct.unpack_from('<Q', b, 32)[0], *struct.unpack_from('<HH', b, 54)
        headers = [struct.unpack_from('<IIQQQQQQ', b, phoff + i * phentsize) for i in range(phnum)]
        self.load = [(va, off, filesz, memsz, flags) for t, flags, off, va, _, filesz, memsz, _ in headers if t == 1]
        writable = [s for s in self.load if s[4] & 2]
        self.base = min(s[0] for s in writable)
        self.data = bytearray(max(s[0] + s[3] for s in writable) - self.base)
        for va, off, filesz, _, _ in writable:
            self.data[va - self.base:va - self.base + filesz] = b[off:off + filesz]
        self._relocate(next(h for h in headers if h[0] == 2)[2])
        self._functions = None
        self.build_id = self._build_id([(h[2], h[5]) for h in headers if h[0] == 4])

    def _build_id(self, notes):
        for at, size in notes:
            end = at + size
            while at + 12 <= end:
                name, data, kind = struct.unpack_from('<3I', self.bytes, at)
                text = at + 12
                at = text + (name + 3 & ~3)
                if kind == 3 and self.bytes[text:text + name] == b'GNU\0':
                    return self.bytes[at:at + data].hex()
                at += data + 3 & ~3
        return ''

    def _relocate(self, dynamic):
        tags = {}
        while True:
            tag, value = struct.unpack_from('<qQ', self.bytes, dynamic)
            dynamic += 16
            if tag == 0:
                break
            tags.setdefault(tag, value)
        if 7 not in tags:  # no table of them: in the packed form (RELR) the addresses stand in their places already
            return
        rela, size = self.offset(tags[7]), tags[8]
        for where, info, addend in struct.iter_unpack('<QQq', self.bytes[rela:rela + size]):
            if info == 1027:  # R_AARCH64_RELATIVE
                struct.pack_into('<Q', self.data, where - self.base, addend & 0xFFFFFFFFFFFFFFFF)

    def offset(self, va):
        for start, off, filesz, _, _ in self.load:
            if start <= va < start + filesz:
                return off + va - start
        raise FormatError(f'address {va:#x} is not in the file')

    def unpack(self, fmt, va):
        if va >= self.base:
            return struct.unpack_from(fmt, self.data, va - self.base)
        return struct.unpack_from(fmt, self.bytes, self.offset(va))

    def u64(self, va):
        return self.unpack('<Q', va)[0]

    def array(self, va, count):
        return self.unpack(f'<{count}Q', va)

    def cstring(self, va):
        o = self.offset(va)
        return self.bytes[o:self.bytes.index(b'\0', o)].decode()

    def find_words(self, *words):
        """Addresses in the data where these 64-bit words follow each other (None matches anything)."""
        pattern, hits, at = struct.pack('<Q', words[0]), [], -1
        while (at := self.data.find(pattern, at + 1)) >= 0:
            if at % 8 == 0 and at + 8 * len(words) <= len(self.data):
                found = struct.unpack_from(f'<{len(words)}Q', self.data, at)
                if all(w is None or w == f for w, f in zip(words, found)):
                    hits.append(at + self.base)
        return hits


class Type:
    """A type as it is used in a signature. `kind` is the Il2CppTypeEnum value.

    definition   TypeDef          for CLASS, VALUETYPE and GENERICINST
    args         [Type]           for GENERICINST
    element      Type             for PTR, SZARRAY and ARRAY
    param        GenericParam     for VAR and MVAR
    """
    __slots__ = ('kind', 'byref', 'attrs', 'definition', 'args', 'element', 'rank', 'param', '_key')

    def __init__(self, kind, byref=False, attrs=0, definition=None, args=(), element=None, rank=0, param=None):
        self.kind, self.byref, self.attrs, self.definition = kind, byref, attrs, definition
        self.args, self.element, self.rank, self.param = tuple(args), element, rank, param
        self._key = None

    @property
    def key(self):
        """Equal for equal types; attributes (in, out, static) do not count."""
        if self._key is None:
            self._key = (self.kind, self.byref, self.definition.index if self.definition else -1,
                         tuple(a.key for a in self.args), self.element.key if self.element else None, self.rank,
                         (self.param.owner_is_method, self.param.number) if self.param else None)
        return self._key

    def without_byref(self):
        return Type(self.kind, False, self.attrs, self.definition, self.args, self.element, self.rank, self.param)

    def substitute(self, class_args, method_args=()):
        """The type with generic parameters replaced."""
        if self.kind == VAR and self.param.number < len(class_args):
            t = class_args[self.param.number]
        elif self.kind == MVAR and self.param.number < len(method_args):
            t = method_args[self.param.number]
        elif self.args or self.element:
            return Type(self.kind, self.byref, self.attrs, self.definition,
                        [a.substitute(class_args, method_args) for a in self.args],
                        self.element.substitute(class_args, method_args) if self.element else None, self.rank, self.param)
        else:
            return self
        return Type(t.kind, self.byref or t.byref, self.attrs, t.definition, t.args, t.element, t.rank, t.param)

    def parts(self):
        """This type and everything inside it."""
        yield self
        for a in self.args:
            yield from a.parts()
        if self.element:
            yield from self.element.parts()

    def has_generic_param(self):
        return any(p.kind in (VAR, MVAR) for p in self.parts())

    def is_value(self):
        if self.kind == GENERICINST:
            return self.definition.is_value
        return self.kind in (BOOLEAN, CHAR, I1, U1, I2, U2, I4, U4, I8, U8, R4, R8, I, U, VALUETYPE, PTR, TYPEDBYREF)

    def __str__(self):
        return csharp_name(self)


class GenericParam:
    __slots__ = ('name', 'number', 'flags', 'owner_is_method', 'constraint_indices', 'constraints', 'cpp')


class Field:
    __slots__ = ('name', 'type', 'token', 'index', 'offset', 'static', 'literal', 'default', 'thread_static')


class Param:
    __slots__ = ('name', 'type', 'token', 'index', 'default')


class Method:
    __slots__ = ('name', 'owner', 'ret', 'params', 'token', 'flags', 'iflags', 'slot', 'index', 'generic', 'address',
                 'attributes')

    @property
    def static(self):
        return bool(self.flags & METHOD_STATIC)

    @property
    def virtual(self):
        return bool(self.flags & METHOD_VIRTUAL)

    @property
    def abstract(self):
        return bool(self.flags & METHOD_ABSTRACT)

    def __str__(self):
        return f'{self.owner.full_name}.{self.name}({", ".join(str(p.type) for p in self.params)})'


class Property:
    __slots__ = ('name', 'getter', 'setter', 'token')


class Event:
    __slots__ = ('name', 'type', 'adder', 'remover', 'raiser', 'token')


class TypeDef:
    __slots__ = ('index', 'name', 'namespace', 'image', 'declaring', 'parent', 'flags', 'fields', 'methods', 'properties',
                 'events', 'nested', 'interfaces', 'generic', 'is_value', 'is_enum', 'is_byref_like', 'token', 'instance_size',
                 'static_size', 'packing', 'explicit_size', 'has_cctor', 'by_value_type', '_full')

    @property
    def is_interface(self):
        return bool(self.flags & TYPE_INTERFACE)

    @property
    def full_name(self):
        """Namespace.Outer+Inner, with the arity marks of generic types."""
        if self._full is None:
            if self.declaring:
                self._full = f'{self.declaring.full_name}+{self.name}'
            else:
                self._full = f'{self.namespace}.{self.name}' if self.namespace else self.name
        return self._full

    @property
    def root_namespace(self):
        return self.declaring.root_namespace if self.declaring else self.namespace

    @property
    def outermost(self):
        return self.declaring.outermost if self.declaring else self

    def enum_type(self):
        return next(f.type for f in self.fields if not f.static)

    def __str__(self):
        return self.full_name


PRIMITIVE = {VOID: 'Void', BOOLEAN: 'Boolean', CHAR: 'Char', I1: 'SByte', U1: 'Byte', I2: 'Int16', U2: 'UInt16', I4: 'Int32',
             U4: 'UInt32', I8: 'Int64', U8: 'UInt64', R4: 'Single', R8: 'Double', STRING: 'String', I: 'IntPtr', U: 'UIntPtr',
             OBJECT: 'Object', TYPEDBYREF: 'TypedReference'}


def csharp_name(t, full=False):
    """Readable name of a type: `List<Sosig>`, `Vector3 ByRef`. With `full`, namespaces are included."""
    if t.kind in PRIMITIVE:
        name = ('System.' if full else '') + PRIMITIVE[t.kind]
    elif t.kind in (CLASS, VALUETYPE):
        name = t.definition.full_name if full else short_name(t.definition)
    elif t.kind == GENERICINST:
        base = t.definition.full_name if full else short_name(t.definition)
        name = f'{base}<{", ".join(csharp_name(a, full) for a in t.args)}>'
    elif t.kind == PTR:
        name = csharp_name(t.element, full) + '*'
    elif t.kind == SZARRAY:
        name = csharp_name(t.element, full) + '[]'
    elif t.kind == ARRAY:
        name = csharp_name(t.element, full) + '[' + ',' * (t.rank - 1) + ']'
    elif t.kind in (VAR, MVAR):
        name = t.param.name
    else:
        name = f'?{t.kind:#x}'
    return name + (' ByRef' if t.byref else '')


def short_name(d):
    return f'{short_name(d.declaring)}+{d.name}' if d.declaring else d.name


class Metadata:
    def __init__(self, metadata_path, library_path):
        self.bytes = open(metadata_path, 'rb').read()
        self.library = Library(open(library_path, 'rb').read())
        magic, self.version = struct.unpack_from('<2I', self.bytes)
        if magic != 0xFAB11BAF:
            raise FormatError('not a global-metadata.dat')
        if self.version != 39:
            raise FormatError(f'metadata version {self.version}; this reader knows version 39')
        self.sections = {n: struct.unpack_from('<3I', self.bytes, 8 + 12 * i) for i, n in enumerate(SECTIONS)}
        type_index = 'B' if self._count('typeDefinitions') <= 0xFF else 'H' if self._count('typeDefinitions') <= 0xFFFF else 'I'
        container = 'B' if self._count('genericContainers') <= 0xFF else 'H' if self._count('genericContainers') <= 0xFFFF else 'I'
        self._none = {'B': 0xFF, 'H': 0xFFFF, 'I': NONE}
        self._container_none, self._type_none = self._none[container], self._none[type_index]
        self._type_cache = {}
        self._registration()
        self._read(type_index, container)

    # ---- raw tables
    def _count(self, section):
        return self.sections[section][2]

    def _rows(self, section, fmt):
        offset, size, count = self.sections[section]
        fmt = '<' + fmt
        if count and size != count * struct.calcsize(fmt):
            raise FormatError(f'{section}: {size / count} bytes per record, expected {struct.calcsize(fmt)} ({fmt})')
        return list(struct.iter_unpack(fmt, self.bytes[offset:offset + size]))

    def string(self, index):
        start = self.sections['string'][0] + index
        return self.bytes[start:self.bytes.index(b'\0', start)].decode()

    # ---- libil2cpp.so
    def _registration(self):
        lib, types = self.library, self._count('typeDefinitions')
        hits = [h for h in lib.find_words(types, None, types, None) if lib.u64(h + 8) and lib.u64(h + 24)]
        if len(hits) != 1:
            raise FormatError(f'metadata registration not found ({len(hits)} candidates)')
        at = hits[0]
        words = lib.array(at - 80, 14)
        (self.generic_class_count, self.generic_classes, self.generic_inst_count, self.generic_insts, self.generic_method_count,
         self.generic_method_table, self.type_count, types_at, self.method_spec_count, self.method_specs) = words[:10]
        self.type_pointers = lib.array(types_at, self.type_count)
        self.field_offsets = lib.array(words[11], types)
        self.type_sizes = lib.array(words[13], types)
        images = self._count('images')
        for hit in lib.find_words(images, None):
            table = lib.u64(hit + 8)
            if table < lib.base or table + 8 * images > lib.base + len(lib.data):
                continue
            modules = lib.array(table, images)
            if all(m >= lib.base for m in modules):
                try:
                    self.modules = {lib.cstring(lib.u64(m)): lib.array(m, 3) for m in modules}
                except (FormatError, UnicodeDecodeError, struct.error):
                    continue
                self.code_registration = hit - 15 * 8
                break
        else:
            raise FormatError('code registration not found')

    def type_at(self, va):
        """Decodes the Il2CppType at an address of the library."""
        t = self._type_cache.get(va)
        if t is None:
            data, bits = self.library.unpack('<QI', va)
            kind, attrs, byref = (bits >> 16) & 0xFF, bits & 0xFFFF, bool(bits & 0x20000000)
            if kind in (CLASS, VALUETYPE):
                t = Type(kind, byref, attrs, definition=self.types[data])
            elif kind in (PTR, SZARRAY):
                t = Type(kind, byref, attrs, element=self.type_at(data))
            elif kind == ARRAY:
                element, rank = self.library.unpack('<QB', data)
                t = Type(kind, byref, attrs, element=self.type_at(element), rank=rank)
            elif kind == GENERICINST:
                definition, inst = self.library.unpack('<QQ', data)
                t = Type(kind, byref, attrs, definition=self.type_at(definition).definition, args=self.inst_at(inst))
            elif kind in (VAR, MVAR):
                t = Type(kind, byref, attrs, param=self.generic_params[data])
            elif kind in PRIMITIVE:
                t = Type(kind, byref, attrs)
            else:
                raise FormatError(f'type kind {kind:#x} at {va:#x}')
            self._type_cache[va] = t
        return t

    def inst_at(self, va):
        count, args = self.library.unpack('<QQ', va)
        return [self.type_at(a) for a in self.library.array(args, count & 0xFFFFFFFF)]

    def type(self, index):
        return self.type_at(self.type_pointers[index])

    # ---- the model
    def _read(self, ti, ci):
        rows = self._rows('typeDefinitions', 'IIIII' + ci + 'IIIIIIIII' + 'HHHHHHHH' + 'II')
        method_rows = self._rows('methods', 'I' + ti + 'III' + ci + 'IHHHH')
        param_rows = self._rows('parameters', 'III')
        field_rows = self._rows('fields', 'III')
        container_rows = self._rows('genericContainers', 'IIII')
        property_rows, event_rows = self._rows('properties', 'IIIII'), self._rows('events', 'IIIIII')
        nested_rows, interface_rows = self._rows('nestedTypes', 'I'), self._rows('interfaces', 'I')
        self.types = [TypeDef() for _ in rows]
        self.generic_params = []
        for owner, name, start, count, number, flags in self._rows('genericParameters', ci + 'IHHHH'):
            g = GenericParam()
            g.name, g.number, g.flags = self.string(name), number, flags
            g.owner_is_method = bool(container_rows[owner][2])
            g.constraint_indices = (start, count)
            self.generic_params.append(g)
        constraints = self._rows('genericParameterConstraints', 'I')

        def generic(container):
            if container == self._container_none:
                return ()
            _, count, _, start = container_rows[container]
            return tuple(self.generic_params[start:start + count])

        for d, r in zip(self.types, rows):
            bits = r[23]
            d.index, d.name, d.namespace, d.flags, d.token = 0, self.string(r[0]), self.string(r[1]), r[6], r[24]
            d.is_value, d.is_enum = bool(bits & 1), bool(bits & 2)
            d.has_cctor = bool(bits & 8)
            d.packing, d.explicit_size = (bits >> 6) & 0xF, not bits >> 11 & 1
            d.is_byref_like = bool(bits >> 16 & 1)
            d.generic, d._full, d.image, d.declaring = generic(r[5]), None, None, None
        for i, d in enumerate(self.types):
            d.index = i
        self.images = []
        for r in self._rows('images', 'II' + ti + 'I' + ti + 'IIIII'):
            name, start, count = self.string(r[0]), r[2], r[3]
            self.images.append(name)
            for d in self.types[start:start + count]:
                d.image = name

        parameter_defaults = {r[0]: (r[1], r[2]) for r in self._rows('parameterDefaultValues', 'III')}
        field_defaults = {r[0]: (r[1], r[2]) for r in self._rows('fieldDefaultValues', 'III')}
        self.methods = []
        for i, r in enumerate(method_rows):
            m = Method()
            m.name, m.owner, m.ret, m.generic = self.string(r[0]), self.types[r[1]], self.type(r[2]), generic(r[5])
            m.token, m.flags, m.iflags, m.slot, m.index = r[6], r[7], r[8], r[9], i
            m.params, m.address, m.attributes = [], 0, None
            for k in range(r[4], r[4] + r[10]) if r[10] else ():
                p = Param()
                p.name, p.token, p.type, p.index = self.string(param_rows[k][0]), param_rows[k][1], self.type(param_rows[k][2]), k
                p.default = parameter_defaults.get(k)
                m.params.append(p)
            self.methods.append(m)

        for d, r in zip(self.types, rows):
            i = d.index
            d.by_value_type = self.type(r[2])
            d.parent = self.type(r[4]) if r[4] != NONE else None
            method_count, property_count, field_count, event_count, nested_count, _, interface_count, _ = r[15:23]
            d.methods = self.methods[r[8]:r[8] + method_count] if method_count else []
            d.nested = [self.types[n[0]] for n in nested_rows[r[11]:r[11] + nested_count]] if nested_count else []
            for n in d.nested:
                n.declaring = d
            d.interfaces = [self.type(n[0]) for n in interface_rows[r[12]:r[12] + interface_count]] if interface_count else []
            size = self.library.unpack('<IiII', self.type_sizes[i]) if self.type_sizes[i] else (0, 0, 0, 0)
            d.instance_size, d.static_size = size[0], size[2]
            offsets = self.library.unpack(f'<{field_count}i', self.field_offsets[i]) if field_count and self.field_offsets[i] else None
            d.fields = []
            for k in range(field_count):
                name, type_index, token = field_rows[r[7] + k]
                f = Field()
                f.name, f.type, f.token, f.index = self.string(name), self.type(type_index), token, r[7] + k
                f.static, f.literal = bool(f.type.attrs & FIELD_STATIC), bool(f.type.attrs & FIELD_LITERAL)
                f.offset = offsets[k] if offsets else None
                f.thread_static = bool(f.static and not f.literal and offsets and offsets[k] < 0)
                f.default = field_defaults.get(r[7] + k)
                d.fields.append(f)
            d.properties, d.events = [], []
            for name, getter, setter, _, token in property_rows[r[10]:r[10] + property_count] if property_count else ():
                p = Property()
                p.name, p.token = self.string(name), token
                p.getter = d.methods[getter] if getter != NONE else None
                p.setter = d.methods[setter] if setter != NONE else None
                d.properties.append(p)
            for name, type_index, adder, remover, raiser, token in event_rows[r[9]:r[9] + event_count] if event_count else ():
                e = Event()
                e.name, e.type, e.token = self.string(name), self.type(type_index), token
                e.adder = d.methods[adder] if adder != NONE else None
                e.remover = d.methods[remover] if remover != NONE else None
                e.raiser = d.methods[raiser] if raiser != NONE else None
                d.events.append(e)
        for g in self.generic_params:
            start, count = g.constraint_indices
            g.constraints = [self.type(constraints[k][0]) for k in range(start, start + count)] if count else []

        by_image = {}
        for m in self.methods:
            by_image.setdefault(m.owner.image, []).append(m)
        for image, methods in by_image.items():
            _, count, pointers = self.modules[image]
            pointers = self.library.array(pointers, count & 0xFFFFFFFF) if count & 0xFFFFFFFF else ()
            for m in methods:
                rid = m.token & 0xFFFFFF
                m.address = pointers[rid - 1] if rid - 1 < len(pointers) else 0

    def default_value(self, default):
        """The constant behind a literal field or an optional parameter; None when there is no value."""
        type_index, data = default
        t = self.type(type_index)
        if data == NONE:
            return None
        at = self.sections['defaultValueData'][0] + data
        kind = t.definition.enum_type().kind if t.kind == VALUETYPE and t.definition.is_enum else t.kind
        fixed = {BOOLEAN: '<?', I1: '<b', U1: '<B', CHAR: '<H', I2: '<h', U2: '<H', I8: '<q', U8: '<Q', R4: '<f', R8: '<d'}
        if kind in fixed:
            return struct.unpack_from(fixed[kind], self.bytes, at)[0]
        if kind in (I4, U4):
            value = self._compressed(at)[0]
            if kind == U4:
                return value
            if value == 0xFFFFFFFF:
                return -0x80000000
            return -((value >> 1) + 1) if value & 1 else value >> 1
        if kind == STRING:
            length, at = self._compressed(at)
            if length == 0xFFFFFFFF or length == 1 and False:
                return None
            return self.bytes[at:at + (length >> 1)].decode('utf-8', 'replace') if not length & 1 else None
        return None

    def _compressed(self, at):
        first = self.bytes[at]
        if first & 0x80 == 0:
            return first, at + 1
        if first & 0xC0 == 0x80:
            return (first & 0x3F) << 8 | self.bytes[at + 1], at + 2
        if first & 0xE0 == 0xC0:
            return (first & 0x1F) << 24 | int.from_bytes(self.bytes[at + 1:at + 4], 'big'), at + 4
        if first == 0xF0:
            return struct.unpack_from('<I', self.bytes, at + 1)[0], at + 5
        if first == 0xFE:
            return 0xFFFFFFFE, at + 1
        if first == 0xFF:
            return 0xFFFFFFFF, at + 1
        raise FormatError('bad compressed integer')
