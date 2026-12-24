#ifndef LAB6_CHALLENGE1_WORKLOADS_H
#define LAB6_CHALLENGE1_WORKLOADS_H

#define CH1_JOB_COUNT 4
#define CH1_CASE_COUNT 4

enum ch1_operation { CH1_CONFIGURE, CH1_START, CH1_SLEEP, CH1_YIELD };
#define SYS_CH1_BENCH 400

struct ch1_work {
    unsigned int arrival;
    unsigned int first;
    unsigned int sleep;
    unsigned int second;
    unsigned int yield_after;
};

static const struct ch1_work ch1_cases[CH1_CASE_COUNT][CH1_JOB_COUNT] = {
    /* Simultaneous, including two equal-length jobs */
    {{0, 6, 0, 0, 0}, {0, 2, 0, 0, 0}, {0, 4, 0, 0, 0}, {0, 4, 0, 0, 0}},
    /* Staggered, including shorts that arrive while a long job is running */
    {{0, 8, 0, 0, 0}, {2, 2, 0, 0, 0}, {4, 3, 0, 0, 0}, {7, 2, 0, 0, 0}},
    /* Mixed bursts, including a long first job and a late short one */
    {{0, 12, 0, 0, 0}, {0, 2, 0, 0, 0}, {0, 1, 0, 0, 0}, {1, 3, 0, 0, 0}},
    /* Actual blocking, timed wakeups and one explicit yield */
    {{0, 4, 14, 3, 1}, {0, 2, 12, 1, 0}, {2, 2, 11, 4, 0}, {2, 1, 14, 2, 0}},
};

#endif
