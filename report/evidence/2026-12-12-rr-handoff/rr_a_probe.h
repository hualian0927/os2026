#ifndef LAB6_RR_A_PROBE_H
#define LAB6_RR_A_PROBE_H

#include <defs.h>

struct proc_struct;
struct run_queue;
struct trapframe;

void rr_a_early(struct run_queue *rq);
void rr_a_pcb(struct proc_struct *proc);
void rr_a_idle(void);
void rr_a_boot_ready(void);
void rr_a_kernel_threads(void);
void rr_a_resources(size_t pages_before, size_t pages_after, int processes);
void rr_a_forward(struct proc_struct *proc);
struct proc_struct *rr_a_head(struct run_queue *rq);
void rr_a_selected(struct run_queue *rq, struct proc_struct *head, struct proc_struct *next);
void rr_a_after_dispatch(struct proc_struct *owner, struct trapframe *tf, int old_slice);
void rr_a_user_point(struct trapframe *tf);

#endif
