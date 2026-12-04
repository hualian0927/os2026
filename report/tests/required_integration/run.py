#!/usr/bin/env python3
"""Invoke unmodified formal make/qemu/grade, retain evidence and owned processes."""
from pathlib import Path
import os,subprocess,signal,time,json,shlex,socket
ROOT=Path(__file__).resolve().parents[3]
OUT=Path((ROOT/'report/evidence/2026-12-04-required-integration/current-round.txt').read_text().strip())
ENV=os.environ.copy();ENV['PATH']='/home/lhl/anaconda3/envs/os2026/bin:'+ENV.get('PATH','')
results={}
def run(name,cmd,timeout):
    print('RUN',name,shlex.join(cmd),flush=True)
    start=time.monotonic();timed=False
    with (OUT/(name+'.log')).open('wb') as log:
        log.write(('$ '+shlex.join(cmd)+'\n').encode());log.flush()
        p=subprocess.Popen(cmd,cwd=ROOT/'code',env=ENV,stdout=log,stderr=subprocess.STDOUT,start_new_session=True)
        try:p.wait(timeout=timeout)
        except subprocess.TimeoutExpired:
            timed=True;os.killpg(p.pid,signal.SIGTERM)
            try:p.wait(timeout=3)
            except subprocess.TimeoutExpired:os.killpg(p.pid,signal.SIGKILL);p.wait()
        # Clean descendants in our private process group, including shell-launched QEMU/GDB.
        try:os.killpg(p.pid,signal.SIGTERM)
        except ProcessLookupError:pass
    result={'command':cmd,'returncode':p.returncode,'timeout':timed,'elapsed_seconds':round(time.monotonic()-start,3)}
    results[name]=result;(OUT/'formal-results.json').write_text(json.dumps(results,indent=2));print(name,result,flush=True)
    return result
import sys
if '--after' in sys.argv:
    OUT=OUT/'after-startup-adaptation';OUT.mkdir(exist_ok=True)
run('make-clean',['make','clean'],30)
run('make',['make','-j2'],90)
run('make-qemu',['make','qemu'],6)
with socket.socket() as sock:
    try:sock.bind(('127.0.0.1',1234));available=True
    except OSError:available=False
if available:run('make-grade',['make','grade','GRADE_TMP='+str(OUT/'grade-work')],90)
else:
    results['make-grade']={'not_run':'Original fixed GDB port 1234 is occupied; do not disturb its owner'}
    (OUT/'formal-results.json').write_text(json.dumps(results,indent=2))
print('Evidence:',OUT,flush=True)
