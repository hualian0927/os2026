#ifndef LAB6_CHALLENGE1_BENCH_H
#define LAB6_CHALLENGE1_BENCH_H

#include <defs.h>

struct proc_struct;

int ch1_control(uint64_t args[]);
bool ch1_hold_child(struct proc_struct *proc);
void ch1_tick(void);
void ch1_queue(char event, const struct proc_struct *proc);
void ch1_switch(const struct proc_struct *from, const struct proc_struct *to);
void ch1_finish(const struct proc_struct *proc);
void ch1_report(size_t before, size_t after, int processes);

#endif
