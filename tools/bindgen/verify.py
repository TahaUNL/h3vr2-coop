"""Compares what was generated with the dumps that other tools made of the same game: every method with its
address, C# signature and C signature (methods.tsv), every field offset and struct size (types.pkl)."""
import collections
import os
import pickle
import re

import metadata as M

NAMESPACES = re.compile(r'(?<![\w`>|])(?:[A-Za-z_]\w*\.)+(?=[\w<])')
C_PARAM = re.compile(r'^(?:struct )?(\w+) ?(\**) ?\w*$')
C_KINDS = {'bool': 1, 'uint16_t': 2, 'int8_t': 1, 'uint8_t': 1, 'int16_t': 2, 'int32_t': 4, 'uint32_t': 4, 'int64_t': 8, 'uint64_t': 8,
           'float': 'f4', 'double': 'f8', 'Il2CppChar': 2}
KINDS = {M.BOOLEAN: 1, M.CHAR: 2, M.I1: 1, M.U1: 1, M.I2: 2, M.U2: 2, M.I4: 4, M.U4: 4, M.I8: 8, M.U8: 8, M.R4: 'f4', M.R8: 'f8', M.I: 'pointer', M.U: 'pointer'}


def plain(text):
    """The dump is not consistent about `&` and blanks, and it writes List`1[T]+Enumerator[Int32]."""
    text = NAMESPACES.sub('', text).replace(' ByRef', '&').replace(' ', '')
    return re.sub(r'\[[\w,]+\](?=\+)', '', text)


def dump_name(t):
    """A type as the dump writes it, without namespaces."""
    if t.kind == M.GENERICINST:
        text = M.short_name(t.definition) + '[' + ', '.join(dump_name(a) for a in t.args) + ']'
    elif t.kind in (M.SZARRAY, M.PTR):
        text = dump_name(t.element) + ('[]' if t.kind == M.SZARRAY else '*')
    elif t.kind == M.ARRAY:
        text = dump_name(t.element) + '[' + ',' * (t.rank - 1) + ']'
    else:
        text = M.csharp_name(t.without_byref())
    return text + (' ByRef' if t.byref else '')


class Verify:
    def __init__(self, model, emitter, game, re_folder):
        self.model, self.emitter = model, emitter
        self.problems = collections.defaultdict(list)
        self.counts = collections.Counter()
        self.rows = collections.defaultdict(list)
        with open(os.path.join(game, 'index', 'methods.tsv'), encoding='utf-8') as f:
            for line in f:
                c = line.rstrip('\n').split('\t')
                if c[0].startswith('0x'):
                    self.rows[int(c[0], 16)].append(c[1:])
        with open(os.path.join(re_folder, 'types.pkl'), 'rb') as f:
            data = pickle.load(f)
        self.structs, self.enums = data['structs'], data['enums']
        self.c_names = {}  # TypeDef → name of its C struct, learned from the `this` parameters

    def run(self):
        for d in self.model.generated:
            if not d.is_enum:
                for x in self.emitter.members(d):
                    self.method(d, x.method)
        for d in self.model.generated:
            if not d.is_enum and not d.generic:
                self.layout(d)
        return not any(self.problems.values())

    def method(self, d, m):
        if not m.address:
            self.counts['methods without code (abstract, generic)'] += 1
            return
        group = '/'.join([d.image] + [p for p in d.outermost.namespace.split('.') if p] + [M.short_name(d)])
        name = M.short_name(d) if m.name == '.ctor' else m.name
        sign = '' if m.name == '.ctor' else dump_name(m.ret) + ' '
        wanted = plain(f'{sign}{name}({", ".join(dump_name(p.type) for p in m.params)})')
        rows = self.rows.get(m.address, ())
        same_class = [r for r in rows if r[0] == group]
        row = next((r for r in same_class if plain(r[1]) == wanted), None)
        if row is None:
            self.problems['method not in the dump'].append(f'{m} 0x{m.address:X}: dump has {[r[:2] for r in rows]}, wanted {wanted}')
            return
        self.counts['methods equal to the dump'] += 1
        self.c_signature(d, m, row[2])

    def c_signature(self, d, m, text):
        params = split_params(text[text.index('(') + 1:text.rindex(')')])[:-1]  # the last one is the MethodInfo
        types = ([None] if not m.static else []) + [p.type for p in m.params]
        if len(params) != len(types):
            self.problems['other number of C parameters'].append(f'{m}: {text}')
            return
        for c, t in zip(params, types):
            found = C_PARAM.match(c)
            if not found:
                self.counts['C parameters not readable'] += 1
                continue
            name, stars = found[1], bool(found[2])
            if t is None:
                if stars:
                    self.c_names.setdefault(d, name)
                continue
            kind = 'pointer' if stars else C_KINDS.get(name) or (self.enums[name][0] if name in self.enums else 'struct')
            if kind != self.kind(t):
                self.problems['C parameter of another kind'].append(f'{m}: {c} is {kind}, here {self.kind(t)}')
            self.counts['C parameters equal'] += 1

    def kind(self, t):
        if t.byref or not t.is_value() or t.kind == M.PTR:
            return 'pointer'
        if t.kind in KINDS:
            return KINDS[t.kind]
        if t.definition.is_enum:
            return self.model.size_align(t.definition.enum_type())[0]
        return 'struct'

    def layout(self, d):
        struct = self.structs.get(self.c_names.get(d))
        if struct is None:
            self.counts['types without a C struct to compare'] += 1
            return
        fields = collections.defaultdict(set)
        for offset, _, _, _, name in struct[2]:
            fields[name].add(offset)
        for f in d.fields:
            if f.static:
                continue
            name = re.sub(r'[^A-Za-z0-9_]', '_', f.name)
            offset = f.offset - (16 if d.is_value else 0)
            # A name that a base class has too gets a number in the dump.
            found = {o for n, all_ in fields.items() if n.strip('_') == name.strip('_') or re.fullmatch(re.escape(name) + r'_\d+', n) for o in all_}
            if not found:
                self.counts['fields not found in the dump by name'] += 1
            elif offset in found:
                self.counts['field offsets equal to the dump'] += 1
            elif self.overlapping(d):
                self.counts['fields behind a union or a fixed buffer, which the dump lays out wrongly'] += 1
            elif any(x.offset % self.model.size_align(x.type)[1] for x in d.fields if not x.static):
                self.counts['fields of classes that the game packs, which the dump does not know'] += 1
            else:
                self.problems['field at another offset'].append(f'{d.full_name}.{f.name}: {offset}, dump {sorted(found)}')
        if d.is_value:
            size = self.model.struct_layout(d)[0]
            if size == struct[0] or struct[0] == 0:
                self.counts['struct sizes equal to the dump'] += 1
            elif self.overlapping(d):
                self.counts['structs with a union or a fixed buffer, which the dump lays out wrongly'] += 1
            else:
                self.problems['struct of another size'].append(f'{d.full_name}: {size}, dump {struct[0]}')


    def overlapping(self, d):
        """Does the type contain, at any depth, a struct with fields at chosen offsets or a chosen size?"""
        if d.is_value and not self.model.is_natural(d):
            return True
        if d.parent and d.parent.definition and d.parent.definition is not d and self.overlapping(d.parent.definition):
            return True
        return any(self.overlapping(inner) for f in d.fields if not f.static for inner in self.emitter.value_types(f.type))


def split_params(text):
    out, depth, current = [], 0, ''
    for c in text:
        depth += (c == '(') - (c == ')')
        if c == ',' and depth == 0:
            out.append(current.strip())
            current = ''
        else:
            current += c
    return out + ([current.strip()] if current.strip() else [])
