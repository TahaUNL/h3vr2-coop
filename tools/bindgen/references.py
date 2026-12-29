"""C++ files that refer to every generated symbol, and include every enum. lab/il2 links them into a test library,
whose il2::resolve_all() then compares all of src/gen with the real runtime."""
import os

import config

PER_FILE = 150
VALUE_TYPE = 8  # flag of a type parameter: "where T : struct"


CLASSES = [f'game::{c}*' for c in ('ActivityMenu', 'Weenie', 'PulseMine', 'PatrolRoute', 'Sosig', 'Magazine', 'Chamber', 'Vendo')]
VALUES = ['coop::i32', 'float', 'double', 'coop::i64', 'coop::u8', 'coop::i16', 'coop::u32', 'coop::u64']


def arguments(parameters, first=0):
    """A type for each type parameter; all different, because overloads may differ only in them."""
    return ', '.join((VALUES if p.flags & VALUE_TYPE else CLASSES)[(first + i) % 8] for i, p in enumerate(parameters))


def write(emitter, folder):
    model = emitter.model
    everything = sorted(model.generated, key=lambda d: model.names[d])
    types = [d for d in everything if not d.is_enum]
    os.makedirs(folder, exist_ok=True)
    wanted = set()

    def put(name, text):
        path = os.path.join(folder, name)
        wanted.add(os.path.normcase(path))
        if not os.path.exists(path) or open(path, encoding='utf-8').read() != text:
            with open(path, 'w', encoding='utf-8', newline='\n') as f:
                f.write(text)

    put('enums.cpp', ''.join(f'#include "{model.header(d)}"\n' for d in everything if d.is_enum))
    for n, start in enumerate(range(0, len(types), PER_FILE)):
        batch, lines = types[start:start + PER_FILE], []
        for d in batch:
            name = 'game::' + model.names[d]
            if d.generic:
                name += f'<{arguments(d.generic)}>'
            lines.append(f'il2::slot_of<{name}>()')
            for x in emitter.members(d):
                chosen = f'<{arguments(x.method.generic, len(d.generic))}>' if x.method.generic else ''
                lines.append(f'&{name}::M::{x.descriptor}{chosen}::slot')
            lines += [f'&{name}::F::{f}' for f in emitter.field_slots[d]]
        text = (''.join(f'#include "{model.header(d)}"\n' for d in batch)
                + 'namespace {\n__attribute__((used, retain)) const void* const references[] = {\n    ' + ',\n    '.join(lines) + '};\n}\n')
        put(f'references_{n:03}.cpp', text)
    for old in os.listdir(folder):
        if os.path.normcase(os.path.join(folder, old)) not in wanted:
            os.remove(os.path.join(folder, old))
    return len(wanted)
