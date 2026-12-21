#!/usr/bin/env python3
"""Compile and run the actual Stride C implementation on the host."""
from pathlib import Path
import argparse
import os
import shlex
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
CODE = ROOT / 'code'
INCLUDES = [CODE / p for p in ('libs', 'kern/mm', 'kern/process', 'kern/schedule', 'kern/trap', 'kern/debug')]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--cc', default=os.environ.get('CC', 'clang'))
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix='lab6-stride-') as tmp:
        work = Path(tmp)
        binary = work / 'stride-check'
        shim = work / 'shim'
        shim.mkdir()
        (shim / 'atomic.h').write_text('/* No framework atomic operations are used by this fixture. */\n')
        (shim / 'stdio.h').write_text('int cprintf(const char *fmt, ...);\n')
        (shim / 'defs.h').write_text(
            '#pragma once\n#include_next <defs.h>\n'
            '#undef offsetof\n#define offsetof(type, member) __builtin_offsetof(type, member)\n')
        for opt in ('-O0', '-O2'):
            cmd = [args.cc, '-std=gnu99', '-D__riscv_xlen=64', opt, '-g',
                   '-fno-builtin', '-fsanitize=address,undefined',
                   '-fno-sanitize-recover=all', '-Wall', '-Wextra', '-Werror',
                   '-Wno-unused-parameter', '-I' + str(shim)]
            cmd += ['-I' + str(path) for path in INCLUDES]
            cmd += [HERE / 'check.c', CODE / 'tools/test_lab6.c',
                    CODE / 'libs/string.c', '-o', binary]
            print('$', shlex.join(map(str, cmd)), flush=True)
            subprocess.run(cmd, check=True)
            subprocess.run([binary], check=True)
    print('PASS: -O0/-O2 ASan/UBSan Stride heap, wraparound, accounting, weighted shares and tick boundary')


if __name__ == '__main__':
    main()
