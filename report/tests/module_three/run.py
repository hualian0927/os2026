#!/usr/bin/env python3
"""QEMU metadata tests on real module-three functions and real allocators."""
from pathlib import Path
import importlib.util,hashlib,json,tempfile,subprocess
HERE=Path(__file__).resolve().parent
ROOT=HERE.parents[2];SOURCE=ROOT/'code'
s=importlib.util.spec_from_file_location('foundation',HERE.parent/'foundation/run.py')
f=importlib.util.module_from_spec(s);s.loader.exec_module(f)
def manifest():
    return {str(p.relative_to(SOURCE)):hashlib.sha256(p.read_bytes()).hexdigest()
            for p in SOURCE.rglob('*') if p.is_file() and not {'obj','bin'}&set(p.relative_to(SOURCE).parts)}
def main():
    parent=ROOT/'report/evidence/2026-12-04-module-three';parent.mkdir(exist_ok=True)
    out=Path(tempfile.mkdtemp(prefix='checks-',dir=parent));print('Evidence:',out,flush=True)
    before=manifest();summary={'commands':f.COMMANDS,'results':{}}
    try:
        with (out/'hello-build.log').open('w') as log:
            cmd=['make','-B','obj/__user_hello.out'];f.COMMANDS.append(cmd)
            subprocess.run(cmd,cwd=SOURCE,env=f.ENV,stdout=log,stderr=subprocess.STDOUT,check=True,timeout=90)
        blob=out/'hello.S';blob.write_text('.section .rodata\n.globl _binary_obj___user_hello_out_start\n'
            '_binary_obj___user_hello_out_start:\n.incbin "'+str(SOURCE/'obj/__user_hello.out')+'"\n'
            '.globl _binary_obj___user_hello_out_size\n.set _binary_obj___user_hello_out_size, .-_binary_obj___user_hello_out_start\n')
        command=f.command
        def wrap(argv,log,timeout=40):
            if str(argv[0])=='riscv64-unknown-elf-ld':
                argv=[*argv,'--wrap=kmalloc','--wrap=kfree','--wrap=schedule']
            return command(argv,log,timeout)
        f.command=wrap
        extra=[HERE/'pmm_driver.c',SOURCE/'kern/mm/default_pmm.c',SOURCE/'kern/mm/vmm.c',
               SOURCE/'kern/mm/kmalloc.c',SOURCE/'kern/schedule/sched.c',SOURCE/'libs/hash.c',
               SOURCE/'kern/process/entry.S',SOURCE/'kern/process/switch.S',
               SOURCE/'kern/trap/trapentry.S',SOURCE/'tools/test_lab5.c',blob]
        for opt in ['-O0','-O2']:
            image=f.build(out/('module-three'+opt),HERE/'check.c',extra,opt,
                defines=['-march=rv64gc','-DLAB5_COW=0','-I'+str(SOURCE/'kern/process')])
            summary['results'][opt]=f.boot(image,'MODULE_THREE_PASS:',timeout=15)
            print('PASS actual module three and allocators',opt,flush=True)
    except Exception as exc:summary['error']=str(exc);raise
    finally:
        summary['source_unchanged_by_tests']=before==manifest()
        (out/'summary.json').write_text(json.dumps(summary,indent=2));(parent/'latest.txt').write_text(str(out)+'\n')
    assert summary['source_unchanged_by_tests']
if __name__=='__main__':main()
