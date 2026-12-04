#!/usr/bin/env python3
"""Reproduce the two actual exit_range regressions without process backends."""
from pathlib import Path
import hashlib,importlib.util,json,tempfile
HERE=Path(__file__).resolve().parent;ROOT=HERE.parents[2];SOURCE=ROOT/'code'
s=importlib.util.spec_from_file_location('foundation',HERE.parent/'foundation/run.py')
f=importlib.util.module_from_spec(s);s.loader.exec_module(f)
def main():
    parent=ROOT/'report/evidence/2026-12-04-module-three';parent.mkdir(exist_ok=True)
    out=Path(tempfile.mkdtemp(prefix='exit-checks-',dir=parent));print('Evidence:',out,flush=True)
    paths=['kern/mm/pmm.c','kern/mm/default_pmm.c','kern/trap/trapentry.S']
    before={p:hashlib.sha256((SOURCE/p).read_bytes()).hexdigest() for p in paths}
    summary={'commands':f.COMMANDS,'results':{}}
    try:
        for case in range(2):
            image=f.build(out/str(case),HERE/'exit_range_probe.c',
                [SOURCE/'kern/mm/default_pmm.c',SOURCE/'kern/trap/trapentry.S'],
                defines=['-march=rv64gc',f'-DPROBE_CASE={case}'])
            summary['results'][str(case)]=f.boot(image,'EXIT_RANGE_PASS')
            print('PASS actual exit_range',case,flush=True)
    finally:
        summary['source_unchanged_by_tests']=before=={p:hashlib.sha256((SOURCE/p).read_bytes()).hexdigest() for p in paths}
        (out/'summary.json').write_text(json.dumps(summary,indent=2))
    assert summary['source_unchanged_by_tests']
if __name__=='__main__':main()
