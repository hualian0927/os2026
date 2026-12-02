#ifndef MODULE_TWO_PMM_H
#define MODULE_TWO_PMM_H
#include <mmu.h>
#include <memlayout.h>
#include <assert.h>
extern pde_t *boot_pgdir_va;
extern uintptr_t boot_pgdir_pa;
extern char bootstack[], bootstacktop[];
struct Page *alloc_pages(size_t n);
void free_pages(struct Page *page, size_t n);
size_t nr_free_pages(void);
void *test_page2kva(struct Page *page);
struct Page *test_kva2page(void *ptr);
#define alloc_page() alloc_pages(1)
#define free_page(p) free_pages(p, 1)
#define page2kva(p) test_page2kva(p)
#define kva2page(p) test_kva2page(p)
#define PADDR(p) ((uintptr_t)(p))
struct Page *pgdir_alloc_page(pde_t *pgdir, uintptr_t va, uint32_t perm);
void unmap_range(pde_t *pgdir, uintptr_t start, uintptr_t end);
void exit_range(pde_t *pgdir, uintptr_t start, uintptr_t end);
static inline void flush_tlb(void) {}
#endif
