/* Lab5 COW challenge tests, Li Hualian 2412351. Real U-mode instructions. */
#include <stdio.h>
#include <ulib.h>
#include <error.h>

static volatile int data[1024] __attribute__((aligned(4096)));
static volatile int status_page[1024] __attribute__((aligned(4096)));
static const unsigned ro_page[1024] __attribute__((aligned(4096))) = {0x12345678};

static void
private_writes(void)
{
    data[0] = 11; /* Warm a writable translation before fork. */
    int pid = fork(), code;
    assert(pid >= 0);
    if (pid == 0) {
        assert(data[0] == 11);
        data[0] = 22;
        int grand = fork();
        assert(grand >= 0);
        if (grand == 0) {
            int increment = 1, old;
            asm volatile("amoadd.w %0, %2, (%1)"
                         : "=r"(old)
                         : "r"(&data[0]), "r"(increment)
                         : "memory");
            assert(old == 22 && data[0] == 23);
            exit(31);
        }
        assert(waitpid(grand, &code) == 0 && code == 31);
        assert(data[0] == 22);
        data[0] = 24;
        exit(32);
    }
    data[0] = 33; /* Parent write must not reach the child's shared frame. */
    assert(waitpid(pid, &code) == 0 && code == 32);
    assert(data[0] == 33);
    cprintf("COW USER PASS: parent/child writes, repeated fork, real AMO\n");
}

static void
checked_copyout(void)
{
    status_page[0] = 0x13579;
    int holder = fork(), code;
    assert(holder >= 0);
    if (holder == 0) {
        for (;;)
            assert(status_page[0] == 0x13579);
    }
    int target = fork();
    assert(target >= 0);
    if (target == 0)
        exit(0x2468);
    assert(waitpid(target, (int *)0xC0000000) != 0);
    assert(waitpid(target, (int *)&status_page[0]) == 0);
    assert(status_page[0] == 0x2468);
    /* Give the surviving child time to detect any write into the shared page. */
    yield();
    yield();
    assert(kill(holder) == 0);
    assert(waitpid(holder, &code) == 0 && code == -E_KILLED);
    cprintf("COW USER PASS: kernel wait copyout isolation, bad pointer preserves child\n");
}

static void
protection(void)
{
    int pid = fork(), code;
    assert(pid >= 0);
    if (pid == 0) {
        asm volatile("sw zero, 0(%0)" : : "r"(ro_page) : "memory");
        exit(77);
    }
    assert(waitpid(pid, &code) == 0 && code == -E_KILLED);
    assert(ro_page[0] == 0x12345678);
    pid = fork();
    assert(pid >= 0);
    if (pid == 0) {
        asm volatile("sw zero, 0(zero)" : : : "memory");
        exit(78);
    }
    assert(waitpid(pid, &code) == 0 && code == -E_KILLED);
    cprintf("COW USER PASS: genuine read-only and unmapped writes remain denied\n");
}

int
main(void)
{
    private_writes();
    checked_copyout();
    protection();
    cprintf("cowtest pass.\n");
    return 0;
}
