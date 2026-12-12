#!/usr/bin/env python3
"""Build and run two isolated Lab6 images using the actual kernel scheduler."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shlex
import shutil
import subprocess
import tempfile
import time
import traceback
from zipfile import ZipFile


HERE = Path(__file__).resolve().parent
LAB = HERE.parents[2]
SOURCE = LAB / "code"


def tree_manifest(root):
    return {
        path.relative_to(root).as_posix(): hashlib.sha256(path.read_bytes()).hexdigest()
        for path in sorted(root.rglob("*"))
        if path.is_file() and path.relative_to(root).parts[0] not in ("bin", "obj", ".git")
    }


def found_once(source, before, after):
    assert source.count(before) == 1, before
    return source.replace(before, after)


def insert(path, before, after):
    original = path.read_text()
    path.write_text(found_once(original, before, after))


def add_probe(work):
    for name in ("rr_a_probe.h", "rr_a_probe.c"):
        shutil.copyfile(HERE / name, work / "kern/init" / name)
    shutil.copyfile(HERE / "rr_a_workload.c", work / "user/rr_a_workload.c")
    shutil.copyfile(work / "tools/test_lab6.c", work / "kern/init/rr_a_original_tests.c")

    makefile = work / "Makefile"
    anchor = "KINCLUDE\t+= kern/debug/"
    insert(makefile, anchor, "KINCLUDE\t+= kern/init/\n" + anchor)

    init = work / "kern/init/init.c"
    proc = work / "kern/process/proc.c"
    sched = work / "kern/schedule/sched.c"
    trap = work / "kern/trap/trap.c"
    for path in (init, proc, sched, trap):
        source = path.read_text()
        path.write_text("#include <rr_a_probe.h>\n" + source)

    anchor = "    intr_enable(); // enable irq interrupt"
    insert(init, anchor, "    rr_a_boot_ready();\n" + anchor)

    insert(proc, "    return proc;\n}\n\n// set_proc_name",
           "    rr_a_pcb(proc);\n    return proc;\n}\n\n// set_proc_name")
    insert(proc, "    current = idleproc;", "    current = idleproc;\n    rr_a_idle();")
    insert(proc, "    size_t free_pages_store = nr_free_pages();",
           "    rr_a_kernel_threads();\n    size_t free_pages_store = nr_free_pages();")
    insert(proc, '    cprintf("init check memory pass.\\n");',
           '    cprintf("init check memory pass.\\n");\n'
           "    rr_a_resources(free_pages_store, nr_free_pages(), nr_process);")

    insert(sched, "    sched_class->init(rq);", "    sched_class->init(rq);\n    rr_a_early(rq);")
    insert(sched, "void sched_class_proc_tick(struct proc_struct *proc)\n{",
           "void sched_class_proc_tick(struct proc_struct *proc)\n{\n    rr_a_forward(proc);")
    insert(sched, "    struct proc_struct *next = sched_class_pick_next();",
           "    struct proc_struct *probe_head = rr_a_head(rq);\n"
           "    struct proc_struct *next = sched_class_pick_next();")
    insert(sched, "    next->runs++;",
           "    rr_a_selected(rq, probe_head, next);\n    next->runs++;")

    insert(trap, "        trap_dispatch(tf);\n\n        current->tf = otf;",
           "        struct proc_struct *probe_owner = current;\n"
           "        int probe_old_slice = current->time_slice;\n"
           "        trap_dispatch(tf);\n"
           "        rr_a_after_dispatch(probe_owner, tf, probe_old_slice);\n\n"
           "        current->tf = otf;")
    insert(trap, "            if (current->need_resched)\n            {\n                schedule();",
           "            if (current->need_resched)\n            {\n"
           "                rr_a_user_point(tf);\n                schedule();")

    assert (work / "kern/init/rr_a_original_tests.c").read_bytes() == (
        SOURCE / "tools/test_lab6.c").read_bytes()
    assert (work / "kern/schedule/default_sched.c").read_bytes() == (
        SOURCE / "kern/schedule/default_sched.c").read_bytes()


def log_command(output, command):
    output.write(("$ " + shlex.join(command) + "\n").encode())
    output.flush()


def build(work, target, logs):
    image = ["make", "-j4", "build-" + target]
    nm = ["riscv64-unknown-elf-nm", "bin/kernel"]
    with (logs / f"{target}-build.log").open("wb") as log:
        log_command(log, image)
        subprocess.run(image, cwd=work, stdout=log, stderr=subprocess.STDOUT,
                       timeout=90, check=True)
        log_command(log, nm)
        symbols = subprocess.check_output(nm, cwd=work, text=True)
        for line in symbols.splitlines():
            if any(term in line for term in ("sched_class", "RR_", "test_lab6_", "rr_a_")):
                log.write((line + "\n").encode())
        assert "default_sched_class" in symbols and "RR_proc_tick" in symbols
        assert "stride_sched_class" not in symbols and "test_lab6_stride_scheduler" not in symbols
        assert ("test_lab6_rr_scheduler" in symbols) == (target == "rr_a_workload")
    return hashlib.sha256((work / "bin/ucore.img").read_bytes()).hexdigest()


def boot(work, target, logs, final_marker):
    qemu = ["qemu-system-riscv64", "-machine", "virt", "-m", "128M", "-smp", "1",
            "-nographic", "-bios", "default", "-kernel", "bin/ucore.img", "-monitor", "none"]
    if target == "rr_a_workload":
        qemu += ["-icount", "shift=3,align=off,sleep=off"]
    log_path = logs / f"{target}-qemu.log"
    with log_path.open("wb") as log:
        log_command(log, qemu)
        guest = subprocess.Popen(qemu, cwd=work, stdin=subprocess.PIPE,
                                 stdout=log, stderr=subprocess.STDOUT)
        try:
            deadline = time.monotonic() + 30
            while time.monotonic() < deadline:
                trace = log_path.read_text(errors="replace")
                if final_marker in trace or "kernel panic" in trace or guest.poll() is not None:
                    break
                time.sleep(0.04)
            assert final_marker in trace and "kernel panic" not in trace, log_path
        finally:
            if guest.poll() is None:
                guest.terminate()
            try:
                guest.wait(timeout=3)
            except subprocess.TimeoutExpired:
                guest.kill()
                guest.wait(timeout=3)
            guest.stdin.close()
    return trace


def analyze(trace):
    markers = (
        "[Test RR Scheduler] PASS", "RR-QUEUE PASS", "RR-VECTOR early",
        "RR-NO-CURRENT PASS ticks=2 forwarded=0", "RR-IDLE PASS", "RR-SIE EMPTY PASS",
        "RR-BOOT PASS", "RR-KERNEL-TIMER PASS", "RR-KTHREAD PASS order=A0,B0,A1,B1",
        "RR-WORK PASS all_children_reaped", "RR-RESOURCES PASS",
        "init check memory pass.",
    )
    assert all(marker in trace for marker in markers), [m for m in markers if m not in trace]
    assert trace.count("RR-SIE SWITCH") == 4
    marker = re.search(r"RR-WORK parent=(\d+) children=(\d+),(\d+),(\d+)", trace)
    assert marker
    ring = [int(pid) for pid in marker.groups()]
    after_start = trace[marker.end():]
    after_start = after_start.split("RR-WORK PASS", 1)[0]
    timer_path = re.compile(
        r"RR-TICK tick=(\d+) pid=(\d+) slice=1->0 resched=1 owner_unchanged=1\n"
        r"RR-SAFE tick=\1 pid=\2 site=U-trap-tail\n"
        r"RR-SELECT tick=\1 from=\2 to=(\d+) queued=(\d+)")
    edges = []
    run = []
    last_end = 0
    for event in timer_path.finditer(after_start):
        edge = tuple(map(int, event.groups()))
        edges.append(edge)
        tick, src, dst, count = edge
        if src in ring and dst == ring[(ring.index(src) + 1) % len(ring)] and count == 3:
            between = after_start[last_end:event.start()]
            if run and (run[-1][2] != src or run[-1][0] + 5 != tick or "RR-SELECT" in between):
                run = []
            run.append(edge)
            if len(run) == 2 * len(ring):
                break
        else:
            run = []
        last_end = event.end()
    assert len(run) == 2 * len(ring), {"ring": ring, "edges": edges}
    return {
        "verified_timer_rotations": 2,
        "run_ring": ring,
        "rotation_events": [{"tick": tick, "from_pid": src, "to_pid": dst, "queued": count}
                            for tick, src, dst, count in run],
        "fresh_pcb_observations": trace.count("RR-PCB fresh="),
        "kernel_timer": next(line for line in trace.splitlines()
                             if line.startswith("RR-KERNEL-TIMER PASS")),
        "sie_after_real_context_switch": [line for line in trace.splitlines()
                                          if line.startswith("RR-SIE SWITCH")],
        "resource_counters": [line for line in trace.splitlines()
                              if line.startswith(("RR-RESOURCES", "RR-KTHREAD PASS"))],
    }


def check_original(manifest):
    def protected(path):
        parts = Path(path).parts
        return ("tools" in parts or path == "kern/schedule/default_sched_stride.c"
                or (parts[0] == "user" and path != "user/libs/syscall.c"))

    with ZipFile(HERE.parents[1] / "lab6.zip") as archive:
        prefix = "lab6_new/"
        original_names = {entry.filename.removeprefix(prefix) for entry in archive.infolist()
                          if not entry.is_dir() and entry.filename.startswith(prefix)}
        assert {path for path in manifest if protected(path)} == {
            path for path in original_names if protected(path)}
        for path in manifest:
            if protected(path):
                original = archive.read(prefix + path)
                assert hashlib.sha256(original).hexdigest() == manifest[path], path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", required=True, type=Path, help="new directory for all run logs")
    args = parser.parse_args()
    logs = args.output.resolve()
    logs.mkdir(parents=True, exist_ok=False)

    for tool in ("make", "riscv64-unknown-elf-gcc", "riscv64-unknown-elf-ld", "qemu-system-riscv64"):
        version = subprocess.check_output([tool, "--version"], text=True).splitlines()[0]
        with (logs / "toolchain.log").open("a") as output:
            print(shutil.which(tool), version, file=output)

    manifest = tree_manifest(SOURCE)
    check_original(manifest)
    manifest_text = "".join(f"{digest}  {name}\n" for name, digest in manifest.items())
    (logs / "source.sha256").write_text(manifest_text)
    summary = {
        "source_files": len(manifest),
        "source_manifest_sha256": hashlib.sha256(manifest_text.encode()).hexdigest(),
    }
    try:
        with tempfile.TemporaryDirectory(prefix="lab6-rr-a-") as directory:
            for target, marker in (("hello", "init check memory pass."),
                                   ("rr_a_workload", "RR-RESOURCES PASS")):
                work = Path(directory) / target
                shutil.copytree(SOURCE, work, ignore=shutil.ignore_patterns("bin", "obj", ".git"))
                assert tree_manifest(work) == manifest
                if target == "rr_a_workload":
                    add_probe(work)
                summary[target + "_image_sha256"] = build(work, target, logs)
                trace = boot(work, target, logs, marker)
                if target == "hello":
                    for expected in ("check_alloc_page() succeeded!", "check_pgdir() succeeded!",
                                     "check_vmm() succeeded.", "hello pass.", "init check memory pass."):
                        assert expected in trace, expected
                else:
                    summary.update(analyze(trace))
    except Exception:
        (logs / "failure.log").write_text(traceback.format_exc())
        raise
    finally:
        assert tree_manifest(SOURCE) == manifest, "Lab6 source changed during the check"
    summary["pass"] = True
    summary["full_grade"] = "not run"
    (logs / "result.json").write_text(json.dumps(summary, indent=2, ensure_ascii=False) + "\n")
    print(json.dumps(summary, indent=2, ensure_ascii=False))


if __name__ == "__main__":
    main()
