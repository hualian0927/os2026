#include <ulib.h>
#include <ch1_workloads.h>

static int
control(unsigned int operation, unsigned int argument)
{
    register uintptr_t a0 asm("a0") = SYS_CH1_BENCH;
    register uintptr_t a1 asm("a1") = operation;
    register uintptr_t a2 asm("a2") = argument;
    asm volatile("ecall" : "+r"(a0) : "r"(a1), "r"(a2) : "memory");
    return (int)a0;
}

static void
burn(unsigned int units)
{
    /* Two guest instructions per iteration. At shift=3, a unit is about one 10ms tick. */
    unsigned long remaining = 625000UL * units;
    if (remaining != 0) {
        asm volatile("1: addi %0, %0, -1\n\t"
                     "bnez %0, 1b" : "+r"(remaining) :: "memory");
    }
}

int
main(void)
{
    int children[CH1_JOB_COUNT];
    assert(control(CH1_CONFIGURE, CH1_CASE) == 0);
    for (unsigned int i = 0; i < CH1_JOB_COUNT; ++i) {
        int pid = fork();
        assert(pid >= 0);
        if (pid == 0) {
            const struct ch1_work *work = &ch1_cases[CH1_CASE][i];
            if (work->yield_after != 0) {
                burn(work->yield_after);
                assert(control(CH1_YIELD, work->first - work->yield_after) == 0);
            }
            burn(work->first - work->yield_after);
            if (work->sleep != 0) {
                assert(control(CH1_SLEEP, 0) == 0);
                burn(work->second);
            }
            return 0;
        }
        children[i] = pid;
    }
    assert(control(CH1_START, 0) == 0);
    for (unsigned int i = 0; i < CH1_JOB_COUNT; ++i) {
        int status;
        assert(waitpid(children[i], &status) == 0 && status == 0);
    }
    return 0;
}
