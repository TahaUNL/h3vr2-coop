"""C# names → C++ names."""
import re

RESERVED = set('''alignas alignof and and_eq asm auto bitand bitor bool break case catch char char8_t char16_t char32_t class compl
concept const consteval constexpr constinit const_cast continue co_await co_return co_yield decltype default delete do double
dynamic_cast else enum explicit export extern false float for friend goto if inline int long mutable namespace new noexcept not
not_eq nullptr operator or or_eq private protected public register reinterpret_cast requires return short signed sizeof static
static_assert static_cast struct switch template this thread_local throw true try typedef typeid typename union unsigned using
virtual void volatile wchar_t while xor xor_eq
NULL EOF NAN INFINITY HUGE_VAL TRUE FALSE ERROR DELETE IN OUT OPTIONAL CONST near far min max assert errno stdin stdout stderr
linux unix ANDROID DOMAIN OVERFLOW UNDERFLOW PI M_PI SING PLOSS TLOSS BUFSIZ RAND_MAX CHAR_BIT INT_MAX INT_MIN signbit isnan isinf
isfinite _int8 _int16 _int32 _int64 major minor makedev NO_DATA NO_ERROR INVALID_SOCKET SOCKET_ERROR htons ntohs htonl ntohl alloca offsetof
game il2 coop M F Layout il2_class New klass monitor Signature slot hookable'''.split())


def identifier(text):
    """Any text as an identifier."""
    text = re.sub(r'[^A-Za-z0-9_]+', '_', text)
    if not text or text[0].isdigit():
        text = '_' + text
    # Also the macros of <errno.h> and <ctype.h>.
    clash = text in RESERVED or re.fullmatch(r'E[A-Z0-9]+|_[A-Z]', text)
    return text + '_' if clash else text


def readable(name):
    """Compiler-made names in a form that can be read and typed:
    <I>k__BackingField → I_backing, <Spawn>d__39 → Spawn_d39, <>4__this → _4_this,
    <>c__DisplayClass37_0 → c_DisplayClass37_0, <Fill>g__Take|38_0 → Fill_g_Take_38_0."""
    if m := re.fullmatch(r'<(.+)>k__BackingField', name):
        return identifier(m[1].split('.')[-1] + '_backing')
    if '<' not in name and '$' not in name:
        return identifier(name)
    name = re.sub(r'<>(?=\d)', '_', name)            # <>4__this
    name = re.sub(r'<([^<>]*)>', r'\1_', name)       # <Spawn>d__39
    name = re.sub(r'<([^<>]*)>', r'\1_', name)       # <<Outer>g__Inner|1_0>d
    name = name.replace('$', '_').replace('|', '_')
    name = re.sub(r'(?<=[a-z])__(?=\d)', '', name)   # d__39 → d39, b__12_0 → b12_0
    name = re.sub(r'_+', '_', name)
    return identifier(name.lstrip('_') if re.match(r'_[a-zA-Z]', name) else name)


def base_name(name):
    """Without the arity mark of generic types."""
    return name.split('`')[0]


def member_name(name):
    """Methods: explicit interface implementations keep the last part of the interface's name:
    Footlong.IOnUpdate.get_Index → IOnUpdate_get_Index."""
    if name in ('.ctor', '.cctor'):
        return name[1:]
    if '.' in name and not name.startswith('<'):
        head, last = split_last(name)
        head = re.sub(r'[\w.]*\.(?=\w)', '', head)   # namespaces, also inside <...>
        return identifier(re.sub(r'_+$', '', re.sub(r'[^A-Za-z0-9_]+', '_', head))) + '_' + readable(last)
    return readable(name)


def split_last(name):
    """Splits at the last dot outside of <>."""
    depth = 0
    for i in range(len(name) - 1, -1, -1):
        if name[i] == '>':
            depth += 1
        elif name[i] == '<':
            depth -= 1
        elif name[i] == '.' and depth == 0:
            return name[:i], name[i + 1:]
    return '', name
