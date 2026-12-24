#!/usr/bin/env python3
"""Build staged Lab6 kernels and collect real QEMU scheduling events."""

import argparse
from concurrent.futures import ThreadPoolExecutor
import json
from pathlib import Path
import shlex
import shutil
import subprocess
from tempfile import TemporaryDirectory
import time

from analyze import analyze_directory

HERE = Path(__file__).resolve().parent
SOURCE = HERE.parents[2] / "code"
POLICIES = ("rr", "stride", "fcfs", "sjf")
CASES = ("simultaneous", "staggered", "mixed", "blocking")
SCHED_NAMES = ("RR_scheduler", "stride_scheduler", "fcfs_scheduler", "sjf_scheduler")


def replace(path, anchor, replacement):
    text = path.read_text()
    if text.count(anchor) != 1:
        raise ValueError(f"{path}: anchor missing or ambiguous: {anchor!r}")
    path.write_text(text.replace(anchor, replacement))


def stage(work):
    shutil.copytree(SOURCE, work, ignore=shutil.ignore_patterns("obj", "bin", ".git"))
    for source, target in [
        ("bench.c", "kern/schedule/ch1_bench.c"),
        ("bench.h", "libs/ch1_bench.h"),
        ("workloads.h", "libs/ch1_workloads.h"),
        ("workload.c", "libs/ch1_workload_body.h"),
    ]:
        shutil.copyfile(HERE / source, work / target)
    for index, name in enumerate(CASES):
        (work / "user" / f"ch1_{name}.c").write_text(
            f"#define CH1_CASE {index}\n#include <ch1_workload_body.h>\n"
        )

    sched = work / "kern/schedule/sched.c"
    proc = work / "kern/process/proc.c"
    irq = work / "kern/trap/trap.c"
    syscall = work / "kern/syscall/syscall.c"
    for file in (sched, proc, irq, syscall):
        file.write_text("#include <ch1_bench.h>\n" + file.read_text())

    replace(sched, "        sched_class->enqueue(rq, proc);",
            "        sched_class->enqueue(rq, proc);\n        ch1_queue('E', proc);")
    replace(sched, "    sched_class->dequeue(rq, proc);",
            "    sched_class->dequeue(rq, proc);\n    ch1_queue('D', proc);")
    replace(sched, "        proc_run(next);",
            "        ch1_switch(current, next);\n        proc_run(next);")
    replace(proc, "    set_links(proc);\n    wakeup_proc(proc);",
            "    set_links(proc);\n    if (!ch1_hold_child(proc)) {\n        wakeup_proc(proc);\n    }")
    replace(proc, "    assert(current->parent != NULL && initproc != NULL);",
            "    assert(current->parent != NULL && initproc != NULL);\n    ch1_finish(current);")
    replace(proc, '    cprintf("init check memory pass.\\n");',
            '    cprintf("init check memory pass.\\n");\n'
            '    ch1_report(free_pages_store, nr_free_pages(), nr_process);')
    replace(irq, "        ticks++;", "        ticks++;\n        ch1_tick();")
    replace(syscall, "#include <ch1_bench.h>",
            "#include <ch1_bench.h>\n#include <ch1_workloads.h>")
    replace(syscall, "    [SYS_lab6_set_priority]  sys_lab6_set_priority,",
            "    [SYS_lab6_set_priority]  sys_lab6_set_priority,\n    [SYS_CH1_BENCH] ch1_control,")

    for relative in ("kern/schedule/default_sched.c", "kern/schedule/default_sched_stride.c",
                     "kern/schedule/nonpreemptive_sched.c"):
        if (SOURCE / relative).read_bytes() != (work / relative).read_bytes():
            raise ValueError(f"Staging changed a policy implementation: {relative}")


def record(output, command):
    output.write(("$ " + shlex.join(command) + "\n").encode())
    output.flush()


def boot(work, destination, policy):
    command = ["qemu-system-riscv64", "-machine", "virt", "-m", "128M", "-smp", "1",
               "-nographic", "-bios", "default", "-kernel", "bin/ucore.img", "-monitor", "none",
               "-icount", "shift=3,align=off,sleep=off"]
    with destination.open("wb") as log:
        record(log, command)
        with subprocess.Popen(command, cwd=work, stdin=subprocess.PIPE,
                              stdout=log, stderr=subprocess.STDOUT) as guest:
            try:
                deadline = time.monotonic() + 35
                while time.monotonic() < deadline:
                    trace = destination.read_text(errors="replace")
                    if ("Welcome to the kernel debug monitor!!" in trace
                            or "kernel panic" in trace or guest.poll() is not None):
                        break
                    time.sleep(0.03)
            finally:
                if guest.poll() is None:
                    guest.terminate()
                try:
                    guest.wait(timeout=3)
                except subprocess.TimeoutExpired:
                    guest.kill()
                    guest.wait(timeout=3)

    name = SCHED_NAMES[POLICIES.index(policy)]
    if ("kernel panic" in trace or "user panic" in trace or f"sched class: {name}" not in trace
            or "CH1 RESOURCES " not in trace or "init check memory pass." not in trace
            or "Welcome to the kernel debug monitor!!" not in trace):
        raise RuntimeError(f"Guest did not complete: {destination}")


def run_policy(policy, scratch, output, repetitions, cases):
    work = scratch / policy
    stage(work)
    for case in cases:
        build = ["make", "-j4", f"build-ch1_{case}", f"SCHED={policy}"]
        with (output / f"{policy}-{case}-build.log").open("wb") as log:
            record(log, build)
            subprocess.run(build, cwd=work, stdout=log, stderr=subprocess.STDOUT,
                           check=True, timeout=90)
        for run in range(1, repetitions + 1):
            boot(work, output / f"{policy}-{case}-{run}.log", policy)
        print(f"{policy} {case}: {repetitions} QEMU runs passed", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, required=True, help="new directory for logs and results")
    parser.add_argument("--repetitions", type=int, default=3)
    parser.add_argument("--case", choices=CASES, action="append")
    parser.add_argument("--policy", choices=POLICIES, action="append")
    args = parser.parse_args()
    if args.repetitions < 1:
        parser.error("--repetitions must be positive")

    output = args.output.resolve()
    output.mkdir(parents=True)
    tools = ("qemu-system-riscv64", "riscv64-unknown-elf-gcc", "make")
    versions = {tool: subprocess.check_output([tool, "--version"], text=True).splitlines()[0]
                for tool in tools}
    (output / "environment.json").write_text(json.dumps(versions, indent=2) + "\n")
    cases = args.case or CASES
    policies = args.policy or POLICIES
    with TemporaryDirectory(prefix="lab6-challenge1-") as temp:
        with ThreadPoolExecutor(max_workers=len(policies)) as workers:
            runs = [workers.submit(run_policy, policy, Path(temp), output, args.repetitions, cases)
                    for policy in policies]
            for run in runs:
                run.result()
    analyze_directory(output)


if __name__ == "__main__":
    main()
