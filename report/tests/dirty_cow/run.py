#!/usr/bin/env python3
"""Controlled stale-pin error/fix using actual teaching-kernel page mappings."""
from pathlib import Path
import hashlib
import importlib.util
import json
import tempfile
import subprocess

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
SOURCE = ROOT / 'code'
spec = importlib.util.spec_from_file_location('foundation', HERE.parent / 'foundation/run.py')
f = importlib.util.module_from_spec(spec)
spec.loader.exec_module(f)

def main():
    parent = ROOT / 'report/evidence/2026-12-04-final'
    parent.mkdir(exist_ok=True)
    out = Path(tempfile.mkdtemp(prefix='dirty-cow-', dir=parent))
    print('Evidence:', out, flush=True)
    extra = [HERE.parent / 'cow/pmm_driver.c', SOURCE / 'kern/mm/default_pmm.c',
             SOURCE / 'kern/mm/vmm.c', SOURCE / 'kern/mm/kmalloc.c',
             SOURCE / 'kern/schedule/sched.c', SOURCE / 'libs/hash.c',
             SOURCE / 'kern/process/entry.S', SOURCE / 'kern/process/switch.S',
             SOURCE / 'kern/trap/trapentry.S']
    before = {str(p.relative_to(SOURCE)): hashlib.sha256(p.read_bytes()).hexdigest()
              for p in SOURCE.rglob('*') if p.is_file() and not {'obj', 'bin'} & set(p.relative_to(SOURCE).parts)}
    result = {'scope': 'deterministic teaching-kernel counterexample; not Linux CVE reproduction',
              'commands': f.COMMANDS, 'results': {}}
    try:
        # proc_init retains init_main/user_main, which refer to the linked ELF.
        # Embed the real hello ELF as data; do not supply dummy linker symbols.
        with (out / 'hello-build.log').open('w') as log:
            subprocess.run(['make', '-B', 'obj/__user_hello.out'], cwd=SOURCE,
                           env=f.ENV, stdout=log, stderr=subprocess.STDOUT,
                           timeout=60, check=True)
        blob = out / 'hello.S'
        blob.write_text('.section .rodata\n.globl _binary_obj___user_hello_out_start\n'
                        '_binary_obj___user_hello_out_start:\n.incbin "' +
                        str(SOURCE / 'obj/__user_hello.out') + '"\n'
                        '.globl _binary_obj___user_hello_out_size\n'
                        '.set _binary_obj___user_hello_out_size, .-_binary_obj___user_hello_out_start\n')
        extra.append(blob)
        for opt in ['-O0', '-O2']:
            image = f.build(out / ('dirty-cow' + opt), HERE / 'check.c', extra, opt,
                            defines=['-march=rv64gc'])
            result['results'][opt] = f.boot(image, 'DIRTY_COW_CHECK_PASS:', timeout=8)
            print('PASS controlled stale-pin error, actual checked-copy fix, true RO', opt, flush=True)
    finally:
        after = {str(p.relative_to(SOURCE)): hashlib.sha256(p.read_bytes()).hexdigest()
                 for p in SOURCE.rglob('*') if p.is_file() and not {'obj', 'bin'} & set(p.relative_to(SOURCE).parts)}
        result['source_unchanged'] = before == after
        (out / 'summary.json').write_text(json.dumps(result, indent=2))
        (parent / 'dirty-cow-latest.txt').write_text(str(out) + '\n')
    assert result['source_unchanged']

if __name__ == '__main__':
    main()
