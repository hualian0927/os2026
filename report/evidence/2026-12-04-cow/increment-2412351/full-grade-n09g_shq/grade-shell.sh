#!/bin/sh
/bin/sh "$@"
result=$?
python3 /home/lhl/os2026-lab5/report/evidence/2026-12-04-cow/increment-2412351/full-grade-n09g_shq/save.py /home/lhl/os2026-lab5/report/evidence/2026-12-04-cow/increment-2412351/full-grade-n09g_shq/archive
exit "$result"
