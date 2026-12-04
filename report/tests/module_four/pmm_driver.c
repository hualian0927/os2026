/* Observe actual Best-Fit frees; no replacement memory algorithm. */
#include <pmm.c>
extern void observe_free(struct Page *, size_t);
static const struct pmm_manager *actual;
static struct pmm_manager observed;
static void observed_free(struct Page *base, size_t n) {
    observe_free(base, n);
    actual->free_pages(base, n);
}
void test_pmm_init(void) {
    extern char boot_page_table_sv39[];
    init_pmm_manager();page_init();
    boot_pgdir_va=(pde_t *)boot_page_table_sv39;
    boot_pgdir_pa=PADDR(boot_pgdir_va);
    actual=pmm_manager;observed=*actual;
    observed.free_pages=observed_free;pmm_manager=&observed;
}
