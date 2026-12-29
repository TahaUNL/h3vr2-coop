"""Generates src/gen from the owner's own copy of the game.

    python tools/bindgen                 write src/gen, verify it against the dump, print counts
    python tools/bindgen --if-needed     the same, but only when the generator or the game has changed
    python tools/bindgen --compile 100   also compile every header with the NDK's clang, 100 at a time (some
                                         minutes); 1 = each alone, which finds missing includes (long)
    python tools/bindgen --compile 1 --match "^gen/Footlong"     only headers whose path matches

The game's files are looked for in ../local/store-200522 (option --game): a folder that has the unpacked APK of the
owner's copy in a folder "extracted".
"""
import argparse
import collections
import contextlib
import hashlib
import os
import pickle
import re
import sys
import time

import compile
import config
import emit
import machine
import metadata
import model
import off_limits
import references
import verify

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


def stamp(files):
    """Changes with the generator and with the game."""
    text = hashlib.sha256()
    here = os.path.dirname(os.path.abspath(__file__))
    for name in sorted(os.listdir(here)):
        if name.endswith('.py'):
            with open(os.path.join(here, name), 'rb') as f:
                text.update(f.read())
    for path in files:
        info = os.stat(path)
        text.update(f'{info.st_size} {info.st_mtime_ns}'.encode())
    return text.hexdigest()


@contextlib.contextmanager
def alone(path):
    """One generator at a time: several builds can notice at once that src/gen is old."""
    os.makedirs(os.path.dirname(path), exist_ok=True)
    while True:
        try:
            os.close(os.open(path, os.O_CREAT | os.O_EXCL))
            break
        except (FileExistsError, PermissionError):
            with contextlib.suppress(OSError):
                if time.time() - os.path.getmtime(path) > 120:  # left behind by one that was stopped
                    os.remove(path)
            time.sleep(0.2)
    try:
        yield
    finally:
        os.remove(path)


def main():
    sys.stdout.reconfigure(encoding='utf-8')
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--game', default=os.path.join(ROOT, '..', 'local', 'store-200522'))
    parser.add_argument('--re', default=os.path.join(ROOT, '..', 'local', 're'), help='folder with private notes on the game (caller counts, checks, what is off limits)')
    parser.add_argument('--out', default=os.path.join(ROOT, 'src'))
    parser.add_argument('--if-needed', action='store_true')
    parser.add_argument('--compile', type=int, metavar='N')
    parser.add_argument('--match', default='')
    parser.add_argument('--references', metavar='DIR', help='write C++ files that refer to every generated symbol (for lab/il2)')
    options = parser.parse_args()
    clock = time.time()
    game = os.path.join(options.game, 'extracted')
    files = os.path.join(game, 'assets/bin/Data/Managed/Metadata/global-metadata.dat'), os.path.join(game, 'lib/arm64-v8a/libil2cpp.so')
    marker = os.path.join(options.out, 'gen', emit.STAMP)
    missing = [f for f in files if not os.path.exists(f)]
    if missing:
        print('the game is not there:', missing[0])
        return 0 if options.if_needed and os.path.exists(marker) else 1
    private = os.path.join(options.re, off_limits.LIST)
    now = stamp(files + ((private,) if os.path.exists(private) else ()))

    def fresh():
        return options.if_needed and os.path.exists(marker) and open(marker).read() == now
    if fresh():
        return 0
    with alone(os.path.join(options.out, 'gen', emit.LOCK)):
        return 0 if fresh() else generate(options, files, marker, now, clock, off_limits.OffLimits(private))


def generate(options, files, marker, now, clock, limits):
    md = metadata.Metadata(*files)
    if not limits.known:
        print('there is no list of what is off limits (tools/bindgen/off_limits.py), so nothing is left out')
    callers = {}
    calls = os.path.join(options.re, 'calls.pkl')
    if os.path.exists(calls):
        with open(calls, 'rb') as f:
            data = pickle.load(f)
        callers = {a: 0 for a in data['methods']}
        for _, targets in data['methods'].values():
            for t in set(targets):
                if t in callers:
                    callers[t] += 1
    m = model.Model(md, limits)
    e = emit.Emitter(m, machine.Machine(md), options.out, callers)
    e.run()
    c = e.counts
    print(f'{c["classes"]} classes, {c["interfaces"]} interfaces, {c["structs"]} structs, {c["enums"]} enums; '
          f'{c["methods"]} methods, {c["fields"]} fields, {c["constants"]} constants')
    print(f'{c["files"]} files ({c["files written"]} written, {c["files removed"]} removed) in {time.time() - clock:.1f} s')
    if os.path.exists(os.path.join(options.re, 'types.pkl')):
        check = verify.Verify(m, e, options.game, options.re)
        good = check.run()
        for text, n in sorted(check.counts.items()):
            print(f'  {n:7} {text}')
        for text, items in check.problems.items():
            print(f'  {len(items):7} PROBLEMS: {text}')
            for i in items[:8]:
                print(f'          {i}'[:400])
        print('verified against the dump' if good else 'VERIFICATION FAILED')
        if not good:
            return 1
    else:
        print('not verified: no dump under', options.re)
    with open(marker, 'w') as f:
        f.write(now)
    if options.references:
        print(references.write(e, options.references), 'files refer to every generated symbol')
    if options.compile:
        headers = sorted(h for h in e.files if h.endswith('.hpp') and re.search(options.match, h))
        errors, seconds = compile.check(ROOT, headers, options.compile)
        kinds = collections.Counter(re.sub(r"'[^']*'", "'…'", l.split('error: ')[-1]) for l in errors)
        for text, n in kinds.most_common(25):
            print(f'  {n} x {text}   e.g. {next(l for l in errors if re.sub(chr(39) + "[^" + chr(39) + "]*" + chr(39), chr(39) + "…" + chr(39), l.split("error: ")[-1]) == text)[:260]}')
        print(f'{len(headers)} headers compiled in {seconds:.0f} s, {len(errors)} errors')
        if errors:
            return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
