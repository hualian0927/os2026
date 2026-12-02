/* Host logic harness. Actual proc.c/vmm.c; fake pages, CSR, scheduler and
 * module-three/four backends. This is NOT an executable uCore kernel. */
#include "proc-under-test.c"
bool production_user_mem_check(struct mm_struct *, uintptr_t, size_t, bool);
#define user_mem_check production_user_mem_check
#define copy_to_user production_copy_to_user
#include <vmm.c>
#undef user_mem_check
#undef copy_to_user
extern void *malloc(unsigned long n);
extern void free(void *p);
extern int printf(const char *, ...);
extern int puts(const char *);
extern void exit(int) __attribute__((noreturn));

uintptr_t test_sstatus = (2ULL << 32) | SSTATUS_SIE, test_satp;
static pde_t root[NPDEENTRY];
pde_t *boot_pgdir_va = root;
uintptr_t boot_pgdir_pa = 0x12345000;
char bootstack[KSTACKSIZE], bootstacktop[1];
#define POOL 1024
static struct Page pool[POOL];
static unsigned char memory[POOL][PGSIZE] __attribute__((aligned(PGSIZE)));
static int used[POOL], budget = -1, heap_live, map_live;
static const void *bad_pointer;
static int copy_fail, expected_exit, expected_sret, scheduled, wake_kind;
static void *invalidate_on_wakeup;
static struct proc_struct *wake_child;
static uint32_t fork_flags;
static struct trapframe fork_tf;
static struct { pde_t *root; uintptr_t va; struct Page *page; uint32_t perm; } maps[POOL];

void __noreturn __panic(const char *file, int line, const char *fmt, ...)
{
    printf("FAIL %s:%d: %s\n", file, line, fmt);
    exit(1);
}
int cprintf(const char *fmt, ...) { return 0; }
void *kmalloc(size_t n)
{
    if (budget == 0) return NULL;
    if (budget > 0) budget--;
    void *p = malloc(n);
    if (p) { memset(p, 0xa5, n); heap_live++; }
    return p;
}
void kfree(void *p) { if (p) { heap_live--; free(p); } }
uint32_t hash32(uint32_t val, unsigned int bits) { return val & ((1U << bits) - 1); }
struct Page *alloc_pages(size_t n)
{
    if (budget == 0) return NULL;
    if (budget > 0) budget--;
    for (size_t i = 0; i + n <= POOL; i++) {
        size_t j = 0;
        while (j < n && !used[i + j]) j++;
        if (j == n) {
            for (j = 0; j < n; j++) { used[i + j] = 1; memset(memory[i + j], 0xa5, PGSIZE); }
            return pool + i;
        }
    }
    return NULL;
}
void free_pages(struct Page *p, size_t n)
{
    size_t index = p - pool;
    assert(index + n <= POOL);
    for (size_t i = 0; i < n; i++) {
        assert(used[index + i]);
        used[index + i] = 0;
        memset(memory[index + i], 0xdd, PGSIZE);
    }
}
size_t nr_free_pages(void) { size_t n = 0; for (int i = 0; i < POOL; i++) n += !used[i]; return n; }
void *test_page2kva(struct Page *p) { assert(p >= pool && p < pool + POOL); return memory[p - pool]; }
struct Page *test_kva2page(void *p)
{
    uintptr_t delta = (uintptr_t)p - (uintptr_t)memory;
    assert(delta < sizeof(memory) && delta % PGSIZE == 0);
    return pool + delta / PGSIZE;
}
struct Page *pgdir_alloc_page(pde_t *pgdir, uintptr_t va, uint32_t perm)
{
    struct Page *p = alloc_page();
    if (!p) return NULL;
    for (int i = 0; i < POOL; i++) if (!maps[i].page) {
        maps[i].root = pgdir; maps[i].va = va; maps[i].page = p; maps[i].perm = perm;
        map_live++;
        return p;
    }
    panic("map slots exhausted");
}
void unmap_range(pde_t *pgdir, uintptr_t start, uintptr_t end)
{
    for (int i = 0; i < POOL; i++) if (maps[i].page && maps[i].root == pgdir && maps[i].va >= start && maps[i].va < end) {
        free_page(maps[i].page); maps[i].page = NULL; map_live--;
    }
}
void exit_range(pde_t *pgdir, uintptr_t start, uintptr_t end) {}
void kernel_thread_entry(void) {}
void switch_to(struct context *a, struct context *b) { panic("unexpected switch"); }
void forkrets(struct trapframe *tf)
{
    if (expected_sret) {
        assert(tf == (struct trapframe *)(current->kstack + KSTACKSIZE) - 1);
        assert(tf->epc == UTEXT + 32 && tf->gpr.sp == USTACKTOP);
        assert(!(tf->status & SSTATUS_SPP) && !(test_sstatus & SSTATUS_SIE));
        puts("PASS kernel_execve hands canonical U frame to forkrets (sret simulated)");
        exit(0);
    }
    panic("host cannot sret");
}
void kmonitor(struct trapframe *tf) { panic("unexpected monitor"); }
int do_fork(uint32_t flags, uintptr_t stack, struct trapframe *tf)
{
    assert(stack == 0); fork_flags = flags; fork_tf = *tf; return 42;
}
int do_exit(int code)
{
    if (expected_exit && code == -E_KILLED && (test_sstatus & SSTATUS_SIE)) {
        puts("PASS wait interrupted exit contract"); exit(0);
    }
    panic("unexpected exit");
}
void wakeup_proc(struct proc_struct *p) { p->state = PROC_RUNNABLE; p->wait_state = 0; }
void schedule(void)
{
    assert(current->state == PROC_SLEEPING && current->wait_state == WT_CHILD);
    assert(test_sstatus & SSTATUS_SIE);
    scheduled++;
    if (wake_kind == 1) {
        wake_child->state = PROC_ZOMBIE;
    } else if (wake_kind == 2) {
        current->flags |= PF_EXITING;
    } else if (wake_kind == 3) {
        bad_pointer = invalidate_on_wakeup;
        wake_child->state = PROC_ZOMBIE;
    } else panic("unexpected schedule");
    wakeup_proc(current);
}
/* Keep production VMA logic for loader; intercept user checks only through
 * runner-renamed wrappers to allow native host addresses in exec/wait. */
bool user_mem_check(struct mm_struct *mm, uintptr_t addr, size_t n, bool write)
{
    return addr && n && addr + n >= addr && (const void *)addr != bad_pointer;
}
bool copy_to_user(struct mm_struct *mm, void *dst, const void *src, size_t n)
{
    if (copy_fail || !user_mem_check(mm, (uintptr_t)dst, n, 1)) return 0;
    memcpy(dst, src, n); return 1;
}

static unsigned char image[12288];
static void make_image(void)
{
    memset(image, 0, sizeof(image));
    struct elfhdr elf = { .e_magic = ELF_MAGIC, .e_elf = {2, 1, 1},
        .e_type = 2, .e_machine = 243, .e_version = 1, .e_entry = UTEXT + 32,
        .e_phoff = sizeof(struct elfhdr), .e_ehsize = sizeof(struct elfhdr),
        .e_phentsize = sizeof(struct proghdr), .e_phnum = 1 };
    struct proghdr ph = { .p_type = ELF_PT_LOAD, .p_flags = ELF_PF_R | ELF_PF_X,
        .p_offset = 4096 + 32, .p_va = UTEXT + 32, .p_filesz = 4101, .p_memsz = 9000, .p_align = 4096 };
    /* filesz crosses a page boundary; executable tail and pure BSS pages. */
    memcpy(image, &elf, sizeof(elf)); memcpy(image + sizeof(elf), &ph, sizeof(ph));
    for (size_t i = 0; i < ph.p_filesz; i++) image[ph.p_offset + i] = (unsigned char)(i % 251 + 1);
}
static void reset_parent(void)
{
    list_init(&proc_list);
    for (int i = 0; i < HASH_LIST_SIZE; i++) list_init(hash_list + i);
    current = alloc_proc(); assert(current); current->pid = 1;
    current->state = PROC_RUNNABLE; nr_process = 1;
}
static struct proc_struct *child(int pid, enum proc_state state)
{
    struct proc_struct *p = alloc_proc(); assert(p);
    p->pid = pid; p->parent = current; p->state = state; p->exit_code = -123;
    assert(setup_kstack(p) == 0); set_links(p); hash_proc(p); return p;
}
static void drop_mm(void)
{
    struct mm_struct *mm = current->mm;
    assert(mm && mm_count_dec(mm) == 0);
    exit_mmap(mm); put_pgdir(mm); mm_destroy(mm); current->mm = NULL;
}
static void test_loader(void)
{
    struct trapframe tf; current->tf = &tf;
    make_image();
    int heap_before = heap_live; size_t pages_before = nr_free_pages();
    /* Inject failure at every allocation through a successful full load. */
    int success = 0;
    for (int fail_at = 0; fail_at < 400; fail_at++) {
        budget = fail_at;
        int ret = load_icode(image, sizeof(image));
        budget = -1;
        if (ret == 0) { drop_mm(); success = 1; }
        else assert(ret == -E_NO_MEM);
        assert(map_live == 0 && heap_live == heap_before && nr_free_pages() == pages_before);
        if (success) break;
    }
    assert(success);
    assert(load_icode(image, sizeof(image)) == 0);
    assert(tf.epc == UTEXT + 32 && tf.gpr.sp == USTACKTOP);
    assert(!(tf.status & (SSTATUS_SPP | SSTATUS_SIE)) && (tf.status & SSTATUS_SPIE));
    assert((tf.status & SSTATUS_UXL) == (2ULL << 32));
    int code_pages = 0, stack_pages = 0;
    for (int i = 0; i < POOL; i++) if (maps[i].page) {
        unsigned char *data = page2kva(maps[i].page);
        if (maps[i].va < USTACKTOP - USTACKSIZE) {
            code_pages++; assert(maps[i].perm == (PTE_U | PTE_R | PTE_X));
            for (size_t j = 0; j < PGSIZE; j++) {
                uintptr_t va = maps[i].va + j;
                unsigned char expected = (va >= UTEXT + 32 && va < UTEXT + 32 + 4101) ?
                    (unsigned char)((va - UTEXT - 32) % 251 + 1) : 0;
                assert(data[j] == expected);
            }
        } else {
            stack_pages++; assert(maps[i].va != USTACKTOP - USTACKSIZE);
            assert(maps[i].perm == (PTE_U | PTE_R | PTE_W));
            for (size_t j = 0; j < PGSIZE; j++) assert(data[j] == 0);
        }
    }
    assert(code_pages == 3 && stack_pages == USTACKPAGE - 1);
    drop_mm();
    puts("PASS ELF bytes/BSS/permissions/stack/trapframe and every allocation rollback");
    struct elfhdr dual_elf;
    memcpy(&dual_elf, image, sizeof(dual_elf)); dual_elf.e_phnum = 2;
    struct proghdr data_ph = { .p_type = ELF_PT_LOAD, .p_flags = ELF_PF_R | ELF_PF_W,
        .p_offset = 9000, .p_va = 0x900123, .p_filesz = 37, .p_memsz = 8193, .p_align = 1 };
    memcpy(image, &dual_elf, sizeof(dual_elf));
    memcpy(image + sizeof(dual_elf) + sizeof(data_ph), &data_ph, sizeof(data_ph));
    memset(image + 9000, 0x5a, 37);
    assert(load_icode(image, sizeof(image)) == 0);
    int data_pages = 0;
    for (int i = 0; i < POOL; i++) if (maps[i].page && maps[i].va >= 0x900000 && maps[i].va < 0x903000) {
        data_pages++; assert(maps[i].perm == (PTE_U | PTE_R | PTE_W));
        unsigned char *data = page2kva(maps[i].page);
        for (size_t j = 0; j < PGSIZE; j++) {
            uintptr_t va = maps[i].va + j;
            assert(data[j] == ((va >= 0x900123 && va < 0x900123 + 37) ? 0x5a : 0));
        }
    }
    assert(data_pages == 3); drop_mm();
    data_ph.p_va = UTEXT; data_ph.p_align = 1;
    memcpy(image + sizeof(dual_elf) + sizeof(data_ph), &data_ph, sizeof(data_ph));
    assert(load_icode(image, sizeof(image)) == -E_INVAL_ELF);
    make_image();
    puts("PASS separate writable data segment and overlap rejection");
    /* Mutate boundaries; all rejected before any allocation. */
    struct elfhdr elf, saved_elf; struct proghdr ph, saved_ph;
    memcpy(&saved_elf, image, sizeof(elf)); memcpy(&saved_ph, image + sizeof(elf), sizeof(ph));
    for (int mode = 0; mode < 15; mode++) {
        elf = saved_elf; ph = saved_ph;
        switch (mode) {
        case 0: elf.e_magic = 0; break;
        case 1: elf.e_phoff = (uint64_t)-8; break;
        case 2: elf.e_phnum = 65535; break;
        case 3: elf.e_entry = USTACKTOP; break;
        case 4: elf.e_elf[0] = 1; break;
        case 5: elf.e_machine = 62; break;
        case 6: ph.p_filesz = ph.p_memsz + 1; break;
        case 7: ph.p_offset = (uint64_t)-1; break;
        case 8: ph.p_va = (uint64_t)-4096; break;
        case 9: ph.p_memsz = (uint64_t)-1; break;
        case 10: ph.p_va = USTACKTOP - USTACKSIZE; break;
        case 11: ph.p_flags = ELF_PF_W; break;
        case 12: ph.p_align = 3; break;
        case 13: elf.e_entry++; break;
        case 14: ph.p_flags = ELF_PF_R; break;
        }
        memcpy(image, &elf, sizeof(elf)); memcpy(image + sizeof(elf), &ph, sizeof(ph));
        assert(load_icode(image, sizeof(image)) == -E_INVAL_ELF);
        assert(!current->mm && map_live == 0 && heap_live == heap_before && nr_free_pages() == pages_before);
    }
    make_image(); assert(load_icode(image, 12) == -E_INVAL_ELF);
    puts("PASS malformed ELF bounds, entry, machine and flag rejection");
    assert(do_execve(NULL, 0, image, sizeof(image)) == 0);
    struct mm_struct *old = current->mm;
    image[0] = 0;
    assert(do_execve("x", 1, image, sizeof(image)) == -E_INVAL_ELF && current->mm == old);
    make_image();
    budget = 0; assert(do_execve("x", 1, image, sizeof(image)) == -E_NO_MEM && current->mm == old); budget = -1;
    /* Shared mm loses only this process's reference on exec. */
    mm_count_inc(old);
    assert(do_execve("shared", 6, image, sizeof(image)) == 0);
    assert(mm_count(old) == 1 && current->mm != old);
    drop_mm();
    current->mm = old;
    /* Put ELF in the old mm's mapped page pool; teardown poisons freed
     * memory, proving subsequent loading consumes the preserved snapshot. */
    unsigned char *src = NULL;
    for (int i = 0; i < POOL; i++) if (maps[i].page && maps[i].root == old->pgdir && maps[i].va == UTEXT) {
        src = page2kva(maps[i].page);
    }
    assert(src); memcpy(src, image, sizeof(image));
    assert(do_execve("0123456789abcdefghijk", 21, src, sizeof(image)) == 0);
    assert(strcmp(current->name, "0123456789abcde") == 0);
    drop_mm();
    assert(map_live == 0 && heap_live == heap_before && nr_free_pages() == pages_before);
    puts("PASS exec replacement, zero-length name, truncation, invalid/OOM preservation");
}
static int worker(void *p) { return 0; }
int main(int argc, char **argv)
{
    reset_parent();
    assert(current->pid == 1 && current->pgdir == boot_pgdir_pa && !current->cptr && !current->optr && !current->yptr);
    assert(!current->mm && !current->wait_state && !current->exit_code && !current->tf && !current->flags);
    assert(kernel_thread(worker, (void *)0x1234, CLONE_THREAD) == 42);
    assert(fork_flags == (CLONE_VM | CLONE_THREAD));
    assert(fork_tf.gpr.s0 == (uintptr_t)worker && fork_tf.gpr.s1 == 0x1234);
    assert(fork_tf.epc == (uintptr_t)kernel_thread_entry && (fork_tf.status & SSTATUS_SPP) && !(fork_tf.status & SSTATUS_SIE));
    puts("PASS alloc_proc initialization and kernel_thread frame/flags");
    if (argc > 1 && strcmp(argv[1], "sret") == 0) {
        assert(setup_kstack(current) == 0);
        make_image(); expected_sret = 1;
        kernel_execve("host-probe", image, sizeof(image));
        panic("kernel_execve returned");
    }
    if (argc > 1) {
        wake_child = child(7, PROC_RUNNABLE); wake_kind = 2; expected_exit = 1;
        do_wait(7, NULL); panic("wait resumed after killed");
    }
    assert(do_wait(-1, NULL) == -E_BAD_PROC && do_wait(0, NULL) == -E_BAD_PROC);
    struct proc_struct *outsider = alloc_proc(); assert(outsider);
    outsider->pid = 17; outsider->parent = NULL; hash_proc(outsider);
    assert(do_wait(17, NULL) == -E_BAD_PROC);
    unhash_proc(outsider); kfree(outsider);
    struct proc_struct *a = child(2, PROC_ZOMBIE), *b = child(3, PROC_ZOMBIE), *c = child(4, PROC_ZOMBIE);
    int store = 999; bad_pointer = &store;
    assert(do_wait(3, &store) == -E_INVAL && find_proc(3) == b && store == 999);
    bad_pointer = NULL; copy_fail = 1;
    assert(do_wait(3, &store) == -E_INVAL && find_proc(3) == b);
    copy_fail = 0;
    assert(do_wait(3, &store) == 0 && store == -123 && !find_proc(3));
    assert(c->optr == a && a->yptr == c);
    assert(do_wait(0, NULL) == 0 && do_wait(2, NULL) == 0 && nr_process == 1);
    assert(do_wait(2, NULL) == -E_BAD_PROC);
    wake_child = child(6, PROC_RUNNABLE); wake_kind = 1;
    assert(do_wait(6, &store) == 0 && scheduled == 1 && !find_proc(6));
    assert(test_sstatus & SSTATUS_SIE);
    wake_child = child(8, PROC_RUNNABLE); wake_kind = 3;
    invalidate_on_wakeup = &store;
    assert(do_wait(8, &store) == -E_INVAL && find_proc(8) == wake_child);
    bad_pointer = NULL;
    intr_disable(); assert(do_wait(8, &store) == 0 && !(test_sstatus & SSTATUS_SIE)); intr_enable();
    puts("PASS wait specific/any child, siblings, invalid copy, sleep/wake/reap");
    test_loader();
    kfree(current); current = NULL;
    assert(heap_live == 0 && map_live == 0 && nr_free_pages() == POOL);
    puts("MODULE_TWO_HOST_PASS"); return 0;
}
