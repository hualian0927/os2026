#!/usr/bin/env python3
"""Boot the actual cowtest user program in an owned copy of production code."""
from pathlib import Path
import hashlib
import json
import os
import shlex
import shutil
import signal
import subprocess
import tempfile
import time

ROOT = Path(__file__).resolve().parents[3]
PARENT = ROOT / 'report/evidence/2026-12-04-cow/increment-2412351'
QEMU = os.environ.get('LAB5_QEMU', 'qemu-system-riscv64')


def main():
    out = Path(tempfile.mkdtemp(prefix='real-user-', dir=PARENT))
    source = out / 'source'
    shutil.copytree(ROOT / 'code', source,
                    ignore=shutil.ignore_patterns('obj', 'bin', '.git', '__pycache__'))
    hashes = {str(p.relative_to(source)): hashlib.sha256(p.read_bytes()).hexdigest()
              for p in source.rglob('*') if p.is_file()}
    (out / 'source.json').write_text(json.dumps(hashes, indent=2))
    env = os.environ.copy()
    env['PATH'] = '/home/lhl/anaconda3/envs/os2026/bin:' + env['PATH']
    build = ['make', 'build-cowtest']
    print('Evidence:', out, flush=True)
    with (out / 'build.log').open('wb') as log:
        log.write(('$ ' + shlex.join(build) + '\n').encode())
        log.flush()
        subprocess.run(build, cwd=source, env=env, stdout=log,
                       stderr=subprocess.STDOUT, check=True, timeout=90)
    cmd = [QEMU, '-machine', 'virt', '-m', '128M', '-nographic',
           '-bios', 'default', '-kernel', 'bin/ucore.img', '-monitor', 'none']
    markers = ['COW USER PASS: parent/child writes, repeated fork, real AMO',
               'COW USER PASS: kernel wait copyout isolation, bad pointer preserves child',
               'COW USER PASS: genuine read-only and unmapped writes remain denied',
               'cowtest pass.', 'init check memory pass.']
    timed_out = False
    with (out / 'console.log').open('wb') as log:
        p = subprocess.Popen(cmd, cwd=source, env=env, stdin=subprocess.DEVNULL,
                             stdout=log, stderr=subprocess.STDOUT, start_new_session=True)
        try:
            deadline = time.monotonic() + 30
            while True:
                text = (out / 'console.log').read_text(errors='replace')
                if all(m in text for m in markers) or 'kernel panic' in text or p.poll() is not None:
                    break
                if time.monotonic() >= deadline:
                    timed_out = True
                    break
                time.sleep(.05)
        finally:
            if p.poll() is None:
                os.killpg(p.pid, signal.SIGTERM)
            p.wait(timeout=5)
    text = (out / 'console.log').read_text(errors='replace')
    version = subprocess.check_output([QEMU, '--version'], env=env, text=True).splitlines()[0]
    result = {'build': build, 'command': cmd, 'qemu': version,
              'markers': {m: m in text for m in markers}, 'timeout': timed_out,
              'test_fixtures': False,
              'passed': not timed_out and all(m in text for m in markers)
                        and 'kernel panic' not in text}
    (out / 'summary.json').write_text(json.dumps(result, indent=2))
    (PARENT / 'real-user-latest.txt').write_text(str(out) + '\n')
    print(json.dumps(result, indent=2), flush=True)
    if not result['passed']:
        raise SystemExit(1)


if __name__ == '__main__':
    main()
