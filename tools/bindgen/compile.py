"""Compiles generated headers with the NDK's clang to prove that they are valid C++."""
import concurrent.futures
import os
import re
import subprocess
import time

FLAGS = ('--target=aarch64-linux-android32 -std=c++20 -O0 -fsyntax-only -DNDEBUG -fexceptions -fno-rtti '
         '-fno-delete-null-pointer-checks -Wall -Wextra -Werror -Wshadow -Wundefined-inline -ferror-limit=0').split()


def compiler(root):
    ndk = os.environ.get('ANDROID_NDK_ROOT') or os.path.join(root, '..', 'tools', 'android-ndk', 'android-ndk-r30')
    return os.path.join(ndk, 'toolchains', 'llvm', 'prebuilt', 'windows-x86_64', 'bin', 'clang++.exe')


def check(root, headers, group, jobs=3):
    """Compiles the headers in groups; 1 = every header alone, which also finds missing includes."""
    folder = os.path.join(root, 'build', 'bindgen')
    os.makedirs(folder, exist_ok=True)
    clang, clock, errors = compiler(root), time.time(), []

    def one(i):
        batch = headers[i:i + group]
        source = os.path.join(folder, f'check_{i // group}.cpp')
        with open(source, 'w') as f:
            f.writelines(f'#include "{h}"\n' for h in batch)
        run = subprocess.run([clang, *FLAGS, '-I' + os.path.join(root, 'src'), source], capture_output=True, text=True, encoding='utf-8', errors='replace')
        os.remove(source)
        return [line for line in run.stderr.splitlines() if re.search(r'(error|warning): ', line)], batch, run.returncode

    with concurrent.futures.ThreadPoolExecutor(jobs) as pool:
        for lines, batch, code in pool.map(one, range(0, len(headers), group)):
            errors += lines or ([f'{batch[0]}: clang ended with {code}'] if code else [])
    return errors, time.time() - clock
