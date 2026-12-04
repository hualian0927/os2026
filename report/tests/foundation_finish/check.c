/* Independent printer and non-leaf proposal experiments. Original checks stay
 * unchanged, including in the candidate source. No process backends here. */
#ifdef CANDIDATE
#include <candidate_pmm.c>
#else
#include <pmm.c>
#endif
#include <console.h>
#include <dtb.h>
#include <trap.h>
#ifndef TEST_CASE
#define TEST_CASE 0
#endif
static char snapshot[5 * PGSIZE];

void __noreturn __panic(const char *file, int line, const char *fmt, ...) {
    clear_csr(sstatus, SSTATUS_SIE);
    cprintf("CHECK_PANIC %s:%d ", file, line);
    va_list ap; va_start(ap, fmt); vcprintf(fmt, ap); va_end(ap);
    cprintf("\n");
    if (TEST_CASE == 2 && !strcmp(fmt, "assertion failed: %s")) {
        va_start(ap, fmt); const char *expression = va_arg(ap, const char *); va_end(ap);
        if (!strcmp(expression, "boot_pgdir_va[0] & PTE_U"))
            cprintf("EXPECTED_ORIGINAL_ASSERT: unchanged check rejects legal non-leaf U=0\n");
    }
    sbi_shutdown(); while (1) {}
}
void trap(struct trapframe *tf) {
    panic("Unexpected test trap cause=%lu epc=%lx tval=%lx", tf->cause, tf->epc, tf->tval);
}
extern void __alltraps(void);

int kern_init(void) {
    extern char edata[], end[], boot_page_table_sv39[];
    memset(edata, 0, end - edata);
    clear_csr(sstatus, SSTATUS_SIE); write_csr(sie, 0);
    write_csr(sscratch, 0); write_csr(stvec, (uintptr_t)__alltraps); cons_init();
    if (TEST_CASE == 0) print_pgdir(); /* No initialized direct RAM metadata. */
    dtb_init(); init_pmm_manager(); page_init();
    boot_pgdir_va = (pte_t *)boot_page_table_sv39;
    boot_pgdir_pa = PADDR(boot_pgdir_va);
    size_t before = nr_free_pages();
    if (TEST_CASE == 4) {
        check_pgdir();
        check_boot_pgdir();
        assert(nr_free_pages() == before);
        cprintf("CURRENT_SV39_CHECKS_PASS: actual production page-table self-checks\n");
    } else if (TEST_CASE == 2) {
        check_pgdir(); /* Exact original assertion; expected to fail. */
        panic("Original check unexpectedly accepted non-leaf U=0");
    } else if (TEST_CASE == 3) {
        const uintptr_t va = 0x400000;
        struct Page *data = alloc_page(); assert(data);
        assert(page_insert(boot_pgdir_va, data, va, PTE_R | PTE_W) == 0);
        pde_t *middle = KADDR(PDE_ADDR(boot_pgdir_va[0]));
        assert(!(boot_pgdir_va[0] & PTE_U) && !(middle[PDX0(va)] & PTE_U));
        *(volatile uint64_t *)va = 0x123456789abcdef0ULL;
        assert(*(volatile uint64_t *)va == 0x123456789abcdef0ULL);
        assert(*(uint64_t *)page2kva(data) == 0x123456789abcdef0ULL);
        print_pgdir();
        struct Page *middle_page = pde2page(boot_pgdir_va[0]);
        struct Page *last_page = pde2page(middle[PDX0(va)]);
        page_remove(boot_pgdir_va, va);
        middle[PDX0(va)] = 0; boot_pgdir_va[0] = 0; flush_tlb();
        free_page(last_page); free_page(middle_page);
        assert(nr_free_pages() == before);
        cprintf("NONLEAF_HARDWARE_PASS: real load/store with legal U=0 table entries\n");
    } else {
        struct Page *block = alloc_pages(5); assert(block);
        pde_t *root = page2kva(block), *middle = page2kva(block+1);
        pte_t *last = page2kva(block+2);
        memset(root, 0, 5 * PGSIZE); memcpy(root, boot_pgdir_va, PGSIZE);
        root[0] = ptd_create(page2ppn(block+1)) | PTE_G;
        middle[0] = ptd_create(page2ppn(block+2));
        for (unsigned i = 0; i < 2; i++)
            last[i] = pte_create(page2ppn(block+3+i), PTE_R|PTE_W|PTE_U|PTE_A|PTE_D);
        last[2] = ptd_create(0); /* Invalid non-leaf at last level. */
        middle[1] = pte_create(0x80600000 >> PGSHIFT, PTE_R|PTE_X|PTE_U|PTE_A);
        root[1] = pte_create(0, PTE_X|PTE_A); /* Leaf MMIO target: no data read. */
        root[3] = ptd_create(0) | PTE_U;
        root[4] = ptd_create(0);
        root[5] = pte_create(0x80001000 >> PGSHIFT, PTE_R);
        root[6] = pte_create(0, PTE_W);
        root[7] = pte_create(0, PTE_R) | ((pte_t)1 << 63);
        root[8] = ptd_create(page2ppn(block));
        root[255] = pte_create(0x80000000 >> PGSHIFT, PTE_R|PTE_A);
        root[256] = pte_create(0xc0000000 >> PGSHIFT, PTE_R|PTE_A);
        uintptr_t saved_satp = read_csr(satp);
        write_csr(satp, ((uintptr_t)SATP_MODE_SV39 << 60) | page2ppn(block)); flush_tlb();
        assert(((read_csr(satp)&SATP64_PPN)<<PGSHIFT) != boot_pgdir_pa);
        memcpy(snapshot, root, sizeof(snapshot));
        cprintf("PRINTER_EXPECT root_pa=0x%016lx data_pa=0x%016lx\n",
                (unsigned long)page2pa(block), (unsigned long)page2pa(block+3));
        for (unsigned enabled = 0; enabled < 2; enabled++) {
            if (enabled) intr_enable(); else intr_disable();
            print_pgdir();
            assert(!!(read_csr(sstatus)&SSTATUS_SIE) == enabled);
            intr_disable();
            assert(!memcmp(snapshot, root, sizeof(snapshot)));
            assert(nr_free_pages() == before-5);
        }
        write_csr(satp, saved_satp); flush_tlb(); free_pages(block, 5);
        assert(nr_free_pages() == before);
        cprintf("PRINTER_PASS: active root, SIE=0/1, immutable tables, page-count recovery\n");
    }
    sbi_shutdown(); while (1) {}
}
