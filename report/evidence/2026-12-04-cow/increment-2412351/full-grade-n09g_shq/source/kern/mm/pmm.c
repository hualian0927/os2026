#include <default_pmm.h>
#include <defs.h>
#include <error.h>
#include <kmalloc.h>
#include <memlayout.h>
#include <mmu.h>
#include <pmm.h>
#include <sbi.h>
#include <dtb.h>
#include <stdio.h>
#include <string.h>
#include <sync.h>
#include <vmm.h>
#include <riscv.h>

// virtual address of physical page array
struct Page *pages;
// amount of physical memory (in pages)
size_t npage = 0;
// The kernel image is mapped at VA=KERNBASE and PA=info.base
uint_t va_pa_offset;
// memory starts at 0x80000000 in RISC-V
const size_t nbase = DRAM_BASE / PGSIZE;

// virtual address of boot-time page directory
pde_t *boot_pgdir_va = NULL;
// physical address of boot-time page directory
uintptr_t boot_pgdir_pa;

// physical memory management
const struct pmm_manager *pmm_manager;

static void check_alloc_page(void);
static void check_pgdir(void);
static void check_boot_pgdir(void);

// init_pmm_manager - initialize a pmm_manager instance
static void init_pmm_manager(void)
{
    pmm_manager = &default_pmm_manager;
    cprintf("memory management: %s\n", pmm_manager->name);
    pmm_manager->init();
}

// init_memmap - call pmm->init_memmap to build Page struct for free memory
static void init_memmap(struct Page *base, size_t n)
{
    pmm_manager->init_memmap(base, n);
}

// alloc_pages - call pmm->alloc_pages to allocate a continuous n*PAGESIZE
// memory
struct Page *alloc_pages(size_t n)
{
    struct Page *page = NULL;
    bool intr_flag;
    local_intr_save(intr_flag);
    {
        page = pmm_manager->alloc_pages(n);
    }
    local_intr_restore(intr_flag);
    return page;
}

// free_pages - call pmm->free_pages to free a continuous n*PAGESIZE memory
void free_pages(struct Page *base, size_t n)
{
    bool intr_flag;
    local_intr_save(intr_flag);
    {
        pmm_manager->free_pages(base, n);
    }
    local_intr_restore(intr_flag);
}

// nr_free_pages - call pmm->nr_free_pages to get the size (nr*PAGESIZE)
// of current free memory
size_t nr_free_pages(void)
{
    size_t ret;
    bool intr_flag;
    local_intr_save(intr_flag);
    {
        ret = pmm_manager->nr_free_pages();
    }
    local_intr_restore(intr_flag);
    return ret;
}

//lab2 请补充你在lab2中的代码
//lab2 function1 2412351; migrated from Lab4 page_init (Lab2/3 origin).
static void page_init(void) {
    extern char end[];
    uint64_t mem_base = get_memory_base();
    uint64_t mem_size = get_memory_size();
    const uintptr_t memory_limit = KERNTOP - PHYSICAL_MEMORY_OFFSET;
    const uintptr_t kernel_begin_pa = KERNBASE - PHYSICAL_MEMORY_OFFSET;

    if (mem_base == 0 || mem_size == 0) {
        panic("page_init: invalid device-tree memory range");
    }
    if (mem_size > (uint64_t)-1 - mem_base) {
        panic("page_init: device-tree memory range overflows");
    }
    uint64_t mem_end = mem_base + mem_size;  // exclusive reported end
    uintptr_t managed_end = ROUNDDOWN(
        mem_end < memory_limit ? mem_end : memory_limit, PGSIZE);
    if (managed_end <= DRAM_BASE) {
        panic("page_init: no manageable DRAM pages");
    }

    va_pa_offset = PHYSICAL_MEMORY_OFFSET;
    uintptr_t kernel_end_pa = PADDR((uintptr_t)end);
    if (mem_base > kernel_begin_pa ||
        kernel_end_pa < kernel_begin_pa || kernel_end_pa >= managed_end) {
        panic("page_init: kernel is outside the usable memory range");
    }

    // pages[0] describes physical page nbase, including reserved DRAM pages.
    size_t last_ppn = PPN(managed_end);
    size_t page_count = last_ppn - nbase;
    uintptr_t pages_pa = ROUNDUP(kernel_end_pa, PGSIZE);
    // Check the multiplication and placement before writing any descriptors.
    if (pages_pa < kernel_end_pa || pages_pa > managed_end ||
        page_count > (managed_end - pages_pa) / sizeof(struct Page)) {
        panic("page_init: insufficient memory for page descriptors");
    }
    size_t pages_bytes = page_count * sizeof(struct Page);
    uintptr_t descriptors_end_pa = pages_pa + pages_bytes;

    npage = last_ppn;
    pages = (struct Page *)(pages_pa + va_pa_offset);
    for (size_t i = 0; i < page_count; i++) {
        struct Page *p = &pages[i];
        p->flags = 0;
        SetPageReserved(p);
        p->property = 0;
        set_page_ref(p, 0);
        list_init(&p->page_link);
        list_init(&p->pra_page_link);
        p->pra_vaddr = 0;
    }

    cprintf("physical memory map:\n");
    cprintf("  memory: 0x%016lx, [0x%016lx, 0x%016lx].\n",
            (unsigned long)mem_size, (unsigned long)mem_base,
            (unsigned long)(mem_end - 1));
    cprintf("  managed end (exclusive): 0x%016lx\n",
            (unsigned long)managed_end);

    // Preserve the partial page containing the descriptor array's tail.
    uintptr_t free_begin = ROUNDUP(descriptors_end_pa, PGSIZE);
    if (free_begin < managed_end) {
        init_memmap(pa2page(free_begin), (managed_end - free_begin) / PGSIZE);
    }
}


// boot_map_segment - setup&enable the paging mechanism
// parameters
//  la:   linear address of this memory need to map (after x86 segment map)
//  size: memory size
//  pa:   physical address of this memory
//  perm: permission of this memory
static void boot_map_segment(pde_t *pgdir, uintptr_t la, size_t size,
                             uintptr_t pa, uint32_t perm)
{
    assert(PGOFF(la) == PGOFF(pa));
    size_t n = ROUNDUP(size + PGOFF(la), PGSIZE) / PGSIZE;
    la = ROUNDDOWN(la, PGSIZE);
    pa = ROUNDDOWN(pa, PGSIZE);
    for (; n > 0; n--, la += PGSIZE, pa += PGSIZE)
    {
        pte_t *ptep = get_pte(pgdir, la, 1);
        assert(ptep != NULL);
        *ptep = pte_create(pa >> PGSHIFT, PTE_V | perm);
    }
}

// boot_alloc_page - allocate one page using pmm->alloc_pages(1)
// return value: the kernel virtual address of this allocated page
// note: this function is used to get the memory for PDT(Page Directory
// Table)&PT(Page Table)
static void *boot_alloc_page(void)
{
    struct Page *p = alloc_page();
    if (p == NULL)
    {
        panic("boot_alloc_page failed.\n");
    }
    return page2kva(p);
}

// pmm_init - setup a pmm to manage physical memory, build PDT&PT to setup
// paging mechanism
//         - check the correctness of pmm & paging mechanism, print PDT&PT
void pmm_init(void)
{
    // We need to alloc/free the physical memory (granularity is 4KB or other
    // size).
    // So a framework of physical memory manager (struct pmm_manager)is defined
    // in pmm.h
    // First we should init a physical memory manager(pmm) based on the
    // framework.
    // Then pmm can alloc/free the physical memory.
    // Now the first_fit/best_fit/worst_fit/buddy_system pmm are available.
    init_pmm_manager();

    // detect physical memory space, reserve already used memory,
    // then use pmm->init_memmap to create free page list
    page_init();

    // use pmm->check to verify the correctness of the alloc/free function in a
    // pmm
    check_alloc_page();

    // create boot_pgdir, an initial page directory(Page Directory Table, PDT)
    extern char boot_page_table_sv39[];
    boot_pgdir_va = (pte_t *)boot_page_table_sv39;
    boot_pgdir_pa = PADDR(boot_pgdir_va);

    check_pgdir();

    static_assert(KERNBASE % PTSIZE == 0 && KERNTOP % PTSIZE == 0);

    // now the basic virtual memory map(see memalyout.h) is established.
    // check the correctness of the basic virtual memory map.
    check_boot_pgdir();

    kmalloc_init();
}

// get_pte - get pte and return the kernel virtual address of this pte for la
//        - if the PT contians this pte didn't exist, alloc a page for PT
// parameter:
//  pgdir:  the kernel virtual base address of PDT
//  la:     the linear address need to map
//  create: a logical value to decide if alloc a page for PT
// return vaule: the kernel virtual address of this pte
pte_t *get_pte(pde_t *pgdir, uintptr_t la, bool create)
{
    pde_t *pdep1 = &pgdir[PDX1(la)];
    struct Page *new_pd = NULL; /* Lab4 rollback migration, 2412351. */
    if (!(*pdep1 & PTE_V))
    {
        struct Page *page;
        if (!create || (page = alloc_page()) == NULL)
        {
            return NULL;
        }
        set_page_ref(page, 1);
        uintptr_t pa = page2pa(page);
        memset(KADDR(pa), 0, PGSIZE);
        /* lab4/lab5 integration 2412351: Sv39 non-leaves carry no U/A/D.
         * User access is granted by the final leaf, not by table pointers. */
        *pdep1 = pte_create(page2ppn(page), PTE_V);
        new_pd = page;
    }

    pde_t *pdep0 = &((pde_t *)KADDR(PDE_ADDR(*pdep1)))[PDX0(la)];
    if (!(*pdep0 & PTE_V))
    {
        struct Page *page;
        if (!create || (page = alloc_page()) == NULL)
        {
            if (new_pd != NULL) {
                *pdep1 = 0;
                flush_tlb();
                assert(page_ref_dec(new_pd) == 0);
                free_page(new_pd);
            }
            return NULL;
        }
        set_page_ref(page, 1);
        uintptr_t pa = page2pa(page);
        memset(KADDR(pa), 0, PGSIZE);
        *pdep0 = pte_create(page2ppn(page), PTE_V);
    }
    return &((pte_t *)KADDR(PDE_ADDR(*pdep0)))[PTX(la)];
}

// get_page - get related Page struct for linear address la using PDT pgdir
struct Page *get_page(pde_t *pgdir, uintptr_t la, pte_t **ptep_store)
{
    pte_t *ptep = get_pte(pgdir, la, 0);
    if (ptep_store != NULL)
    {
        *ptep_store = ptep;
    }
    if (ptep != NULL && *ptep & PTE_V)
    {
        return pte2page(*ptep);
    }
    return NULL;
}

// page_remove_pte - free an Page sturct which is related linear address la
//                - and clean(invalidate) pte which is related linear address la
// note: PT is changed, so the TLB need to be invalidate
static inline void page_remove_pte(pde_t *pgdir, uintptr_t la, pte_t *ptep)
{
    if (*ptep & PTE_V)
    {
        struct Page *page = pte2page(*ptep);
        page_ref_dec(page);
        if (page_ref(page) == 0)
        {
            free_page(page);
        }
        *ptep = 0;
        tlb_invalidate(pgdir, la);
    }
}

void unmap_range(pde_t *pgdir, uintptr_t start, uintptr_t end)
{
    assert(start % PGSIZE == 0 && end % PGSIZE == 0);
    assert(USER_ACCESS(start, end));

    do
    {
        pte_t *ptep = get_pte(pgdir, start, 0);
        if (ptep == NULL)
        {
            start = ROUNDDOWN(start + PTSIZE, PTSIZE);
            continue;
        }
        if (*ptep != 0)
        {
            page_remove_pte(pgdir, start, ptep);
        }
        start += PGSIZE;
    } while (start != 0 && start < end);
}

void exit_range(pde_t *pgdir, uintptr_t start, uintptr_t end)
{
    assert(start % PGSIZE == 0 && end % PGSIZE == 0);
    assert(USER_ACCESS(start, end));

    uintptr_t d1start, d0start;
    int free_pt, free_pd0;
    pde_t *pd0, *pt, pde1, pde0;
    d1start = ROUNDDOWN(start, PDSIZE);
    d0start = ROUNDDOWN(start, PTSIZE);
    do
    {
        // level 1 page directory entry
        pde1 = pgdir[PDX1(d1start)];
        // if there is a valid entry, get into level 0
        // and try to free all page tables pointed to by
        // all valid entries in level 0 page directory,
        // then try to free this level 0 page directory
        // and update level 1 entry
        if (pde1 & PTE_V)
        {
            pd0 = page2kva(pde2page(pde1));
            // try to free all page tables
            do
            {
                pde0 = pd0[PDX0(d0start)];
                if (pde0 & PTE_V)
                {
                    pt = page2kva(pde2page(pde0));
                    // try to free page table
                    free_pt = 1;
                    for (int i = 0; i < NPTEENTRY; i++)
                        if (pt[i] & PTE_V)
                        {
                            free_pt = 0;
                            break;
                        }
                    // free it only when all entry are already invalid
                    if (free_pt)
                    {
                        free_page(pde2page(pde0));
                        pd0[PDX0(d0start)] = 0;
                    }
                }
                d0start += PTSIZE;
            } while (d0start != 0 && d0start < d1start + PDSIZE && d0start < end);
            /* lab5 function3 cleanup fix 2412351: an absent slot is not a
             * live table, and entries outside this VMA may still be live.
             * Inspect the entire middle table before releasing it. */
            free_pd0 = 1;
            for (int i = 0; i < NPDEENTRY; i++) {
                if (pd0[i] & PTE_V) {
                    free_pd0 = 0;
                    break;
                }
            }
            // free level 0 page directory only when all pde0s in it are already invalid
            if (free_pd0)
            {
                free_page(pde2page(pde1));
                pgdir[PDX1(d1start)] = 0;
            }
        }
        d1start += PDSIZE;
        d0start = d1start;
    } while (d1start != 0 && d1start < end);
}


//lab5 function3 2412351
/* Framework user mappings use 4 KiB leaves. Ordinary dup_mmap passes share=0.
 * share=1 explicitly shares page frames with the same permissions: it is
 * neither CLONE_VM (same mm) nor COW (write-protected private semantics).
 * A failure leaves partial output owned by caller; existing leaves are never
 * replaced. copy_mm destroys its whole new mm, including empty table pages. */
int copy_range(pde_t *to, pde_t *from, uintptr_t start, uintptr_t end, bool share)
{
    assert(to != NULL && from != NULL && to != from);
    assert(start % PGSIZE == 0 && end % PGSIZE == 0);
    assert(USER_ACCESS(start, end));
    while (start < end) {
        pte_t *source = get_pte(from, start, 0);
        if (source == NULL) {
            uintptr_t next = ROUNDDOWN(start + PTSIZE, PTSIZE);
            start = next < end ? next : end;
            continue;
        }
        if (*source & PTE_V) {
            pte_t *existing = get_pte(to, start, 0);
            if (existing != NULL && (*existing & PTE_V)) {
                return -E_INVAL;
            }
            struct Page *page = pte2page(*source);
            struct Page *copy = page;
            if (!share) {
                copy = alloc_page();
                if (copy == NULL) {
                    return -E_NO_MEM;
                }
                memcpy(page2kva(copy), page2kva(page), PGSIZE);
            }
            /* A/D are access history, not permissions. Private copies must
             * not inherit a claim of global translation or future COW bits. */
            uint32_t perm = *source & (PTE_R | PTE_W | PTE_X | PTE_U);
            int ret = page_insert(to, copy, start, perm);
            if (ret != 0) {
                if (!share) {
                    free_page(copy);
                }
                return ret;
            }
        }
        start += PGSIZE;
    }
    return 0;
}


//lab4 请补充你在lab4中的代码
//LAB4 function1 2412351; migrated from Lab4 page_insert.
int page_insert(pde_t *pgdir, struct Page *page, uintptr_t la, uint32_t perm)
{
    //获取页表项指针
    pte_t *ptep = get_pte(pgdir, la, 1);
    if (ptep == NULL)
    {
        return -E_NO_MEM;
    }
    // 处理 la 上可能已经存在的旧映射
    /* A same-page remap only replaces flags: never free the live page. */
    /*
        *ptep & PTE_V：检查该 PTE 是否有效（已存在映射）。

        pte2page(*ptep)：从 PTE 中取出它当前指向的物理页。

        pte2page(*ptep) != page：判断旧映射是否指向不同的物理页。
    */
    if (!(*ptep & PTE_V) || pte2page(*ptep) != page)//只要旧映射无效，或者旧映射指向的不是同一个物理页，就先"拆除"旧映射
    {
        page_ref_inc(page);//新页的引用计数加 1
        page_remove_pte(pgdir, la, ptep);//移除 la 上的旧映射
    }
    *ptep = pte_create(page2ppn(page), perm);
    tlb_invalidate(pgdir, la);
    return 0;
}

//LAB4 function1 2412351; migrated from Lab4 page_remove.
void page_remove(pde_t *pgdir, uintptr_t la)
{
    pte_t *ptep = get_pte(pgdir, la, 0);
    if (ptep != NULL)
    {
        page_remove_pte(pgdir, la, ptep);
    }
}



// invalidate a TLB entry, but only if the page tables being
// edited are the ones currently in use by the processor.
void tlb_invalidate(pde_t *pgdir, uintptr_t la)
{
    asm volatile("sfence.vma %0" : : "r"(la) : "memory");
}

// pgdir_alloc_page - call alloc_page & page_insert functions to
//                  - allocate a page size memory & setup an addr map
//                  - pa<->la with linear address la and the PDT pgdir
struct Page *pgdir_alloc_page(pde_t *pgdir, uintptr_t la, uint32_t perm)
{
    struct Page *page = alloc_page();
    if (page != NULL)
    {
        if (page_insert(pgdir, page, la, perm) != 0)
        {
            free_page(page);
            return NULL;
        }
        // swap_map_swappable(check_mm_struct, la, page, 0);
        page->pra_vaddr = la;
        assert(page_ref(page) == 1);
        // cprintf("get No. %d  page: pra_vaddr %x, pra_link.prev %x,
        // pra_link_next %x in pgdir_alloc_page\n", (page-pages),
        // page->pra_vaddr,page->pra_page_link.prev,
        // page->pra_page_link.next);
    }

    return page;
}

static void check_alloc_page(void)
{
    pmm_manager->check();
    cprintf("check_alloc_page() succeeded!\n");
}

static void check_pgdir(void)
{
    // assert(npage <= KMEMSIZE / PGSIZE);
    // The memory starts at 2GB in RISC-V
    // so npage is always larger than KMEMSIZE / PGSIZE
    size_t nr_free_store;

    nr_free_store = nr_free_pages();

    assert(npage <= KERNTOP / PGSIZE);
    assert(boot_pgdir_va != NULL && (uint32_t)PGOFF(boot_pgdir_va) == 0);
    assert(get_page(boot_pgdir_va, 0x0, NULL) == NULL);

    struct Page *p1, *p2;
    p1 = alloc_page();
    assert(page_insert(boot_pgdir_va, p1, 0x0, 0) == 0);

    pte_t *ptep;
    assert((ptep = get_pte(boot_pgdir_va, 0x0, 0)) != NULL);
    assert(pte2page(*ptep) == p1);
    assert(page_ref(p1) == 1);

    ptep = (pte_t *)KADDR(PDE_ADDR(boot_pgdir_va[0]));
    ptep = (pte_t *)KADDR(PDE_ADDR(ptep[0])) + 1;
    assert(get_pte(boot_pgdir_va, PGSIZE, 0) == ptep);

    p2 = alloc_page();
    assert(page_insert(boot_pgdir_va, p2, PGSIZE, PTE_U | PTE_W) == 0);
    assert((ptep = get_pte(boot_pgdir_va, PGSIZE, 0)) != NULL);
    assert(*ptep & PTE_U);
    assert(*ptep & PTE_W);
    /* lab4/lab5 integration 2412351: retain the leaf permission checks above,
     * and validate both table levels against the Sv39 non-leaf encoding. */
    assert((boot_pgdir_va[0] & (PTE_U | PTE_A | PTE_D | PTE_R | PTE_W | PTE_X)) == 0);
    pde_t *checked_pd0 = KADDR(PDE_ADDR(boot_pgdir_va[0]));
    assert((checked_pd0[0] & (PTE_U | PTE_A | PTE_D | PTE_R | PTE_W | PTE_X)) == 0);
    assert(page_ref(p2) == 1);

    assert(page_insert(boot_pgdir_va, p1, PGSIZE, 0) == 0);
    assert(page_ref(p1) == 2);
    assert(page_ref(p2) == 0);
    assert((ptep = get_pte(boot_pgdir_va, PGSIZE, 0)) != NULL);
    assert(pte2page(*ptep) == p1);
    assert((*ptep & PTE_U) == 0);

    page_remove(boot_pgdir_va, 0x0);
    assert(page_ref(p1) == 1);
    assert(page_ref(p2) == 0);

    page_remove(boot_pgdir_va, PGSIZE);
    assert(page_ref(p1) == 0);
    assert(page_ref(p2) == 0);

    assert(page_ref(pde2page(boot_pgdir_va[0])) == 1);

    pde_t *pd1 = boot_pgdir_va, *pd0 = page2kva(pde2page(boot_pgdir_va[0]));
    free_page(pde2page(pd0[0]));
    free_page(pde2page(pd1[0]));
    boot_pgdir_va[0] = 0;
    flush_tlb();

    assert(nr_free_store == nr_free_pages());

    cprintf("check_pgdir() succeeded!\n");
}

static void check_boot_pgdir(void)
{
    size_t nr_free_store;
    pte_t *ptep;
    int i;

    nr_free_store = nr_free_pages();

    for (i = ROUNDDOWN(KERNBASE, PGSIZE); i < npage * PGSIZE; i += PGSIZE)
    {
        assert((ptep = get_pte(boot_pgdir_va, (uintptr_t)KADDR(i), 0)) != NULL);
        assert(PTE_ADDR(*ptep) == i);
    }

    assert(boot_pgdir_va[0] == 0);

    struct Page *p;
    p = alloc_page();
    assert(page_insert(boot_pgdir_va, p, 0x100, PTE_W | PTE_R) == 0);
    assert(page_ref(p) == 1);
    assert(page_insert(boot_pgdir_va, p, 0x100 + PGSIZE, PTE_W | PTE_R) == 0);
    assert(page_ref(p) == 2);

    const char *str = "ucore: Hello world!!";
    strcpy((void *)0x100, str);
    assert(strcmp((void *)0x100, (void *)(0x100 + PGSIZE)) == 0);

    *(char *)(page2kva(p) + 0x100) = '\0';
    assert(strlen((const char *)0x100) == 0);

    pde_t *pd1 = boot_pgdir_va, *pd0 = page2kva(pde2page(boot_pgdir_va[0]));
    free_page(p);
    free_page(pde2page(pd0[0]));
    free_page(pde2page(pd1[0]));
    boot_pgdir_va[0] = 0;
    flush_tlb();

    assert(nr_free_store == nr_free_pages());

    cprintf("check_boot_pgdir() succeeded!\n");
}

// perm2str - use string 'u,r,w,-' to present the permission
static const char *perm2str(int perm)
{
    static char str[4];
    str[0] = (perm & PTE_U) ? 'u' : '-';
    str[1] = 'r';
    str[2] = (perm & PTE_W) ? 'w' : '-';
    str[3] = '\0';
    return str;
}

// get_pgtable_items - In [left, right] range of PDT or PT, find a continuous
// linear addr space
//                  - (left_store*X_SIZE~right_store*X_SIZE) for PDT or PT
//                  - X_SIZE=PTSIZE=4M, if PDT; X_SIZE=PGSIZE=4K, if PT
// paramemters:
//  left:        no use ???
//  right:       the high side of table's range
//  start:       the low side of table's range
//  table:       the beginning addr of table
//  left_store:  the pointer of the high side of table's next range
//  right_store: the pointer of the low side of table's next range
//  return value: 0 - not a invalid item range, perm - a valid item range with
//  perm permission
static int get_pgtable_items(size_t left, size_t right, size_t start,
                             uintptr_t *table, size_t *left_store,
                             size_t *right_store)
{
    if (start >= right)
    {
        return 0;
    }
    while (start < right && !(table[start] & PTE_V))
    {
        start++;
    }
    if (start < right)
    {
        if (left_store != NULL)
        {
            *left_store = start;
        }
        int perm = (table[start++] & PTE_USER);
        while (start < right && (table[start] & PTE_USER) == perm)
        {
            start++;
        }
        if (right_store != NULL)
        {
            *right_store = start;
        }
        return perm;
    }
    return 0;
}

/* lab5 function1 integration 2412351: inspect the active base-Sv39 tables.
 * The legacy helpers above assume older permission/level conventions. Do not
 * use them to infer R/X, follow a superpage, or print a noncanonical VA. */
static uintptr_t
sv39_print_va(uintptr_t low) {
    const uintptr_t sign = (uintptr_t)1 << 38;
    return (low & sign) ? low | ~(((uintptr_t)1 << 39) - 1) : low;
}

static uintptr_t
sv39_print_pa(pte_t entry) {
    return ((entry >> PTE_PPN_SHIFT) & SATP64_PPN) << PGSHIFT;
}

/* Only dereference page-table pages in the framework's known direct RAM map.
 * Leaf targets may be MMIO: they are printed, never dereferenced here. */
static bool
sv39_print_table_ok(uintptr_t pa) {
    if (va_pa_offset == 0 || npage <= nbase || (pa & (PGSIZE - 1))) {
        return 0;
    }
    uintptr_t first = KERNBASE - va_pa_offset;
    uintptr_t limit = KERNTOP - va_pa_offset;
    uintptr_t ram_end = npage << PGSHIFT;
    if (ram_end < limit) {
        limit = ram_end;
    }
    return pa >= first && pa < limit && PGSIZE <= limit - pa;
}

static bool
sv39_print_leaf_ok(pte_t entry, unsigned shift) {
    const pte_t high_reserved = ~(((pte_t)1 << 54) - 1);
    return (entry & PTE_V) && !(entry & high_reserved) &&
        (entry & (PTE_R | PTE_X)) &&
        !((entry & PTE_W) && !(entry & PTE_R)) &&
        !(sv39_print_pa(entry) & (((uintptr_t)1 << shift) - 1));
}

static void
sv39_print_walk(uintptr_t table_pa, int level, uintptr_t prefix,
                uintptr_t ancestors[3], unsigned depth, bool global) {
    if (!sv39_print_table_ok(table_pa)) {
        cprintf("L%d table unavailable: PA=0x%016lx (outside direct RAM map)\n",
                level, (unsigned long)table_pa);
        return;
    }
    for (unsigned i = 0; i < depth; i++) {
        if (ancestors[i] == table_pa) {
            cprintf("L%d table cycle: PA=0x%016lx\n", level, (unsigned long)table_pa);
            return;
        }
    }
    ancestors[depth] = table_pa;
    const pte_t *table = (const pte_t *)KADDR(table_pa);
    const unsigned shift = PGSHIFT + 9 * level;
    const uintptr_t span = (uintptr_t)1 << shift;
    const pte_t high_reserved = ~(((pte_t)1 << 54) - 1);
    for (size_t i = 0; i < NPTEENTRY; i++) {
        pte_t entry = table[i];
        if (!(entry & PTE_V)) {
            continue;
        }
        uintptr_t low = prefix | ((uintptr_t)i << shift);
        uintptr_t va = sv39_print_va(low);
        uintptr_t pa = sv39_print_pa(entry);
        if ((entry & high_reserved) || ((entry & PTE_W) && !(entry & PTE_R))) {
            cprintf("L%d invalid PTE: VA=0x%016lx raw=0x%016lx (reserved bits/permissions)\n",
                    level, (unsigned long)va, (unsigned long)entry);
            continue;
        }
        if (entry & (PTE_R | PTE_X)) {
            if (!sv39_print_leaf_ok(entry, shift)) {
                cprintf("L%d misaligned leaf: VA=0x%016lx PA=0x%016lx\n",
                        level, (unsigned long)va, (unsigned long)pa);
                continue;
            }
            /* Coalesce only equal attributes and contiguous PA/VA leaves.
             * Root indices 255/256 straddle Sv39's noncanonical hole. */
            size_t last = i;
            while (last + 1 < NPTEENTRY && !(level == 2 && last == 255)) {
                pte_t next = table[last + 1];
                if (!sv39_print_leaf_ok(next, shift) ||
                    (next & 0x3ff) != (entry & 0x3ff) ||
                    sv39_print_pa(next) != pa + (last + 1 - i) * span) {
                    break;
                }
                last++;
            }
            uintptr_t length = (last - i + 1) * span;
            cprintf("L%d leaf VA [0x%016lx,0x%016lx] -> PA [0x%016lx,0x%016lx] "
                    "page=%lu perm=%c%c%c%c G=%u A=%u D=%u\n",
                    level, (unsigned long)va, (unsigned long)(va + length - 1),
                    (unsigned long)pa, (unsigned long)(pa + length - 1),
                    (unsigned long)span,
                    (entry & PTE_R) ? 'r' : '-', (entry & PTE_W) ? 'w' : '-',
                    (entry & PTE_X) ? 'x' : '-', (entry & PTE_U) ? 'u' : '-',
                    !!(global || (entry & PTE_G)), !!(entry & PTE_A), !!(entry & PTE_D));
            i = last;
        } else if (level == 0 || (entry & (PTE_U | PTE_A | PTE_D))) {
            cprintf("L%d invalid non-leaf: VA=0x%016lx raw=0x%016lx "
                    "(last level or reserved U/A/D)\n",
                    level, (unsigned long)va, (unsigned long)entry);
        } else {
            cprintf("L%d table VA [0x%016lx,0x%016lx] -> PA=0x%016lx\n",
                    level, (unsigned long)va, (unsigned long)(va + span - 1),
                    (unsigned long)pa);
            sv39_print_walk(pa, level - 1, low, ancestors, depth + 1,
                            global || (entry & PTE_G));
        }
    }
}

void
print_pgdir(void) {
    bool intr_flag;
    local_intr_save(intr_flag);
    /* Prevent a local context switch during the active-root snapshot/walk. */
    uintptr_t satp = read_csr(satp);
    unsigned mode = (satp & SATP64_MODE) >> 60;
    if (mode != SATP_MODE_SV39) {
        cprintf("page table: satp mode=%u; Sv39 walk unavailable\n", mode);
    } else {
        uintptr_t root_pa = (satp & SATP64_PPN) << PGSHIFT;
        uintptr_t ancestors[3];
        cprintf("Sv39 page table: satp=0x%016lx root_pa=0x%016lx "
                "(inclusive ranges)\n", (unsigned long)satp, (unsigned long)root_pa);
        sv39_print_walk(root_pa, 2, 0, ancestors, 0, 0);
    }
    local_intr_restore(intr_flag);
}
