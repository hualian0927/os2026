#!/usr/bin/env python3
"""Capture visible windows fed by live PTYs; never replay historical logs."""
from pathlib import Path
import hashlib
import json
import os
import shutil
import signal
import socket
import subprocess
import sys
import tempfile
import time

import pexpect
from PyQt5.QtCore import Qt
from PyQt5.QtGui import QFont, QTextCursor
from PyQt5.QtTest import QTest
from PyQt5.QtWidgets import QApplication, QLabel, QTextEdit, QVBoxLayout, QWidget

ROOT = Path(__file__).resolve().parents[2]
PARENT = ROOT / 'report/evidence/2026-12-04-review'
OUT = Path(tempfile.mkdtemp(prefix='live-', dir=PARENT))
SOURCE = OUT / 'source'
shutil.copytree(ROOT / 'code', SOURCE, ignore=shutil.ignore_patterns('obj', 'bin', '__pycache__'))
IMAGE_DIR = ROOT / 'report/images' / OUT.name
IMAGE_DIR.mkdir()
ENV = os.environ.copy()
ENV['PATH'] = '/home/lhl/anaconda3/envs/os2026/bin:' + ENV['PATH']
ENV['TERM'] = 'dumb'
APP = QApplication(sys.argv)
assert APP.platformName() == 'xcb' and APP.screens(), 'A visible X11 window is required'
WIN = QWidget()
WIN.setWindowTitle('Lab5 verification | live process output')
LAYOUT = QVBoxLayout(WIN)
TITLE = QLabel()
LAYOUT.addWidget(TITLE)
VIEW = QTextEdit()
VIEW.setReadOnly(True)
VIEW.setLineWrapMode(QTextEdit.NoWrap)
VIEW.setFont(QFont('DejaVu Sans Mono', 10))
LAYOUT.addWidget(VIEW)
FOOTER = QLabel('Current process output; no log replay or image editing')
LAYOUT.addWidget(FOOTER)
WIN.resize(1700, 1150)
WIN.show()
APP.processEvents()
RECORDS = []


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def run(name, argv, marker=None):
    VIEW.clear()
    TITLE.setText('Live: ' + ' '.join(argv) + ' | QEMU 8.2.2 | actual current source')
    raw = OUT / (name + '.log')
    stream = raw.open('w', buffering=1)

    class Sink:
        def write(self, value):
            stream.write(value)
            VIEW.moveCursor(QTextCursor.End)
            VIEW.insertPlainText(value.replace('\r', ''))
            VIEW.ensureCursorVisible()
            APP.processEvents()

        def flush(self):
            stream.flush()

    child = pexpect.spawn(argv[0], argv[1:], cwd=str(SOURCE), env=ENV,
                          encoding='utf-8', codec_errors='replace', timeout=100,
                          dimensions=(65, 180))
    child.logfile_read = Sink()
    try:
        child.expect_exact(marker) if marker else child.expect(pexpect.EOF)
        if not marker:
            child.close()
            if child.exitstatus != 0:
                raise RuntimeError(name + ' exited ' + str(child.exitstatus))
        APP.processEvents()
        # QEMU's monitor may print one very long K> line. Scroll the live
        # widget back to the actual initialization/result lines, without
        # filtering, replaying or editing the captured process output.
        if marker:
            shown = VIEW.toPlainText()
            position = shown.rfind('memory management:')
            if position >= 0:
                cursor = VIEW.textCursor()
                cursor.setPosition(position)
                VIEW.setTextCursor(cursor)
                VIEW.ensureCursorVisible()
        VIEW.horizontalScrollBar().setValue(0)
        QTest.qWait(200)
        suffix = '-current' if '--user-only' in sys.argv else ''
        dest = IMAGE_DIR / (name + suffix + '.png')
        assert not dest.exists(), 'Do not replace existing image evidence'
        assert WIN.grab().save(str(dest))
        stream.flush()
        RECORDS.append({'command': argv, 'image': str(dest.relative_to(ROOT)),
                        'image_sha256': sha(dest), 'raw': str(raw.relative_to(ROOT)),
                        'raw_prefix_bytes': raw.stat().st_size, 'raw_prefix_sha256': sha(raw),
                        'scope': 'live QWidget receiving actual PTY bytes'})
        print('CAPTURED', name, flush=True)
        if marker:
            child.send('\x01x')  # QEMU's own exit sequence, through make's PTY.
            child.expect(pexpect.EOF)
    finally:
        if child.isalive():
            child.close(force=True)
        stream.close()
        (OUT / 'screenshots.json').write_text(json.dumps(RECORDS, indent=2))


def build(program):
    with (OUT / ('build-' + program + '.log')).open('w') as log:
        subprocess.run(['make', 'build-' + program], cwd=SOURCE, env=ENV,
                       stdout=log, stderr=subprocess.STDOUT, check=True, timeout=90)


try:
    build('hello')
    run('formal-qemu', ['make', 'qemu'], 'init check memory pass.')
    build('cowtest')
    run('formal-cow', ['make', 'qemu'], 'init check memory pass.')
    build('exectest')
    run('formal-exec', ['make', 'qemu'], 'init check memory pass.')
    if '--user-only' not in sys.argv:
        with socket.socket() as sock:
            sock.bind(('127.0.0.1', 1234))
        run('formal-grade', ['make', 'grade', 'GRADE_TMP=' + str(OUT / 'grade-work')])
finally:
    WIN.close()
    (PARENT / 'live-latest.txt').write_text(str(OUT) + '\n')
print('Evidence:', OUT, flush=True)
