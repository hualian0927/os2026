#!/usr/bin/env python3
"""Compile actual module-two C with explicit host architecture/dependency shims."""
from pathlib import Path
import argparse
import hashlib
import json
import os
import platform
import shlex
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
SOURCE = HERE.parents[2] / 'code'
EVIDENCE = HERE.parents[1] / 'evidence' / '2026-11-30-module-two'
INCLUDES = ['libs', 'kern/mm', 'kern/driver', 'kern/debug', 'kern/trap',
            'kern/sync', 'kern/process', 'kern/schedule']


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--zig', type=Path, help='Optional Zig binary for RV64 object verification')
    args = parser.parse_args()
    EVIDENCE.mkdir(parents=True, exist_ok=True)
    output = Path(tempfile.mkdtemp(prefix='run-', dir=EVIDENCE))
    before = {str(p.relative_to(SOURCE)): digest(p) for p in SOURCE.rglob('*') if p.is_file()}
    summary = {'platform': platform.platform(), 'scope': 'host logic, simulated hardware/dependencies',
               'production_before': before, 'checks': []}
    print(f'Evidence: {output}', flush=True)

    def run(cmd, log):
        with (output / log).open('a') as stream:
            stream.write('$ ' + shlex.join(map(str, cmd)) + '\n')
            stream.flush()
            result = subprocess.run(list(map(str, cmd)), stdout=stream, stderr=subprocess.STDOUT, timeout=120)
        if result.returncode:
            raise RuntimeError(f'{log}: exit {result.returncode}')

    try:
        with tempfile.TemporaryDirectory(prefix='lab5-module-two-') as temporary:
            work = Path(temporary)
            proc = (SOURCE / 'kern/process/proc.c').read_text()
            fence = 'asm volatile("fence.i" ::: "memory");'
            assert proc.count(fence) == 1
            (work / 'proc-under-test.c').write_text(proc.replace(fence, '/* host: no instruction-cache CSR */'))
            for opt in ['-O0', '-O2']:
                binary = work / f'check{opt}'
                flags = ['-std=gnu99', '-D__riscv_xlen=64', '-fno-builtin', '-g', opt,
                         '-ffunction-sections', '-fdata-sections', '-fsanitize=address,undefined',
                         '-fno-omit-frame-pointer', '-fno-sanitize-recover=all', '-Wall', '-Wno-unused', '-Wno-switch-bool']
                flags += ['-I' + str(work), '-I' + str(HERE / 'shim')]
                flags += ['-I' + str(SOURCE / p) for p in INCLUDES]
                linker = '-Wl,-dead_strip' if platform.system() == 'Darwin' else '-Wl,--gc-sections'
                run([os.environ.get('CC', 'clang'), *flags, HERE / 'check.c', SOURCE / 'libs/string.c', linker, '-o', binary], f'build{opt}.log')
                for case, extra in [('logic', []), ('interrupted-wait', ['killed']), ('exec-handoff', ['sret'])]:
                    run([binary, *extra], f'{case}{opt}.log')
                    summary['checks'].append({'case': case, 'opt': opt, 'result': 'PASS'})
            # Run the original injector, leaving its assertions/points untouched.
            private = work / 'grading-copy'
            shutil.copytree(SOURCE, private)
            run(['python3', SOURCE / 'tools/inject.py', private], 'original-injector.log')
            summary['checks'].append({'case': 'original grading injector', 'result': 'PASS'})
            if args.zig:
                for opt in ['-O0', '-O2']:
                    target = output / f'proc{opt}.o'
                    run([args.zig.resolve(), 'cc', '-target', 'riscv64-freestanding', '-mcpu=generic_rv64+m+a+f+d+c',
                         '-mcmodel=medany', '-ffreestanding', '-nostdinc', '-fno-builtin', '-std=gnu99',
                         '-Wall', '-Wno-unused', '-g', opt,
                         *['-I' + str(SOURCE / p) for p in INCLUDES],
                         '-c', SOURCE / 'kern/process/proc.c', '-o', target], f'rv64{opt}.log')
                    summary['checks'].append({'case': 'RV64 production object', 'opt': opt, 'result': 'PASS', 'sha256': digest(target)})
                    target.unlink()  # Rebuildable objects are not delivery evidence.
        summary['production_unchanged_by_tests'] = before == {
            str(p.relative_to(SOURCE)): digest(p) for p in SOURCE.rglob('*') if p.is_file()}
        assert summary['production_unchanged_by_tests']
        summary['status'] = 'PASS'
    except Exception as error:
        summary['status'] = 'FAIL'
        summary['error'] = str(error)
        raise
    finally:
        summary['test_sources'] = {str(p.relative_to(HERE)): digest(p)
                                   for p in HERE.rglob('*') if p.is_file() and '__pycache__' not in p.parts}
        (output / 'summary.json').write_text(json.dumps(summary, ensure_ascii=False, indent=2) + '\n')
        (EVIDENCE / 'latest.txt').write_text(output.name + '\n')
    print('PASS:', len(summary['checks']), 'checks; production unchanged by tests')


if __name__ == '__main__':
    main()
