#!/usr/bin/env python3
"""独立验收：宿主机编译生产 Stride 实现 + 不变量/参考模型对拍。

用法（在 lab6 根目录）:
    python3 report/tests/stride_accept/run.py [--cc gcc]
"""
from pathlib import Path
import argparse
import os
import shlex
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
CODE = ROOT / 'code'
INCLUDES = [CODE / p for p in ('libs', 'kern/mm', 'kern/process',
                               'kern/schedule', 'kern/trap', 'kern/debug')]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--cc', default=os.environ.get('CC', 'gcc'))
    args = parser.parse_args()

    with tempfile.TemporaryDirectory(prefix='lab6-stride-accept-') as tmp:
        work = Path(tmp)
        binary = work / 'indep-check'
        shim = work / 'shim'
        shim.mkdir()
        (shim / 'atomic.h').write_text('/* no framework atomics used */\n')
        (shim / 'stdio.h').write_text('int cprintf(const char *fmt, ...);\n')
        (shim / 'defs.h').write_text(
            '#pragma once\n#include_next <defs.h>\n'
            '#undef offsetof\n'
            '#define offsetof(type, member) __builtin_offsetof(type, member)\n')

        for opt in ('-O0', '-O2'):
            cmd = [args.cc, '-std=gnu99', '-D__riscv_xlen=64', opt, '-g',
                   '-fno-builtin', '-fsanitize=address,undefined',
                   '-fno-sanitize-recover=all', '-Wall', '-Wextra', '-Werror',
                   '-Wno-unused-parameter', '-I' + str(shim)]
            cmd += ['-I' + str(p) for p in INCLUDES]
            cmd += [HERE / 'indep_check.c', CODE / 'libs/string.c',
                    '-o', binary]
            print('$', shlex.join(map(str, cmd)), flush=True)
            subprocess.run(cmd, check=True)
            subprocess.run([binary], check=True)

    print('PASS: independent Stride acceptance (-O0/-O2, ASan/UBSan)')


if __name__ == '__main__':
    main()
