/* 2412351: deterministic COW stale-pin counterexample, not a Linux exploit.
 * Only this isolated image contains the intentionally unsafe copy routine. */
#include <proc.c>
#include <console.h>
#include <dtb.h>
#include <sbi.h>
extern void test_pmm_init(void), __alltraps(void);
bool test_allocation_allowed(void) { return 1; }
void test_after_page_allocation(size_t n) { }
void __noreturn __panic(const char *file, int line, const char *fmt, ...) {
    cprintf("DIRTY_COW_CHECK_FAIL %s:%d ", file, line);
    va_list ap; va_start(ap, fmt); vcprintf(fmt, ap); va_end(ap);
    cprintf("\n"); sbi_shutdown(); while (1) {}
}
void __warn(const char *f, int l, const char *fmt, ...) { panic("unexpected warning"); }
void trap(struct trapframe *tf) { panic("unexpected trap %lu at %lx", tf->cause, tf->tval); }
void kmonitor(struct trapframe *tf) { panic("metadata fixture cannot run init"); }

static pte_t *leaf(struct proc_struct *p) {
    pte_t *pte = get_pte(p->mm->pgdir, USERBASE, 0);
    assert(pte != NULL && (*pte & PTE_V)); return pte;
}
static void reap_fixture(struct proc_struct *p) {
    if (p->mm && mm_count_dec(p->mm) == 0) {
        exit_mmap(p->mm); put_pgdir(p->mm); mm_destroy(p->mm);
    }
    p->mm = NULL; p->state = PROC_ZOMBIE;
    assert(do_wait(p->pid, NULL) == 0);
}
static struct proc_struct *fork_fixture(void) {
    struct trapframe tf; memset(&tf, 0, sizeof(tf));
    tf.epc = UTEXT; tf.gpr.sp = USTACKTOP;
    int pid = do_fork(0, tf.gpr.sp, &tf); assert(pid > 0);
    return find_proc(pid);
}
static void reset_value(void) {
    if (*leaf(current) & PTE_COW) assert(cow_resolve_write(current->mm, USERBASE) == 0);
    *(int *)page2kva(pte2page(*leaf(current))) = 11;
}
static void unsafe_stale_pin(void) {
    reset_value();
    struct proc_struct *other = fork_fixture();
    struct Page *pinned = pte2page(*leaf(current));
    page_ref_inc(pinned); /* An extra pin owns a ref but grants no write right. */
    assert(page_ref(pinned) == 3 && pte2page(*leaf(other)) == pinned);
    assert(cow_resolve_write(current->mm, USERBASE) == 0);
    assert(pte2page(*leaf(current)) != pinned);
    /* Deterministic interleaving: a mapping replacement happened after the
     * buggy writer cached the physical page. Writing that old page corrupts
     * the other process; no concurrent host-kernel attack is involved. */
    *(int *)page2kva(pinned) = 99;
    assert(*(int *)page2kva(pte2page(*leaf(other))) == 99);
    assert(*(int *)page2kva(pte2page(*leaf(current))) == 11);
    cprintf("UNSAFE reproduced: stale physical pin changed peer=99, writer mapping=11\n");
    assert(page_ref_dec(pinned) == 1);
    reap_fixture(other);
}
static void checked_kernel_copy(void) {
    reset_value();
    struct proc_struct *other = fork_fixture();
    struct Page *backing = pte2page(*leaf(other));
    int value = 99;
    /* Actual S-mode write through the actual current user mapping, using the
     * production checked COW copyout. SUM is enabled only for this operation. */
    uintptr_t saved_status = read_csr(sstatus);
    set_csr(sstatus, SSTATUS_SUM);
    write_csr(satp, ((uint64_t)SATP_MODE_SV39 << 60) | (current->pgdir >> PGSHIFT));
    flush_tlb();
    assert(copy_to_user(current->mm, (void *)USERBASE, &value, sizeof(value)));
    assert(*(volatile int *)USERBASE == 99);
    write_csr(satp, ((uint64_t)SATP_MODE_SV39 << 60) | (boot_pgdir_pa >> PGSHIFT));
    flush_tlb(); write_csr(sstatus, saved_status);
    assert(*(int *)page2kva(backing) == 11 && page_ref(backing) == 1);
    assert(current->mm->mm_lock == 0);
    cprintf("FIXED verified: checked kernel write=99, peer remains=11, distinct PPNs\n");
    reap_fixture(other);
}
static void true_readonly(void) {
    reset_value();
    struct vma_struct *vma = find_vma(current->mm, USERBASE);
    vma->vm_flags = VM_READ;
    struct Page *page = pte2page(*leaf(current));
    assert(page_insert(current->mm->pgdir, page, USERBASE, PTE_U | PTE_R) == 0);
    int value = 99;
    assert(!copy_to_user(current->mm, (void *)USERBASE, &value, sizeof(value)));
    assert(cow_resolve_write(current->mm, USERBASE) == -E_FAULT);
    assert(*(int *)page2kva(page) == 11 && current->mm->mm_lock == 0);
    cprintf("FIXED verified: genuine read-only VMA cannot be upgraded or copied into\n");
}
int kern_init(void) {
    extern char edata[], end[];
    memset(edata, 0, end - edata); clear_csr(sstatus, SSTATUS_SIE); write_csr(sie, 0);
    write_csr(sscratch, 0); write_csr(stvec, (uintptr_t)__alltraps);
    cons_init(); dtb_init(); test_pmm_init(); size_t baseline = nr_free_pages();
    proc_init(); reap_fixture(initproc); initproc = NULL;
    struct mm_struct *mm = mm_create(); assert(mm && setup_pgdir(mm) == 0);
    assert(mm_map(mm, USERBASE, PGSIZE, VM_READ | VM_WRITE, NULL) == 0);
    mm_count_inc(mm); current->mm = mm; current->pgdir = PADDR(mm->pgdir);
    assert(pgdir_alloc_page(mm->pgdir, USERBASE, PTE_U | PTE_R | PTE_W));
    unsafe_stale_pin(); checked_kernel_copy(); true_readonly();
    struct proc_struct *parent = current; current = NULL; idleproc = NULL;
    assert(mm_count_dec(mm) == 0); exit_mmap(mm); put_pgdir(mm); mm_destroy(mm); kfree(parent);
    assert(nr_free_pages() == baseline);
    cprintf("DIRTY_COW_CHECK_PASS: controlled counterexample/fix and complete page recovery\n");
    sbi_shutdown(); while (1) {}
}
