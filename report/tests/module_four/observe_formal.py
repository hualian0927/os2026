#!/usr/bin/env python3
"""Read-only GDB observation of the unchanged full kernel's boot failure."""
from pathlib import Path
import importlib.util,re,socket,subprocess,json
HERE=Path(__file__).resolve().parent;ROOT=HERE.parents[2]
s=importlib.util.spec_from_file_location('foundation',HERE.parent/'foundation/run.py')
f=importlib.util.module_from_spec(s);s.loader.exec_module(f)
out=Path((ROOT/'report/evidence/2026-12-04-module-four/current-round.txt').read_text().strip())
image=ROOT/'code/bin'
asm=subprocess.check_output(['riscv64-unknown-elf-objdump','-d','--disassemble=strcpy',str(image/'kernel')],env=f.ENV,text=True)
store=re.search(r'^\s*([0-9a-f]+):.*\bsb\s',asm,re.M).group(1)
with socket.socket() as sock:sock.bind(('127.0.0.1',0));port=sock.getsockname()[1]
with (out/'formal-gdb-qemu.log').open('wb') as log:
    args=f.qemu(image)+['-S','-gdb',f'tcp:127.0.0.1:{port}']
    p=subprocess.Popen(args,env=f.ENV,stdout=log,stderr=subprocess.STDOUT,stdin=subprocess.DEVNULL)
    try:
        gdb=['gdb-multiarch','-q','-nx','-batch']
        commands=[f'file {image/"kernel"}','set architecture riscv:rv64',
            f'target remote 127.0.0.1:{port}',
            'hbreak kern/mm/pmm.c:617','continue',
            'info registers pc stvec satp','p/x boot_pgdir_va[0]',
            f'hbreak *0x{store}','continue','x/i $pc','info registers a5',
            'hbreak *0x80200000','continue',
            'info registers pc sepc scause stval stvec','detach']
        for c in commands:gdb+=['-ex',c]
        f.command(gdb,out/'formal-gdb.log',timeout=15)
        (out/'formal-gdb-commands.json').write_text(json.dumps({'qemu':args,'gdb':gdb},indent=2))
    finally:f.stop(p)
print((out/'formal-gdb.log').read_text())
