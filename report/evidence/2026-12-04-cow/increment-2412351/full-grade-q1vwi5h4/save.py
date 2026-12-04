from pathlib import Path
import sys,shutil
src=Path.cwd();dst=Path(sys.argv[1]);dst.mkdir(exist_ok=True)
files=[*src.glob('.*.log'),src/'.qemu.out',src/'.gdb.in',src/'Makefile',
 src/'kern/test/test_lab5.c',src/'kern/process/proc.c',src/'tools/grade.sh',
 src/'bin/kernel',src/'bin/ucore.img',*src.glob('obj/__user_*.out')]
for f in files:
 if f.is_file():
  target=dst/f.relative_to(src);target.parent.mkdir(parents=True,exist_ok=True);shutil.copyfile(f,target)
