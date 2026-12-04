#!/usr/bin/env python3
"""Run original injection/scoring in an owned copy; archive before cleanup."""
from pathlib import Path
import os,sys,subprocess,tempfile,shutil,json,signal,socket,re,shlex
ROOT=Path(__file__).resolve().parents[3]
PARENT=ROOT/'report/evidence/2026-12-04-cow/increment-2412351'
out=Path(tempfile.mkdtemp(prefix='full-grade-',dir=PARENT))
source=out/'source';work=out/'grade-work';archive=out/'archive'
shutil.copytree(ROOT/'code',source,ignore=shutil.ignore_patterns('obj','bin','.git','__pycache__'))
with socket.socket() as sock:sock.bind(('127.0.0.1',1234))
save=out/'save.py';save.write_text('''from pathlib import Path
import sys,shutil
src=Path.cwd();dst=Path(sys.argv[1]);dst.mkdir(exist_ok=True)
files=[*src.glob('.*.log'),src/'.qemu.out',src/'.gdb.in',src/'Makefile',
 src/'kern/test/test_lab5.c',src/'kern/process/proc.c',src/'tools/grade.sh',
 src/'bin/kernel',src/'bin/ucore.img',*src.glob('obj/__user_*.out')]
for f in files:
 if f.is_file():
  target=dst/f.relative_to(src);target.parent.mkdir(parents=True,exist_ok=True);shutil.copyfile(f,target)
''')
shell=out/'grade-shell.sh';shell.write_text('#!/bin/sh\n/bin/sh "$@"\nresult=$?\npython3 '+shlex.quote(str(save))+' '+shlex.quote(str(archive))+'\nexit "$result"\n');shell.chmod(0o755)
env=os.environ.copy();env['PATH']='/home/lhl/anaconda3/envs/os2026/bin:'+env['PATH']
qemu=os.environ.get('LAB5_QEMU','qemu-system-riscv64')
version=subprocess.check_output([qemu,'--version'],env=env,text=True).splitlines()[0]
cmd=['make','grade','GRADE_TMP='+str(work),'QEMU='+qemu,'SH='+str(shell)]
print('Evidence:',out,flush=True)
with (out/'grade.log').open('wb') as log:
    log.write(('$ '+shlex.join(cmd)+'\n').encode());log.flush()
    p=subprocess.Popen(cmd,cwd=source,env=env,stdout=log,stderr=subprocess.STDOUT,start_new_session=True)
    timed=False
    try:p.wait(timeout=120)
    except subprocess.TimeoutExpired:timed=True;os.killpg(p.pid,signal.SIGTERM);p.wait(timeout=3)
    finally:
        try:os.killpg(p.pid,signal.SIGTERM)
        except ProcessLookupError:pass
text=(out/'grade.log').read_text(errors='replace');score=re.search(r'Total Score: (\d+)/(\d+)',text)
result={'command':cmd,'exit_code':p.returncode,'timeout':timed,'score':score.group(0) if score else None,
        'qemu':version,'original_criteria':True,'console_logs':len(list(archive.glob('.*.log')))}
(out/'summary.json').write_text(json.dumps(result,indent=2));(PARENT/'full-grade-latest.txt').write_text(str(out)+'\n')
print(json.dumps(result,indent=2),flush=True)
if p.returncode or timed or not score or score.group(1)!=score.group(2):
    print(text[-3000:]);sys.exit(1)
