#!/usr/bin/env python3
"""Read only the formal failure via the matched ELF and real Trap handler."""
from pathlib import Path
import importlib.util,socket,subprocess,json
HERE=Path(__file__).resolve().parent;ROOT=HERE.parents[2]
s=importlib.util.spec_from_file_location('foundation',HERE.parent/'foundation/run.py')
f=importlib.util.module_from_spec(s);s.loader.exec_module(f)
out=Path((ROOT/'report/evidence/2026-12-04-required-integration/current-round.txt').read_text().strip())
image=ROOT/'code/bin'
with socket.socket() as sock:sock.bind(('127.0.0.1',0));port=sock.getsockname()[1]
args=f.qemu(image)+['-S','-gdb',f'tcp:127.0.0.1:{port}']
with (out/'formal-gdb-qemu.log').open('wb') as log:
    p=subprocess.Popen(args,env=f.ENV,stdout=log,stderr=subprocess.STDOUT,stdin=subprocess.DEVNULL)
    try:
        commands=[f'file {image/"kernel"}','set architecture riscv:rv64',
            f'target remote 127.0.0.1:{port}','hbreak kern/mm/pmm.c:617','continue',
            'info registers pc satp stvec','p/x boot_pgdir_va[0]',
            'p/x ((unsigned long *)(((boot_pgdir_va[0] >> 10) << 12) + va_pa_offset))[0]',
            'hbreak trap','continue','info registers pc sp sepc scause stval stvec',
            'p/x ((struct trapframe *)$a0)->cause','p/x ((struct trapframe *)$a0)->epc',
            'p/x ((struct trapframe *)$a0)->tval','p current','detach']
        gdb=['gdb-multiarch','-q','-nx','-batch']
        for c in commands:gdb+=['-ex',c]
        (out/'formal-gdb-commands.json').write_text(json.dumps({'qemu':args,'gdb':gdb},indent=2))
        f.command(gdb,out/'formal-gdb.log',timeout=15)
    finally:f.stop(p)
print((out/'formal-gdb.log').read_text())
