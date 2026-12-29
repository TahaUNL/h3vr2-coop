"""Writes the headers. Every type has its own: `gen/<assembly>/<Name>.hpp`. A value type has a second one,
`<Name>.layout.hpp`, which is all that is needed to pass it by value; so the headers include each other
without circles:

  part 1  the class. Needs its base class and the layouts of the structs in its fields. Methods that pass
          structs by value, and static fields of structs that hold another struct, are only declared here.
  part 2  the layouts of those structs, then what was only declared.

Whatever reads memory of the game with the layout of a struct names its slot (il2::slot_of), so that the layout is
compared with the running game before.
"""
import collections
import json
import math
import os
import re
import struct
import time

import config
import metadata as M
import names as N
from model import Unsupported

STAMP, LOCK = 'stamp.txt', 'lock.txt'  # what src/gen was made from; who is writing it. See __main__
BANNER = '// Generated from the game by tools/bindgen; never edit, never commit.\n'


class Member:
    """A method as it will be written."""
    __slots__ = ('method', 'name', 'descriptor', 'params', 'ret', 'values', 'deferred', 'text')


class Fields:
    """What the fields of a type need in its header."""

    def __init__(self):
        self.lines = []             # in the class
        self.first, self.second = [], []  # headers for part 1 and part 2
        self.deferred = []          # in part 2
        self.constants = []         # (field, value)


class Emitter:
    def __init__(self, model, machine, out, callers=None):
        self.model, self.machine, self.out, self.callers = model, machine, out, callers or {}
        self.skipped = collections.defaultdict(list)  # reason → members that were left out
        self.counts = collections.Counter()
        self._members = {}
        self.field_slots = collections.defaultdict(list)  # type → names in its struct F
        self.files = {}

    # ---- everything
    def run(self):
        model = self.model
        for d in sorted(model.generated, key=lambda d: model.names[d]):
            if d.is_enum:
                self.enum(d)
            else:
                self.type(d)
        self.forward()
        self.files['gen/build.hpp'] = (
            BANNER + '#pragma once\nnamespace game {\n/// The build of the game that all of this was made from: the build id of its libil2cpp.so.\n'
            + f'inline constexpr char kBuildId[] = "{model.md.library.build_id}";\n}}\n')
        self.files['gen/off_limits.inc'] = BANNER + model.off_limits.for_the_mod(model)
        self.index()
        self.report()
        self.write()

    def write(self):
        """Touches only files whose text changed, so that a new run does not rebuild the world."""
        written = 0
        for path, text in self.files.items():
            full = os.path.join(self.out, *path.split('/'))
            data = text.encode()
            try:
                with self.patiently(open, full, 'rb') as f:
                    if f.read() == data:
                        continue
            except FileNotFoundError:
                os.makedirs(os.path.dirname(full), exist_ok=True)
            new = f'{full}.{os.getpid()}'
            with open(new, 'wb') as f:
                f.write(data)
            self.patiently(os.replace, new, full)
            written += 1
        # Headers of types that are gone. Only in the folders of the assemblies: what lies beside them can be
        # somebody else's (tools/sounds).
        wanted = {os.path.normcase(os.path.join(self.out, *p.split('/'))) for p in self.files}
        removed, top = 0, os.path.join(self.out, 'gen')
        for folder, _, names in os.walk(top):
            for name in names if folder != top else ():
                full = os.path.join(folder, name)
                if os.path.normcase(full) not in wanted:
                    self.patiently(os.remove, full)
                    removed += 1
        self.counts['files'], self.counts['files written'], self.counts['files removed'] = len(self.files), written, removed

    @staticmethod
    def patiently(action, *arguments):
        """Windows does not let go of a file that a compiler is reading: wait for it."""
        for attempt in range(100):
            try:
                return action(*arguments)
            except PermissionError:
                if attempt == 99:
                    raise
                time.sleep(0.1)

    # ---- small helpers
    def skip(self, reason, what):
        self.skipped[reason].append(str(what))

    def template(self, d):
        return f'template <{", ".join("class " + p for p in self.model.params(d))}> ' if d.generic else ''

    def self_type(self, d):
        """The type itself, without a pointer: `game::Singleton_1<T>`."""
        name = 'game::' + self.model.names[d]
        return f'{name}<{", ".join(self.model.params(d))}>' if d.generic else name

    def slot(self, d):
        """Expression for the slot of the type inside its own scope."""
        if d.generic:
            return f'(::il2::slot_of<{self.self_type(d)}>())'
        return '&Layout::slot' if d.is_value else '&il2_class'

    def class_slot(self, d):
        image, space, path = self.model.class_path(d)
        return f'::il2::class_slot("{image}", "{space}", {quote(path)})'

    def base(self, d):
        """C++ base class, or None for value types."""
        if d.is_value:
            return None
        if d.full_name == 'UnityEngine.Object':
            return 'il2::UnityBase'
        if d.is_interface or d.parent is None:
            return 'il2::Object'
        c = self.model.cpp(d.parent)
        return c[:-1] if c.endswith('*') else c

    def value_types(self, t):
        """Structs that a value of this type contains: they must be complete where it is passed."""
        if t.kind == M.VALUETYPE and not t.definition.is_enum and not self.model.known(t.definition):
            return [t.definition]
        if t.kind == M.GENERICINST and t.definition.is_value and not t.definition.is_enum:
            # Also those deep inside the arguments: the slot of the closed type names them.
            own = [] if self.model.known(t.definition) else [t.definition]
            return own + [x for a in t.args for p in a.parts() for x in ([] if p is t else self.value_types(p))]
        return []

    def is_checked(self, t):
        """A struct or enum: something that can look different in another build of the game."""
        return t.kind in (M.VALUETYPE, M.GENERICINST) and t.is_value()

    def content(self, t):
        """The struct or enum that a field of this type holds, alone or in an array; None when there is none."""
        while t.kind in (M.SZARRAY, M.ARRAY):
            t = t.element
        return t if self.is_checked(t) else None

    def is_delegate(self, d):
        return d.parent is not None and d.parent.definition is not None and d.parent.definition.full_name == 'System.MulticastDelegate'

    # ---- methods
    def members(self, d):
        if d not in self._members:
            self._members[d] = self._find_members(d)
        return self._members[d]

    def _find_members(self, d):
        model, found = self.model, []
        for m in d.methods:
            if d.image in model.game_images and model.off_limits.has(d.name, m.name):
                self.skip('off limits', '(not listed)')
                continue
            if m.name in ('.cctor', 'Finalize') or self.is_delegate(d) and m.name in ('BeginInvoke', 'EndInvoke'):
                continue
            if m.generic and any(o.generic and o is not m and o.name == m.name and len(o.generic) != len(m.generic)
                                 and [p.type.key for p in o.params] == [p.type.key for p in m.params] for o in d.methods):
                self.skip('generic methods that differ only in the number of type parameters', m)
                continue
            if not m.address and not m.abstract and not d.generic and not m.generic:
                self.skip('has no code in this build', m)
                continue
            x = Member()
            x.method = m
            try:
                x.params = [(p, model.signature(p.type), self.param_type(p.type)) for p in m.params]
                x.ret = model.cpp(m.ret)
            except Unsupported as e:
                self.skip(str(e), m)
                continue
            # What the call reads or writes, also through `ref`: the layout must be right. (A `ref` result
            # comes back as a copy of the value.)
            x.values = [t.without_byref() for t in [m.ret] + [p.type for p in m.params] if self.is_checked(t)]
            x.deferred = any(self.value_types(t) for t in x.values)
            x.name = 'New' if m.name == '.ctor' else N.member_name(m.name)
            if x.name == model.names[d] or m.name != '.ctor' and x.name in ('M', 'F', 'Layout', 'New'):
                x.name += '_'
            found.append(x)
        # Descriptors: the plain name, and with the parameter types where a name is overloaded.
        families = collections.Counter(x.name for x in found if not x.method.generic)
        taken = set()
        for x in found:
            x.descriptor = 'ctor' if x.method.name == '.ctor' else x.name
            if x.method.generic:
                x.descriptor += '_of_' + '_'.join(g.cpp for g in x.method.generic)
            elif families[x.name] > 1:
                x.descriptor += '_' + ('_'.join(short_id(p.type) for p, _, _ in x.params) or 'void')
            x.descriptor = unique(x.descriptor, taken)
        # Overloads that C++ cannot tell apart get another name.
        signatures = set()
        for x in found:
            key = x.name, (len(x.method.generic), *(c for _, _, c in x.params))
            if key in signatures:
                x.name += '_to_' + short_id(x.method.ret) if x.method.name.startswith('op_') else '_' + '_'.join(short_id(p.type) for p, _, _ in x.params)
                x.name = unique(x.name, {n for n, _ in signatures})
            signatures.add((x.name, (len(x.method.generic), *(c for _, _, c in x.params))))
        # Where one overload takes text and another a bool, C++ prefers the bool for "text".
        flags = {(x.name, i) for x in found for i, (_, _, c) in enumerate(x.params) if c == 'bool'}
        for x in found:
            x.text = [i for i, (_, _, c) in enumerate(x.params) if c == 'il2::StringArg' and (x.name, i) in flags]
        return found

    def param_type(self, t):
        """Type of the parameter of the C++ member function. (A parameter of type T of a generic method stays
        T, so that the compiler can deduce it.)"""
        if t.byref:
            return self.model.by_reference(self.model.cpp(t), t)
        if t.kind == M.STRING:
            return 'il2::StringArg'
        if t.kind == M.VAR:
            return f'il2::Param<{self.model.cpp(t)}>'
        return self.model.cpp(t)

    def param_list(self, d, x, with_defaults):
        taken, out = set(self.model.params(d)) | {'il2_args', 'il2_new'}, []
        defaults, open_end = [], with_defaults
        for p, _, _ in reversed(x.params):
            text = self.default(p) if open_end else None
            open_end = text is not None
            defaults.append(text)
        for (p, _, c), default in zip(x.params, reversed(defaults)):
            name = unique(N.identifier(p.name) if p.name else 'arg', taken)
            out.append((f'{c} {name}' + (f' = {default}' if default is not None else ''), name, p.type))
        return out

    def default(self, p):
        """C++ default argument for an optional parameter; None when there is none."""
        if p.default is None or p.type.byref:
            return None
        value = self.model.md.default_value(p.default)
        t = p.type
        if value is None:
            return 'nullptr' if not t.is_value() and t.kind not in (M.VAR, M.MVAR) else None
        try:
            return self.literal(t, value)
        except Unsupported:
            return None

    def literal(self, t, value):
        if t.kind == M.BOOLEAN:
            return 'true' if value else 'false'
        if t.kind == M.STRING:
            return quote(value)
        if t.kind == M.CHAR:
            return f'char16_t({value})'
        if t.kind in (M.R4, M.R8):
            kind = 'float' if t.kind == M.R4 else 'double'
            if math.isnan(value):
                return f'std::numeric_limits<{kind}>::quiet_NaN()'
            if math.isinf(value):
                return ('-' if value < 0 else '') + f'std::numeric_limits<{kind}>::infinity()'
            text = f'{value:.9g}' if t.kind == M.R4 else repr(value)
            return text + ('' if re.search(r'[.e]', text) else '.0') + ('f' if t.kind == M.R4 else '')
        if t.kind == M.VALUETYPE and t.definition.is_enum:
            return f'static_cast<{self.model.cpp(t)}>({integer(value)})'
        if isinstance(value, int) and t.is_value():
            return integer(value)
        raise Unsupported('constant')

    def descriptor(self, d, x):
        m, model = x.method, self.model
        parts = [] if m.static else [self.self_type(d) + '*']
        parts += [c for _, c, _ in x.params]
        ret = x.ret + ('&' if m.ret.byref else '')
        flags = [f for f, on in (('::il2::kStatic', m.static), ('::il2::kOnValue', d.is_value and not m.static),
                                 ('::il2::kVirtual', m.virtual and not m.flags & M.METHOD_FINAL and not d.flags & M.TYPE_SEALED and not d.is_value)) if on]
        structs = list(dict.fromkeys(model.cpp(t) for t in x.values))
        generics = f', (::il2::slots<{", ".join(g.cpp for g in m.generic)}>)' if m.generic else ''
        values = f'(::il2::slots<{", ".join(structs)}>)' if structs else 'nullptr'
        return (f'{x.descriptor}, {self.slot(d)}, {quote(m.name)}, {quote(",".join(model.runtime_name(p.type) for p in m.params))}, '
                f'{quote(model.runtime_name(m.ret))}, {values}, ({" | ".join(flags) or 0}){generics}, {self.machine.hookable(m)}, {ret}({", ".join(parts)})')

    def method_template(self, x):
        return f'template <{", ".join("class " + g.cpp for g in x.method.generic)}> ' if x.method.generic else ''

    def describe(self, x):
        return 'IL2_DESCRIBE_GENERIC' if x.method.generic else 'IL2_DESCRIBE'

    def argument(self, name, t):
        """How runtime_invoke wants this argument: references and raw pointers as they are, values by address."""
        if t.byref:
            return f'(void*)&{name}'
        if t.kind == M.STRING:
            return f'{name}.value'
        if t.kind in (M.VAR, M.MVAR):
            return f'il2::detail::arg({name})'
        if t.kind == M.PTR or not t.is_value():
            return f'(void*){name}'
        return f'(void*)&{name}'

    def note(self, m):
        """The C# signature and where the code is, for whoever looks up how the game does it."""
        text = f'{M.csharp_name(m.ret)} {m.name}({", ".join(M.csharp_name(p.type) for p in m.params)})'
        if m.address:
            text += f'  0x{m.address:08X}, {self.machine.size(m.address)} bytes'
            if m.address in self.callers:
                text += f', {self.callers[m.address]} callers'
        return text

    def function(self, d, x, outside=False):
        """The member function, declared (`inline R f(...);`) or with its body."""
        m, model = x.method, self.model
        params = self.param_list(d, x, not outside)
        plist, names = ', '.join(p for p, _, _ in params), [(n, t) for _, n, t in params]
        const = ' const' if d.is_value and not m.static and m.name.startswith('get_') else ''
        scope = f'{self.self_type(d)[6:]}::' if outside else ''
        ctor = m.name == '.ctor'
        ret, name = x.ret, x.name
        if ctor:
            if d.is_value:
                ret = self.self_type(d)
            else:
                ret = self.self_type(d) + '*'
        static = ('' if outside else 'static ') if m.static or ctor else ''
        head = f'{static}{ret} {scope}{name}({plist}){const}'
        template = self.method_template(x)
        if x.deferred and not outside:
            return f'{template}{"inline " if not static else "static inline "}{head[len(static):]};'
        args = ''
        if names:
            args = f'void* il2_args[] = {{{", ".join(self.argument(n, t) for n, t in names)}}}; '
        slot = f'M::{x.descriptor}::slot'
        if m.generic:
            slot = f'M::template {x.descriptor}<{", ".join(g.cpp for g in m.generic)}>::slot'
        given = 'il2_args' if names else 'nullptr'
        if ctor and d.is_value:
            body = f'{ret} il2_new{{}}; {args}il2::invoke({slot}, &il2_new, {given}); return il2_new;'
        elif ctor:
            body = (f'il2::Object* il2_new = il2::allocate(*{self.slot(d)}); {args}il2::invoke({slot}, il2_new, {given}); '
                    f'return reinterpret_cast<{ret}>(il2_new);')
        else:
            this = 'nullptr' if m.static else 'this'
            call = f'({slot}, {this}, {given})'
            if m.ret.kind == M.VOID:
                body = f'{args}il2::invoke{call};'
            elif m.ret.kind in (M.VAR, M.MVAR) or m.ret.is_value():
                body = f'{args}return il2::invoke_as<{ret}>{call};'
            else:
                body = f'{args}return reinterpret_cast<{ret}>(il2::invoke{call});'
        prefix = self.template(d) + template + 'inline ' if outside else template
        return f'{prefix}{head} {{ {body} }}'

    def text_overload(self, d, x, outside=False):
        """A better match than bool for everything that can become a C# string. Defined behind the class:
        to choose between the overloads the compiler wants to know all their types."""
        params, last = self.param_list(d, x, not outside), max(x.text)
        plist = ', '.join(f'const il2::Text auto& {n}' if i in x.text else p.split(' = ')[0] if i < last else p for i, (p, n, _) in enumerate(params))
        given = ', '.join(f'il2::StringArg({n})' if i in x.text else n for i, (_, n, _) in enumerate(params))
        chosen = f'<{", ".join(g.cpp for g in x.method.generic)}>' if x.method.generic else ''
        static = 'static ' if x.method.static or x.method.name == '.ctor' else ''
        ret = x.ret if x.method.name != '.ctor' else self.self_type(d) + ('' if d.is_value else '*')
        template = self.method_template(x)
        if outside:
            return f'{self.template(d)}{template}inline {ret} {self.self_type(d)[6:]}::{x.name}({plist}) {{ return {x.name}{chosen}({given}); }}'
        head = f'{template}{static}{ret} {x.name}({plist})'
        return head + ';'

    def wants_new(self, d, x):
        """Constructors become T::New, except where C# does not allow `new` either."""
        if x.method.name != '.ctor':
            return True
        if d.flags & M.TYPE_ABSTRACT or self.is_delegate(d):
            return False
        t = d
        while t is not None:
            if t.full_name in ('UnityEngine.Component', 'UnityEngine.ScriptableObject'):
                return False
            t = t.parent.definition if t.parent else None
        return True

    def hidden_overloads(self, d, members):
        """Names of base class methods that a method of this class would hide."""
        own = collections.defaultdict(set)
        for x in members:
            own[x.name].add(tuple(c for _, _, c in x.params))
        names, b = [], d.parent
        seen = {'Equals': {('il2::Object*',)}}
        while b is not None and b.definition in self.model.generated:
            for x in self.members(b.definition):
                if x.name in own and x.name != 'New':
                    seen.setdefault(x.name, set()).add(tuple(c for _, _, c in x.params))
            b = b.definition.parent
        return [n for n in own if n in seen and seen[n] - own[n]]

    # ---- types
    def head(self, d, includes):
        base = f' : {M.csharp_name(d.parent, True)}' if d.parent and not d.is_value else ''
        faces = ''.join(', ' + M.csharp_name(i) for i in d.interfaces)
        kind = 'enum' if d.is_enum else 'struct' if d.is_value else 'interface' if d.is_interface else 'class'
        text = f'// {kind} {d.full_name}{base}{faces}  ({d.image})\n{BANNER}#pragma once\n#include "gen/fwd.hpp"\n'
        return text + ''.join(f'#include "{i}"\n' for i in includes)

    def enum(self, d):
        kind = self.model.cpp(d.enum_type())
        name = self.model.names[d]
        lines, values, taken = [], [], set()
        for f in d.fields:
            if f.literal and f.default:
                value = self.model.md.default_value(f.default)
                lines.append(f'    {unique(N.identifier(f.name), taken)} = {integer(value)},')
                values.append((f, value))
        self.files[self.model.header(d)] = (
            self.head(d, ()) + f'namespace game {{\nenum class {name} : {kind} {{\n' + '\n'.join(lines) + '\n};\n}\n' + self.constants_of(d, values))
        self.counts['enums'] += 1

    def constants_of(self, d, values):
        """The table by which the start finds out that another build of the game has other values. Not for what is inside
        a generic class: the runtime has no values for that."""
        if d.generic or not values:
            return ''
        rows = ''.join(f'{{{quote(f.name)}, {integer(bits(f.type, v))}{f", {quote(v)}" if isinstance(v, str) else ""}}}, ' for f, v in values)
        return (f'namespace il2 {{\ntemplate <>\nstruct ConstantsOf<{self.self_type(d)}> {{\n    static constexpr Constant values[] = {{{rows}{{}}}};\n'
                f'    IL2_CONSTANTS slot = {{{self.class_slot(d)}, values}};\n}};\n}}\n')

    def type(self, d):
        model = self.model
        name, members = model.names[d], self.members(d)
        first, second = [], []
        if not d.is_value and d.parent and d.parent.definition in model.generated and not d.is_interface:
            first.append(model.header(d.parent.definition))
        if d.is_value:
            for f in d.fields:
                if not f.static:
                    first += [model.layout_header(x) for x in self.value_types(f.type)]
        elif d.parent:
            first += [model.layout_header(x) for a in d.parent.args for x in self.value_types(a)]

        align = ''
        if d.is_value and not d.generic and not model.is_natural(d):
            align = model.struct_layout(d)[1]
            while model.struct_layout(d)[0] % align:  # packed
                align //= 2
            align = f'alignas({align}) '
        body = [self.template(d) + f'struct {align}{name}' + (f' : {self.base(d)}' if self.base(d) else '') + ' {']
        used = {name}
        if d.is_value:
            body += self.layout(d, used)
        elif not d.generic:
            body.append(f'    static constexpr const ::il2::ClassSlot& il2_class = ::il2::class_slot_of<game::{name}>;')
        body += self.aliases(d, members)
        fields = self.fields(d, used, {x.name for x in members})
        body += fields.lines
        first += fields.first
        body += self.methods(d, members)
        body.append('};')
        if d.is_value and not d.generic:
            size, _, offsets = model.struct_layout(d)
            checks = [f'sizeof({name}) == {size}'] + [f'offsetof({name}, {n}) == {o}' for n, o in zip(self._data_members, offsets)]
            # MSVC aligns packed unions in another way. There the layout does not matter: a test on the PC
            # never touches the game's memory.
            body.append(f'static_assert(IL2_NOT_THE_GAME || ({" && ".join(checks)}));')
        part_1 = ('#include "il2/generated_begin.inc"\nnamespace game {\n' + '\n'.join(body) + '\n}\n' + self.class_of(d)
                  + self.constants_of(d, fields.constants) + '#include "il2/generated_end.inc"\n')

        deferred = [x for x in members if x.deferred]
        texts = [x for x in members if x.text and self.wants_new(d, x)]
        second += fields.second
        for x in deferred:
            second += [model.layout_header(s) for t in x.values for s in self.value_types(t)]
        first, second = ([i for i in dict.fromkeys(some) if i not in (model.header(d), model.layout_header(d))] for some in (first, second))
        part_2 = ''
        if fields.deferred or deferred or texts:
            lines = list(fields.deferred)
            for x in deferred:
                lines.append(f'{self.template(d)}{self.method_template(x)}struct {self.self_type(d)[6:]}::M::{self.describe(x)}({self.descriptor(d, x)});')
                if self.wants_new(d, x):
                    lines.append(self.function(d, x, outside=True))
            lines += [self.text_overload(d, x, outside=True) for x in texts]
            part_2 = (''.join(f'#include "{i}"\n' for i in second) + '#include "il2/generated_begin.inc"\nnamespace game {\n' + '\n'.join(lines)
                      + '\n}\n#include "il2/generated_end.inc"\n')
        if d.is_value:
            self.files[model.layout_header(d)] = self.head(d, first) + part_1
            self.files[model.header(d)] = self.head(d, [model.layout_header(d)]) + part_2
        else:
            self.files[model.header(d)] = self.head(d, first) + part_1 + part_2
        self.counts['structs' if d.is_value else 'interfaces' if d.is_interface else 'classes'] += 1

    def class_of(self, d):
        """Generic structs: where il2::slot_of finds the slot of a closed instance. It uses the size, so it
        stands behind the struct; for generic classes fwd.hpp has it."""
        if not d.generic or not d.is_value:
            return ''
        entries = ''.join(f'{{{quote(c)}, offsetof(Self, {n}), {t}, {s}}}, ' for c, n, t, s in self._layout_members)
        return (f'{self.template(d)}struct il2::ClassOf<{self.self_type(d)}> {{\n    using Self = {self.self_type(d)};\n'
                f'    static constexpr ::il2::Member members[] = {{{entries}{{}}}};\n'
                f'    IL2_CLASS value = ::il2::value_slot({self.closed(d)}, sizeof(Self), members);\n'
                f'    static constexpr const ::il2::ClassSlot* slot() {{ return &value; }}\n}};\n')

    def closed(self, d):
        return f'::il2::closed_slot(&::il2::class_slot_of<game::{self.model.names[d]}_definition>, ::il2::slots<{", ".join(self.model.params(d))}>)'

    def layout(self, d, used):
        """The data of a value type and the table that is compared with the running game."""
        model = self.model
        data, self._data_members, self._layout_members = [], [], []
        size, _, offsets = model.struct_layout(d) if not d.generic else (0, 0, [None] * sum(not f.static for f in d.fields))
        natural = model.is_natural(d)
        rows = []
        for f, offset in zip((f for f in d.fields if not f.static), offsets):
            name = unique(N.readable(f.name), used)
            try:
                stored = model.stored(f.type)
            except Unsupported:
                size_, align = model.size_align(f.type)  # a struct that may not be named: its bytes
                stored = {1: 'coop::u8', 2: 'coop::u16', 4: 'coop::u32', 8: 'coop::u64'}[align]
                name += f'[{size_ // align}]'
                self.skip('struct field kept as raw bytes', f'{d.full_name}.{f.name}')
            rows.append((stored, name, offset, f))
            plain = name.split('[')[0]
            self._data_members.append(plain)
            check = kind = 'nullptr'
            if '[' not in name:
                kind = quote(model.runtime_name(f.type))
                if self.is_checked(f.type):
                    check = f'::il2::slot_of<{model.cpp(f.type)}>()'
            self._layout_members.append((f.name, plain, kind, check))
        if natural:
            data = [f'    {s} {n};' for s, n, _, _ in rows]
        elif not rows:
            data = [f'    coop::u8 il2_bytes[{size}];'] if size > 1 else []
        else:
            data = self.explicit(model.names[d], size, rows)
        if not d.generic:
            entries = ''.join(f'{{{quote(c)}, {o}, {t}, {s}}}, ' for (c, _, t, s), o in zip(self._layout_members, offsets))
            data = [f'    struct Layout {{', f'        static constexpr ::il2::Member members[] = {{{entries}{{}}}};',
                    f'        IL2_CLASS slot = ::il2::value_slot({self.class_slot(d)}, {size}, members);', '    };'] + data
        return data

    def explicit(self, name, size, rows):
        """Fields at given offsets, written the way il2cpp does it, so that the compiler also passes the
        struct in the same registers."""
        lines = ['    union {', '#pragma pack(push, 1)']
        for stored, field, offset, _ in rows:
            pad = f'char {field.split("[")[0]}_offset[{offset}]; ' if offset else ''
            lines.append(f'        struct {{ {pad}{stored.replace("il2::Ref<", "il2::RawRef<", 1) if stored.startswith("il2::Ref<") else stored} {field}; }};')
        lines += ['#pragma pack(pop)', f'        coop::u8 il2_bytes[{size}];', '    };',
                  f'    {name}() {{ std::memset(static_cast<void*>(this), 0, sizeof *this); }}']
        return lines

    def aliases(self, d, members):
        """Outer::Inner for the nested types that people wrote."""
        lines, taken = [], {x.name for x in members} | {N.readable(f.name) for f in d.fields} | {'M', 'F', 'Layout', 'New', self.model.names[d]}
        for n in d.nested:
            if '<' in n.name or n not in self.model.names or n not in self.model.generated:
                continue
            short = self.model.names[n][len(self.model.names[d]) + 1:]
            if short in taken:
                continue
            taken.add(short)
            own, extra = self.model.params(d), self.model.params(n)[len(d.generic):]
            args = f'<{", ".join(own + extra)}>' if (own or extra) and not n.is_enum else ''
            extra = [] if n.is_enum else extra
            lines.append(f'    {"template <" + ", ".join("class " + p for p in extra) + "> " if extra else ""}using {short} = game::{self.model.names[n]}{args};')
        return lines

    def fields(self, d, used, method_names):
        model, slots, functions, out = self.model, [], [], Fields()
        for f in d.fields:
            if d.is_value and not f.static:
                continue
            if d.image in model.game_images and model.off_limits.has(d.name, f.name):
                self.skip('off limits', '(not listed)')
                continue
            name = unique(N.readable(f.name), used | method_names)
            used.add(name)
            try:
                if f.literal:
                    if f.default is None or f.type.kind == M.VAR:
                        continue
                    value = model.md.default_value(f.default)
                    if value is None:
                        continue
                    kind = 'const char*' if f.type.kind == M.STRING else model.cpp(f.type)
                    functions.append(f'    static constexpr {kind} {name} = {self.literal(f.type, value)};')
                    out.constants.append((f, value))
                    self.counts['constants'] += 1
                    continue
                if f.thread_static:
                    self.skip('thread static field', f'{d.full_name}.{f.name}')
                    continue
                stored = model.stored(f.type)
            except Unsupported as e:
                self.skip(str(e), f'{d.full_name}.{f.name}')
                continue
            offset = -1 if d.generic or f.offset is None else f.offset
            self.field_slots[d].append(name)
            content, value, deferred = self.content(f.type), '', False
            if content:
                value = f', ::il2::slot_of<{model.cpp(content)}>()'
                layouts = [model.layout_header(x) for x in self.value_types(content)]
                if not d.is_value:
                    out.first += layouts
                elif content.definition is d:  # the struct is not complete in here, but its slot is
                    value = value if d.generic else ', &Layout::slot'
                elif layouts:  # the layout of the other struct may need this one
                    deferred = True
                    out.second += layouts
            slot = f'{{{self.slot(d)}, {quote(f.name)}, {quote(model.runtime_name(f.type))}, {offset}, {"true" if f.static else "false"}{value}}}'
            place = f'il2::static_field(F::{name})' if f.static else f'il2::field(F::{name}, this)'
            head, body = f'{stored}& ', f'{name}() {{ return *reinterpret_cast<{stored}*>({place}); }}'
            if deferred:
                scope = self.self_type(d)[6:]
                slots.append(f'        static const ::il2::FieldSlot {name};')
                functions.append(f'    static inline {head}{name}();')
                out.deferred += [f'{self.template(d)}IL2_FIELD_OF({scope}::F::{name}) = {slot};', f'{self.template(d)}inline {head}{scope}::{body}']
            else:
                slots.append(f'        IL2_FIELD {name} = {slot};')
                functions.append(f'    {"static " if f.static else ""}{head}{body}')
            self.counts['fields'] += 1
        out.lines = (['    struct F {'] + slots + ['    };'] if slots else []) + functions
        return out

    def methods(self, d, members):
        if not members:
            return []
        lines = ['    struct M {']
        for x in members:
            head = f'        {self.method_template(x)}struct '
            lines.append(f'{head}{x.descriptor};' if x.deferred else f'{head}{self.describe(x)}({self.descriptor(d, x)});')
        lines.append('    };')
        if self.is_delegate(d):
            call = next((x for x in members if x.method.name == 'Invoke'), None)
            if call:
                lines.append(f'    using Signature = {call.ret}({", ".join(c for _, c, _ in call.params)});')
        if not d.is_value and not d.is_interface:
            base = self.base(d)
            lines += [f'    using {base}::{n};' for n in self.hidden_overloads(d, members)]
        for x in members:
            self.counts['methods'] += 1
            if not self.wants_new(d, x):
                continue
            lines.append(f'    {self.function(d, x)}  // {self.note(x.method)}')
            if x.text:
                lines.append(f'    {self.text_overload(d, x)}')
            if x.method.static and x.method.name in ('get_I', 'get_Instance') and not x.params:
                short = x.method.name[4:]
                if short not in {y.name for y in members}:
                    lines.append(f'    static {x.ret} {short}() {{ return {x.name}(); }}')
        return lines

    # ---- files about all types
    def forward(self):
        """Declares every type and defines the slots of classes and enums, so that both can be named
        without including anything."""
        model, types, slots, generics = self.model, [], [], []
        for d in sorted(model.generated | model.mentioned, key=lambda d: model.names[d]):
            name = model.names[d]
            if d.is_enum:  # an enum inside a generic class is one enum here; the runtime knows no size for that
                types.append(f'enum class {name} : {model.cpp(d.enum_type())};')
                size = 0 if d.generic else model.size_align(d.enum_type())[0]
                slots.append(f'IL2_CLASS_OF(game::{name}) = value_slot({self.class_slot(d)[7:]}, {size}, nullptr);')
                continue
            types.append(f'{self.template(d)}struct {name};')
            if d.generic:
                types.append(f'struct {name}_definition;')
                slots.append(f'IL2_CLASS_OF(game::{name}_definition) = {self.class_slot(d)[7:]};')
                body = '' if d.is_value else (f' {{\n    IL2_CLASS value = {self.closed(d)};\n'
                                              '    static constexpr const ClassSlot* slot() { return &value; }\n}')
                generics.append(f'{self.template(d)}struct ClassOf<{self.self_type(d)}>{body};')
            elif not d.is_value:
                slots.append(f'IL2_CLASS_OF(game::{name}) = {self.class_slot(d)[7:]};')
        self.files['gen/fwd.hpp'] = ('// Every type by name, and what the runtime calls it.\n' + BANNER + '#pragma once\n#include "il2/generated.hpp"\n'
                                     + 'namespace game {\n' + '\n'.join(types) + '\n}\nnamespace il2 {\n' + '\n'.join(slots + generics) + '\n}\n')

    def index(self):
        model, rows = self.model, []
        for d in sorted(model.generated | model.mentioned, key=lambda d: (d.root_namespace, d.full_name)):
            header = model.header(d) if d in model.generated else 'only declared'
            rows.append(f'| {escape(d.full_name)} | {model.names[d]} | {header} |')
        self.files['gen/INDEX.md'] = ('# Types of the game\n\nC# name, C++ name in `namespace game`, header. Generic types take C++ types: '
                                      '`Singleton_1<game::Player*>`.\n\n| C# | C++ | Header |\n|---|---|---|\n' + '\n'.join(rows) + '\n')

    def report(self):
        lines = ['# What was left out or simplified', '']
        for reason, n in sorted(self.model.left_out.items()):
            lines.append(f'- {reason}: {n} times')
        for reason, items in sorted(self.skipped.items()):
            lines += ['', f'## {reason}: {len(items)}', '']
            if reason != 'off limits':
                lines += [f'- `{i}`' for i in sorted(set(items))]
        self.files['gen/REPORT.md'] = '\n'.join(lines) + '\n'


def quote(text):
    """A C string literal; anything but plain ASCII becomes octal escapes."""
    out = ''
    for b in text.encode('utf-8', 'surrogatepass'):
        out += f'\\{chr(b)}' if b in b'"\\' else chr(b) if 32 <= b < 127 and b != 63 else f'\\{b:03o}'
    return f'"{out}"'


def bits(t, value):
    """A constant as it lies in memory, as a number. A text has none."""
    if isinstance(value, float):
        return int.from_bytes(struct.pack('<f' if t.kind == M.R4 else '<d', value), 'little')
    return 0 if isinstance(value, str) else int(value) & 0xFFFFFFFFFFFFFFFF


def integer(value):
    if value == -(1 << 63):
        return '(-9223372036854775807LL - 1)'
    return f'{value}' if -(1 << 31) < value < 1 << 31 else f'{value}{"ull" if value >= 1 << 63 else "ll"}'


def unique(name, taken):
    n = name
    k = 2
    while n in taken:
        n, k = f'{name}_{k}', k + 1
    taken.add(n)
    return n


def short_id(t):
    """A type inside a name: `List_Storable`, `Single_ref`, `SosigArray`."""
    if t.kind == M.GENERICINST:
        text = '_'.join([N.readable(N.base_name(t.definition.name))] + [short_id(a) for a in t.args])
    elif t.kind in (M.CLASS, M.VALUETYPE):
        text = N.readable(N.base_name(t.definition.name))
    elif t.kind in (M.SZARRAY, M.ARRAY):
        text = short_id(t.element) + 'Array' + (str(t.rank) if t.kind == M.ARRAY else '')
    elif t.kind == M.PTR:
        text = short_id(t.element) + 'Ptr'
    elif t.kind in (M.VAR, M.MVAR):
        text = N.identifier(t.param.name)
    else:
        text = M.PRIMITIVE[t.kind]
    return text + ('_ref' if t.byref else '')


def escape(text):
    return text.replace('|', '\\|').replace('<', '\\<').replace('`', "'")
