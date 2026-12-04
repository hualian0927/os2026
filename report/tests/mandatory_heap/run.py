#!/usr/bin/env python3
from pathlib import Path
import importlib.util,json,tempfile
HERE=Path(__file__).resolve().parent;ROOT=HERE.parents[2];SOURCE=ROOT/'code'
s=importlib.util.spec_from_file_location('foundation',HERE.parent/'foundation/run.py')
f=importlib.util.module_from_spec(s);s.loader.exec_module(f)
round_dir=Path((ROOT/'report/evidence/2026-12-04-cow-gate/current-round.txt').read_text().strip())
out=Path(tempfile.mkdtemp(prefix='heap-checks-',dir=round_dir));results={}
print('Evidence:',out,flush=True)
try:
    for name,allocator in [('before',round_dir/'kmalloc-before.c'),('after',SOURCE/'kern/mm/kmalloc.c')]:
        for opt in (['-O2'] if name=='before' else ['-O0','-O2']):
            image=f.build(out/(name+opt),HERE/'check.c',
                [allocator,SOURCE/'kern/mm/default_pmm.c',SOURCE/'kern/trap/trapentry.S'],opt,defines=['-march=rv64gc'])
            results[name+opt]=f.boot(image,'MANDATORY_HEAP_FAIL' if name=='before' else 'MANDATORY_HEAP_PASS',timeout=15)
            print('OBSERVED old arena-retention failure' if name=='before' else 'PASS actual heap reclamation',opt,flush=True)
finally:
    (out/'summary.json').write_text(json.dumps({'results':results,'commands':f.COMMANDS},indent=2))
    (round_dir/'heap-latest.txt').write_text(str(out)+'\n')
