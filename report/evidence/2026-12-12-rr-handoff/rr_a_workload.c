#include <stdio.h>
#include <ulib.h>

int
main(void)
{
    int children[3];
    for (int i = 0; i < 3; ++i) {
        children[i] = fork();
        assert(children[i] >= 0);
        if (children[i] == 0) {
            for (;;) {
                asm volatile("" ::: "memory");
            }
        }
    }

    cprintf("RR-WORK parent=%d children=%d,%d,%d\n",
            getpid(), children[0], children[1], children[2]);
    unsigned int start = gettime_msec();
    do {
        for (unsigned i = 0; i < 20000; ++i) {
            asm volatile("" ::: "memory");
        }
    } while (gettime_msec() - start < 450u);

    for (int i = 0; i < 3; ++i) {
        assert(kill(children[i]) == 0);
    }
    for (int i = 0; i < 3; ++i) {
        assert(waitpid(children[i], NULL) == 0);
    }
    cprintf("RR-WORK PASS all_children_reaped\n");
    return 0;
}
