# Stride policy host checks

From the Lab6 root, run:

```bash
python3 report/tests/stride/run.py
```

The fixture compiles the production `default_sched_stride.c` and production `skew_heap.h` at `-O0` and `-O2`, with AddressSanitizer and UndefinedBehaviorSanitizer. It calls the original `tools/test_lab6.c` Stride test unchanged (only the unused RR class interface is a non-null stub) and checks empty queue behavior, queue/root/count ownership, duplicate enqueue, arbitrary dequeue and node reset, half-range stride ordering across `uint32_t` wrap, zero and very large priorities, time-slice expiration, and an 80,000-dispatch 1:3 weighted-share reference workload.

Only architecture-specific `atomic.h`, unused kernel logging `stdio.h`, and the teaching framework's null-member `offsetof` idiom are shimmed for native-host compilation. No Stride callback or skew-heap operation is replaced. This does not exercise interrupts, context switching, the kernel's `sched_init` selection, user `priority.c`, or full grade. The captured successful run is `../evidence/2026-12-19-stride/host-check.log`.
