/* Expose initialization only; all memory algorithms remain production code. */
#include <pmm.c>
extern bool test_allocation_allowed(void);
extern void test_after_page_allocation(size_t n);
static const struct pmm_manager *actual;
static struct pmm_manager guarded;
static struct Page *guarded_alloc(size_t n) {
    if (!test_allocation_allowed()) return NULL;
    struct Page *page = actual->alloc_pages(n);
    if (page) test_after_page_allocation(n);
    return page;
}
void test_pmm_init(void) {
    extern char boot_page_table_sv39[];
    init_pmm_manager();page_init();
    boot_pgdir_va=(pde_t *)boot_page_table_sv39;boot_pgdir_pa=PADDR(boot_pgdir_va);
    actual=pmm_manager;guarded=*actual;guarded.alloc_pages=guarded_alloc;pmm_manager=&guarded;
}
