"""Which types are generated, what they are called in C++, and how a C# type is written there."""
import collections

import config
import metadata as M
import names as N

PRIMITIVE = {M.VOID: 'void', M.BOOLEAN: 'bool', M.CHAR: 'char16_t', M.I1: 'coop::i8', M.U1: 'coop::u8', M.I2: 'coop::i16', M.U2: 'coop::u16',
             M.I4: 'coop::i32', M.U4: 'coop::u32', M.I8: 'coop::i64', M.U8: 'coop::u64', M.R4: 'float', M.R8: 'double',
             M.STRING: 'il2::String*', M.OBJECT: 'il2::Object*', M.I: 'void*', M.U: 'void*'}
PRIMITIVE_SIZE = {M.BOOLEAN: 1, M.CHAR: 2, M.I1: 1, M.U1: 1, M.I2: 2, M.U2: 2, M.I4: 4, M.U4: 4, M.I8: 8, M.U8: 8, M.R4: 4, M.R8: 8}


class Unsupported(Exception):
    """This C# type cannot be written in C++; the text says why."""


class Model:
    def __init__(self, md, off_limits):
        self.md, self.off_limits = md, off_limits
        self.by_name = {}
        for d in md.types:
            self.by_name.setdefault(d.full_name, d)
        self.game_images = {i for i in md.images if config.NAME_PRIORITY[0].match(i) or config.NAME_PRIORITY[1].match(i) or config.NAME_PRIORITY[2].match(i)}
        self.game_images -= off_limits.assemblies
        self.left_out = collections.Counter()  # reason → how often
        self._layouts = {}
        self._name_parameters()
        self._select()
        self._name()

    def _name_parameters(self):
        for d in self.md.types:
            for g in d.generic:
                g.cpp = N.identifier(g.name)
        for m in self.md.methods:
            for g in m.generic:
                g.cpp = N.identifier(g.name)
                if g.cpp in {o.cpp for o in m.owner.generic}:
                    g.cpp += '_'

    # ---- selection
    def known(self, d):
        return d.full_name in config.KNOWN or d.full_name in config.KNOWN_GENERIC

    def forbidden(self, d):
        return d.image in self.off_limits.assemblies or d.image in self.game_images and self.off_limits.word_in(d.full_name)

    def _wanted(self, d):
        if self.known(d) or self.forbidden(d) or config.ON_DEMAND.match(d.image):
            return False
        top = d.outermost.full_name
        return not (top.startswith('<') or 'CodeGeneratedRegistry' in top or 'UnitySourceGenerated' in top or 'BurstDirectCall' in top
                    or 'BurstDirectCall' in d.name or 'PostfixBurstDelegate' in d.name)

    def _select(self):
        self.generated, queue = set(), collections.deque(d for d in self.md.types if self._wanted(d))
        self.mentioned = set()
        while queue:
            d = queue.popleft()
            if d in self.generated or self.known(d) or self.forbidden(d):
                continue
            self.generated.add(d)
            needed = [d.parent] if d.parent else []
            for f in d.fields:
                needed += [f.type] if d.is_value and not f.static else []
                self._mention(f.type)
            for m in d.methods:
                for t in [m.ret] + [p.type for p in m.params]:
                    self._mention(t)
                    needed += [x for x in t.parts() if x.kind in (M.VALUETYPE, M.GENERICINST) and x.is_value()]
            needed += [x for f in d.fields for x in f.type.parts() if x.kind in (M.VALUETYPE, M.GENERICINST)]
            needed += [x for m in d.methods for t in [m.ret] + [p.type for p in m.params] for x in t.parts() if x.kind == M.GENERICINST]
            for t in needed:
                for x in t.parts():
                    if x.definition and x.definition not in self.generated and (x.is_value() or x.kind == M.GENERICINST or t is d.parent):
                        queue.append(x.definition)
        self.mentioned = {d for d in self.mentioned if d not in self.generated and not self.known(d) and not self.forbidden(d)}

    def _mention(self, t):
        for x in t.parts():
            if x.definition:
                self.mentioned.add(x.definition)

    # ---- names
    def _name(self):
        everything = self.generated | self.mentioned
        for d in list(everything):
            while d.declaring:  # the outer types give their names to the inner ones
                d = d.declaring
                everything.add(d)
        self.names, taken = {}, set()

        def rank(d):
            return next(i for i, p in enumerate(config.NAME_PRIORITY) if p.match(d.image)), d.namespace.count('.'), d.namespace, d.name, d.image

        def claim(d, *candidates):
            for c in candidates:
                if c.lower() not in taken:  # file names on Windows ignore case
                    taken.add(c.lower())
                    self.names[d] = c
                    return
            raise AssertionError(f'no name for {d}')

        arities = collections.defaultdict(set)
        for d in self.md.types:
            arities[d.declaring, d.namespace, N.base_name(d.name)].add(d.name)

        def plain(d):
            base = N.readable(N.base_name(d.name))
            family = arities[d.declaring, d.namespace, N.base_name(d.name)]
            if '`' in d.name and d.name != min(family, key=lambda n: (len(n), n)):
                base += '_' + d.name.split('`')[1]
            return base

        for known in config.KNOWN:
            taken.add(known.split('.')[-1].lower()) if known.startswith('UnityEngine.') and known.count('.') == 1 else None
        todo = sorted((d for d in everything if not d.declaring and not self.known(d)), key=rank)
        for d in todo:
            space = d.namespace.replace('.', '_')
            own = config.RENAMED.get(d.full_name) or plain(d)
            # IEnumerator is taken by System.Collections: the generic one becomes IEnumerator_1.
            arity = [f'{own}_{d.name.split("`")[1]}'] if '`' in d.name and not own.endswith('_' + d.name.split('`')[1]) else []
            claim(d, own, *arity, f'{space}_{own}' if space else f'{N.identifier(d.image[:-4])}_{own}', f'{N.identifier(d.image[:-4])}_{space}_{own}')
        for d in everything:
            if d not in self.names and not d.declaring:
                self.names[d] = plain(d)  # known types: only used as a prefix of their nested types
        depth = collections.defaultdict(list)
        for d in everything:
            if d.declaring:
                k, o = 0, d
                while o.declaring:
                    k, o = k + 1, o.declaring
                depth[k].append(d)
        for k in sorted(depth):
            for d in sorted(depth[k], key=lambda d: (rank(d.outermost), d.full_name)):
                own = f'{self.names[d.declaring]}_{plain(d)}'
                claim(d, own, *(f'{own}_{i}' for i in range(2, 50)))

    def header(self, d):
        return f'gen/{d.image[:-4]}/{self.names[d]}.hpp'

    def layout_header(self, d):
        """What is needed to have a value type by value: for enums the declaration in fwd.hpp is enough."""
        return f'gen/{d.image[:-4]}/{self.names[d]}.layout.hpp'

    # ---- C# types in C++
    def params(self, d):
        return [p.cpp for p in d.generic]

    def cpp(self, t):
        """A value of this type: `game::Sosig*`, `float`, `il2::List<game::Sosig*>*`. Ignores `ref`."""
        if t.kind in PRIMITIVE:
            return PRIMITIVE[t.kind]
        if t.kind in (M.CLASS, M.VALUETYPE):
            d = t.definition
            if d.full_name in config.KNOWN:
                return config.KNOWN[d.full_name]
            if self.forbidden(d) or d.generic:
                return self._object(d, 'belongs to the platform layer' if self.forbidden(d) else 'open generic type')
            return f'game::{self.names[d]}' + ('' if d.is_value else '*')
        if t.kind == M.GENERICINST:
            d = t.definition
            if self.forbidden(d):
                return self._object(d, 'belongs to the platform layer')
            if d.is_enum:
                return f'game::{self.names[d]}'
            args = ', '.join(self.cpp(a) for a in t.args)
            if d.full_name in config.KNOWN_GENERIC:
                name = config.KNOWN_GENERIC[d.full_name]
                return f'{name[:-1]}<{args}>*' if name.endswith('*') else f'{name}<{args}>'
            return f'game::{self.names[d]}<{args}>' + ('' if d.is_value else '*')
        if t.kind == M.SZARRAY:
            return f'il2::Array<{self.cpp(t.element)}>*'
        if t.kind == M.ARRAY:
            return f'il2::MdArray<{self.cpp(t.element)}, {t.rank}>*'
        if t.kind == M.PTR:
            return 'void*'
        if t.kind in (M.VAR, M.MVAR):
            return t.param.cpp
        raise Unsupported(f'type kind {t.kind:#x}')

    def _object(self, d, reason):
        if d.is_value:
            raise Unsupported(f'a struct that {reason}')
        self.left_out[f'class passed as il2::Object*: {reason}'] += 1
        return 'il2::Object*'

    def stored(self, t):
        """The type of a field: references become il2::Ref."""
        c = self.cpp(t)
        if t.kind in (M.VAR, M.MVAR):
            return f'il2::Stored<{c}>'
        if c.endswith('*') and c != 'void*':
            return f'il2::Ref<{c[:-1]}>'
        return c

    def signature(self, t):
        """The type in the C signature of compiled code, which hooks and delegates get. Behind `ref` can be a field: an
        object there is an il2::Ref, so that the garbage collector learns of every assignment."""
        return self.by_reference(self.stored(t), t) if t.byref else self.cpp(t)

    def by_reference(self, c, t):
        return f'const {c}&' if t.attrs & M.PARAM_IN and not t.attrs & M.PARAM_OUT else f'{c}&'

    def runtime_name(self, t):
        """The name as il2cpp_type_get_name prints it."""
        if t.kind in M.PRIMITIVE:
            name = 'System.' + M.PRIMITIVE[t.kind]
        elif t.kind == M.SZARRAY:
            name = self.runtime_name(t.element) + '[]'
        elif t.kind == M.ARRAY:
            name = self.runtime_name(t.element) + ('[*]' if t.rank == 1 else '[' + ',' * (t.rank - 1) + ']')
        elif t.kind == M.PTR:
            name = self.runtime_name(t.element) + '*'
        elif t.kind in (M.VAR, M.MVAR):
            name = t.param.name
        else:
            d = t.definition
            name = self._dotted(d)
            if t.kind == M.GENERICINST:
                name += '<' + ','.join(self.runtime_name(a) for a in t.args) + '>'
            elif d.generic:
                name += '<' + ','.join(p.name for p in d.generic) + '>'
        return name + ('&' if t.byref else '')

    def _dotted(self, d):
        if d.declaring:
            return self._dotted(d.declaring) + '.' + N.base_name(d.name)
        return (d.namespace + '.' if d.namespace else '') + N.base_name(d.name)

    def class_path(self, d):
        """Arguments of il2::class_slot: assembly, namespace, name with the types around it."""
        path, o = d.name, d
        while o.declaring:
            o = o.declaring
            path = f'{o.name}/{path}'
        return d.image, o.namespace, path

    # ---- sizes
    def size_align(self, t):
        """Size and alignment of a value of this type in memory."""
        if t.kind in PRIMITIVE_SIZE:
            return PRIMITIVE_SIZE[t.kind], PRIMITIVE_SIZE[t.kind]
        if t.kind in (M.VALUETYPE, M.GENERICINST) and t.definition.is_enum:
            return self.size_align(t.definition.enum_type())
        if t.kind in (M.VALUETYPE, M.GENERICINST) and t.definition.is_value:
            return self.struct_layout(t.definition, t.args)[:2]
        if t.kind in (M.VAR, M.MVAR):
            raise Unsupported('size of a type parameter')
        return 8, 8

    def natural_layout(self, d, args=()):
        """What a C++ compiler makes of the fields in order: size, alignment, offsets."""
        at, align, offsets = 0, 1, []
        for f in d.fields:
            if f.static:
                continue
            size, a = self.size_align(f.type.substitute(args) if args else f.type)
            at = (at + a - 1) // a * a
            offsets.append(at)
            at, align = at + size, max(align, a)
        return max((at + align - 1) // align * align, 1), align, offsets

    def struct_layout(self, d, args=()):
        """Size, alignment and offsets as the game has them (from the metadata; computed for generics)."""
        key = (d, tuple(a.key for a in args))
        if key not in self._layouts:
            size, align, offsets = self.natural_layout(d, args)
            if not d.generic:
                size = d.instance_size - 16
                offsets = [f.offset - 16 for f in d.fields if not f.static]
            self._layouts[key] = size, align, offsets
        return self._layouts[key]

    def is_natural(self, d):
        """The plain C++ struct has the layout of the game's struct."""
        if d.generic:
            return not d.flags & M.TYPE_EXPLICIT_LAYOUT and not d.explicit_size
        return self.natural_layout(d)[::2] == self.struct_layout(d)[::2]
