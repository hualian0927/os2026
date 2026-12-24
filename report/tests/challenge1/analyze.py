#!/usr/bin/env python3
"""Validate Lab6 scheduler traces and tabulate timing from the QEMU time CSR."""

import argparse
import csv
from dataclasses import dataclass
from pathlib import Path
import re
from statistics import mean

# QEMU virt advertises a 10 MHz timebase: one millisecond is 10,000 counter units.
COUNTS_PER_MS = 10_000
TRACE_NAME = re.compile(r"(rr|stride|fcfs|sjf)-(simultaneous|staggered|mixed|blocking)-(\d+)\.log")


@dataclass
class Job:
    index: int
    pid: int
    offset: int
    first: int
    delay: int
    second: int
    yield_after: int
    arrival: int | None = None
    first_run: int | None = None
    finish: int | None = None
    ready_at: int | None = None
    wait: int = 0
    wake_tick: int | None = None
    blocks: int = 0
    wakeups: int = 0
    yields: int = 0

    @property
    def hint(self):
        if self.wakeups:
            return self.second
        if self.yields:
            return self.first - self.yield_after
        return self.first


def analyze_trace(path, policy):
    text = path.read_text(errors="replace")
    assert "@ 10000000Hz" in text, "Unexpected QEMU timer frequency"
    setup, = re.findall(r"^CH1 CONFIG (\d+ \d+ \d+)$", text, re.M)
    _, _, epoch = map(int, setup.split())
    jobs = {}
    for entry in re.findall(r"^CH1 JOB ([\d ]+)$", text, re.M):
        job = Job(*map(int, entry.split()))
        assert job.pid not in jobs
        jobs[job.pid] = job
    assert len(jobs) == 4
    recovery, = re.findall(r"^CH1 RESOURCES (\d+ \d+ \d+)$", text, re.M)
    free_before, free_after, procs = map(int, recovery.split())
    assert free_before == free_after and procs == 2

    running = 0
    previous = 0
    ready = []
    leave_reasons = {}
    switches = []
    first_order = []
    for category, raw in re.findall(r"^CH1 EVENT ([AEDSWFBY]) ([\d ]+)$", text, re.M):
        tick, now, pid, extra = map(int, raw.split())
        assert now >= previous
        previous = now
        if category == "S":
            assert running == pid and pid != extra
            if policy in ("fcfs", "sjf") and pid in jobs:
                assert pid in leave_reasons, f"Involuntary switch from {pid} at tick {tick}"
            leave_reasons.pop(pid, None)
            switches.append((now, pid, extra))
            running = extra
            if extra in jobs and jobs[extra].first_run is None:
                jobs[extra].first_run = now
                first_order.append(jobs[extra].index)
            continue
        job = jobs[pid]
        if category == "A":
            assert job.arrival is None and tick == epoch + job.offset
            job.arrival = now
        elif category == "E":
            assert job.arrival is not None and job.ready_at is None and pid not in ready
            job.ready_at = now
            ready.append(pid)
        elif category == "D":
            assert job.ready_at is not None and pid in ready
            if policy == "fcfs":
                assert pid == ready[0], f"FCFS selected {pid} ahead of {ready[0]}"
            if policy == "sjf":
                expected = min(ready, key=lambda candidate: jobs[candidate].hint)
                assert pid == expected, f"SJF selected {pid} ahead of {expected}"
            job.wait += now - job.ready_at
            job.ready_at = None
            ready.remove(pid)
            if pid == running:
                leave_reasons.pop(pid, None)
        elif category == "B":
            assert pid == running and job.delay > 0 and job.blocks == 0
            assert extra == tick + job.delay
            job.wake_tick = extra
            job.blocks += 1
            leave_reasons[pid] = "block"
        elif category == "W":
            assert tick == job.wake_tick and job.wakeups == 0 and pid != running
            job.wakeups += 1
        elif category == "Y":
            assert job.yield_after > 0 and pid == running and job.yields == 0
            job.yields += 1
            leave_reasons[pid] = "yield"
        elif category == "F":
            assert pid == running and job.finish is None and job.ready_at is None
            job.finish = now
            leave_reasons[pid] = "exit"

    assert not ready
    assert len(first_order) == 4
    for job in jobs.values():
        assert job.arrival is not None and job.first_run is not None and job.finish is not None
        assert job.arrival <= job.first_run <= job.finish
        assert job.blocks == job.wakeups == bool(job.delay) and job.yields == bool(job.yield_after)
        assert 0 <= job.wait <= job.finish - job.arrival

    begin = min(job.arrival for job in jobs.values())
    end = max(job.finish for job in jobs.values())
    measured = [(old, new) for now, old, new in switches if begin <= now <= end]
    if any(job.delay for job in jobs.values()):
        assert any(new == 0 for _, new in measured), "Blocking case never returned to idle"

    rows = [
        dict(job=job.index, pid=job.pid, arrival_ms=(job.arrival - begin) / COUNTS_PER_MS,
             first_run_ms=(job.first_run - begin) / COUNTS_PER_MS,
             finish_ms=(job.finish - begin) / COUNTS_PER_MS,
             response_ms=(job.first_run - job.arrival) / COUNTS_PER_MS,
             wait_ms=job.wait / COUNTS_PER_MS,
             turnaround_ms=(job.finish - job.arrival) / COUNTS_PER_MS)
        for job in jobs.values()
    ]
    state = dict(switches=len(measured), worker_switches=sum(a in jobs or b in jobs for a, b in measured),
                 first_order="-".join(map(str, first_order)), free_pages=free_after)
    workload = tuple((j.index, j.offset, j.first, j.delay, j.second, j.yield_after) for j in jobs.values())
    return rows, state, workload


def write_csv(path, rows):
    with path.open("w", newline="") as output:
        table = csv.DictWriter(output, fieldnames=rows[0])
        table.writeheader()
        table.writerows(rows)


def analyze_directory(path):
    per_task, per_run, summary = [], [], []
    workloads = {}
    for log in sorted(path.glob("*.log")):
        name = TRACE_NAME.fullmatch(log.name)
        if name is None:
            continue
        policy, case, run = name.groups()
        rows, state, workload = analyze_trace(log, policy)
        assert workloads.setdefault(case, workload) == workload, f"Workload changed in {log}"
        per_task.extend(dict(policy=policy, case=case, run=int(run), **row) for row in rows)
        averages = {key: mean(row[key] for row in rows) for key in ("response_ms", "wait_ms", "turnaround_ms")}
        per_run.append(dict(policy=policy, case=case, run=int(run), **averages, **state))
    if not per_run:
        raise ValueError(f"No valid trace files in {path}")
    for case, policy in sorted({(row["case"], row["policy"]) for row in per_run}):
        group = [row for row in per_run if row["case"] == case and row["policy"] == policy]
        keys = ("response_ms", "wait_ms", "turnaround_ms", "switches", "worker_switches")
        averages = {key: round(mean(row[key] for row in group), 3) for key in keys}
        summary.append(dict(case=case, policy=policy, repetitions=len(group), **averages))
    write_csv(path / "per_task.csv", per_task)
    write_csv(path / "per_run.csv", per_run)
    write_csv(path / "summary.csv", summary)
    print(f"Validated {len(per_run)} QEMU runs and {len(per_task)} worker life cycles.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("logs", type=Path)
    analyze_directory(parser.parse_args().logs)
