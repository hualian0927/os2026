#!/usr/bin/env python3
"""Real-QEMU printer checks, current Sv39 checks and historical proposals."""
from pathlib import Path
import difflib, hashlib, importlib.util, json, re, tempfile

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
SOURCE = ROOT / 'code'
spec = importlib.util.spec_from_file_location('foundation', HERE.parent/'foundation/run.py')
f = importlib.util.module_from_spec(spec); spec.loader.exec_module(f)
EVIDENCE = ROOT/'report/evidence/2026-12-04-foundation-finish'

def manifest():
    return {str(p.relative_to(SOURCE)): hashlib.sha256(p.read_bytes()).hexdigest()
            for p in SOURCE.rglob('*') if p.is_file()
            and not {'obj','bin'} & set(p.relative_to(SOURCE).parts)}

def check_output(out):
    text = (out/'console.log').read_text()
    expected = re.search(r'PRINTER_EXPECT root_pa=(0x[0-9a-f]+) data_pa=(0x[0-9a-f]+)', text)
    assert expected
    root, data = map(lambda x:int(x,16), expected.groups())
    # The first header is the boot root before page_init. The next two must
    # follow actual satp, despite boot_pgdir_va still naming the original root.
    roots = re.findall(r'Sv39 page table:.*root_pa=(0x[0-9a-f]+)',text)
    assert len(roots)==3 and int(roots[1],16)==root and int(roots[2],16)==root
    requirements = [
        f'L0 leaf VA [0x0000000000000000,0x0000000000001fff] -> PA [0x{data:016x},0x{data+8191:016x}] page=4096 perm=rw-u G=1 A=1 D=1',
        'page=2097152 perm=r-xu', 'page=1073741824 perm=--x-',
        'VA [0x0000003fc0000000,0x0000003fffffffff]',
        'VA [0xffffffc000000000,0xffffffc03fffffff]',
        'VA [0xffffffffc0000000,0xffffffffffffffff]',
        'L0 invalid non-leaf:', 'L2 invalid non-leaf:', 'L1 table unavailable:',
        'L2 misaligned leaf:', 'L2 invalid PTE:', 'L1 table cycle:',
    ]
    for value in requirements: assert text.count(value)>=2, value

def main():
    EVIDENCE.mkdir(exist_ok=True)
    out=Path(tempfile.mkdtemp(prefix='printer-',dir=EVIDENCE))
    before=manifest();summary={'commands':f.COMMANDS,'checks':{}}
    print('Evidence:',out,flush=True)
    try:
        original=(SOURCE/'kern/mm/pmm.c').read_text()
        legacy = original.count('pte_create(page2ppn(page), PTE_U | PTE_V)') == 2
        if legacy:
            candidate=original.replace('pte_create(page2ppn(page), PTE_U | PTE_V)',
                                       'ptd_create(page2ppn(page))')
            assert 'assert(boot_pgdir_va[0] & PTE_U);' in candidate
            (out/'candidate_pmm.c').write_text(candidate)
            (out/'candidate.diff').write_text(''.join(difflib.unified_diff(
                original.splitlines(True),candidate.splitlines(True),fromfile='production/pmm.c',tofile='private/candidate_pmm.c')))
        common=[SOURCE/'kern/mm/default_pmm.c',SOURCE/'kern/trap/trapentry.S']
        for opt in ['-O0','-O2']:
            image=f.build(out/('printer'+opt),HERE/'check.c',common,opt,defines=['-march=rv64gc'])
            summary['checks']['printer'+opt]=f.boot(image,'PRINTER_PASS:')
            check_output(image); print('PASS active Sv39 printer',opt,flush=True)
        cases = [(2,'EXPECTED_ORIGINAL_ASSERT:'),(3,'NONLEAF_HARDWARE_PASS:')] if legacy else [
            (4,'CURRENT_SV39_CHECKS_PASS:'),(3,'NONLEAF_HARDWARE_PASS:')]
        for case, marker in cases:
            defines=['-march=rv64gc',f'-DTEST_CASE={case}']
            if legacy:
                defines += ['-DCANDIDATE','-I'+str(out)]
            image=f.build(out/('candidate-'+str(case)),HERE/'check.c',common,
                defines=defines)
            summary['checks']['candidate-'+str(case)]=f.boot(image,marker)
            print('OBSERVED original assertion rejection' if case==2 else
                  'PASS current Sv39 check / real load-store',flush=True)
    finally:
        summary['source_unchanged_by_tests']=before==manifest()
        (out/'summary.json').write_text(json.dumps(summary,indent=2))
        (EVIDENCE/'printer-latest.txt').write_text(str(out)+'\n')
    assert summary['source_unchanged_by_tests']

if __name__=='__main__': main()
