#include <stdio.h>
#include <ulib.h>

int zero;

int
main(void) {
    /* Lab5 RV64 mandatory adaptation 2412351: C division by zero is undefined
     * and GCC can replace 1/zero with non-division code. Exercise the actual
     * signed word divide instruction; retain the original grading output. */
    int quotient;
    int dividend = 1;
    asm volatile ("divw %0, %1, %2"
                  : "=r"(quotient) : "r"(dividend), "r"(zero));
    cprintf("value is %d.\n", quotient);
    panic("FAIL: T.T\n");
}

