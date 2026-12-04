#include <vmm.h>
#include <sync.h>
#include <string.h>
#include <assert.h>
#include <stdio.h>
#include <error.h>
#include <pmm.h>
#include <riscv.h>
#include <kmalloc.h>
#include <proc.h>

/*
  vmm design include two parts: mm_struct (mm) & vma_struct (vma)
  mm is the memory manager for the set of continuous virtual memory
  area which have the same PDT. vma is a continuous virtual memory area.
  There a linear link list for vma & a redblack link list for vma in mm.
---------------
  mm related functions:
   golbal functions
     struct mm_struct * mm_create(void)
     void mm_destroy(struct mm_struct *mm)
     int do_pgfault(struct mm_struct *mm, uint32_t error_code, uintptr_t addr)
--------------
  vma related functions:
   global functions
     struct vma_struct * vma_create (uintptr_t vm_start, uintptr_t vm_end,...)
     void insert_vma_struct(struct mm_struct *mm, struct vma_struct *vma)
     struct vma_struct * find_vma(struct mm_struct *mm, uintptr_t addr)
   local functions
     inline void check_vma_overlap(struct vma_struct *prev, struct vma_struct *next)
---------------
   check correctness functions
     void check_vmm(void);
     void check_vma_struct(void);
     void check_pgfault(void);
*/

static void check_vmm(void);
static void check_vma_struct(void);

// mm_create -  alloc a mm_struct & initialize it.
struct mm_struct *
mm_create(void)
{
    struct mm_struct *mm = kmalloc(sizeof(struct mm_struct));

    if (mm != NULL)
    {
        list_init(&(mm->mmap_list));
        mm->mmap_cache = NULL;
        mm->pgdir = NULL;
        mm->map_count = 0;

        mm->sm_priv = NULL;

        set_mm_count(mm, 0);
        lock_init(&(mm->mm_lock));
    }
    return mm;
}

// vma_create - alloc a vma_struct & initialize it. (addr range: vm_start~vm_end)
struct vma_struct *
vma_create(uintptr_t vm_start, uintptr_t vm_end, uint32_t vm_flags)
{
    struct vma_struct *vma = kmalloc(sizeof(struct vma_struct));

    if (vma != NULL)
    {
        vma->vm_start = vm_start;
        vma->vm_end = vm_end;
        vma->vm_flags = vm_flags;
    }
    return vma;
}

// find_vma - find a vma  (vma->vm_start <= addr <= vma_vm_end)
struct vma_struct *
find_vma(struct mm_struct *mm, uintptr_t addr)
{
    struct vma_struct *vma = NULL;
    if (mm != NULL)
    {
        vma = mm->mmap_cache;
        if (!(vma != NULL && vma->vm_start <= addr && vma->vm_end > addr))
        {
            bool found = 0;
            list_entry_t *list = &(mm->mmap_list), *le = list;
            while ((le = list_next(le)) != list)
            {
                vma = le2vma(le, list_link);
                if (vma->vm_start <= addr && addr < vma->vm_end)
                {
                    found = 1;
                    break;
                }
            }
            if (!found)
            {
                vma = NULL;
            }
        }
        if (vma != NULL)
        {
            mm->mmap_cache = vma;
        }
    }
    return vma;
}

// check_vma_overlap - check if vma1 overlaps vma2 ?
static inline void
check_vma_overlap(struct vma_struct *prev, struct vma_struct *next)
{
    assert(prev->vm_start < prev->vm_end);
    assert(prev->vm_end <= next->vm_start);
    assert(next->vm_start < next->vm_end);
}

// insert_vma_struct -insert vma in mm's list link
void insert_vma_struct(struct mm_struct *mm, struct vma_struct *vma)
{
    assert(vma->vm_start < vma->vm_end);
    list_entry_t *list = &(mm->mmap_list);
    list_entry_t *le_prev = list, *le_next;

    list_entry_t *le = list;
    while ((le = list_next(le)) != list)
    {
        struct vma_struct *mmap_prev = le2vma(le, list_link);
        if (mmap_prev->vm_start > vma->vm_start)
        {
            break;
        }
        le_prev = le;
    }

    le_next = list_next(le_prev);

    /* check overlap */
    if (le_prev != list)
    {
        check_vma_overlap(le2vma(le_prev, list_link), vma);
    }
    if (le_next != list)
    {
        check_vma_overlap(vma, le2vma(le_next, list_link));
    }

    vma->vm_mm = mm;
    list_add_after(le_prev, &(vma->list_link));

    mm->map_count++;
}

// mm_destroy - free mm and mm internal fields
void mm_destroy(struct mm_struct *mm)
{
    assert(mm_count(mm) == 0);

    list_entry_t *list = &(mm->mmap_list), *le;
    while ((le = list_next(list)) != list)
    {
        list_del(le);
        kfree(le2vma(le, list_link)); // kfree vma
    }
    kfree(mm); // kfree mm
    mm = NULL;
}

int mm_map(struct mm_struct *mm, uintptr_t addr, size_t len, uint32_t vm_flags,
           struct vma_struct **vma_store)
{
    uintptr_t start = ROUNDDOWN(addr, PGSIZE), end = ROUNDUP(addr + len, PGSIZE);
    if (!USER_ACCESS(start, end))
    {
        return -E_INVAL;
    }

    assert(mm != NULL);

    int ret = -E_INVAL;

    struct vma_struct *vma;
    if ((vma = find_vma(mm, start)) != NULL && end > vma->vm_start)
    {
        goto out;
    }
    ret = -E_NO_MEM;

    if ((vma = vma_create(start, end, vm_flags)) == NULL)
    {
        goto out;
    }
    insert_vma_struct(mm, vma);
    if (vma_store != NULL)
    {
        *vma_store = vma;
    }
    ret = 0;

out:
    return ret;
}

//lab5 function3 2412351
/* Caller holds the source mm lock. Destination is a new, unpublished mm;
 * on failure it owns all partial VMAs/mappings and must be destroyed by caller. */
int dup_mmap(struct mm_struct *to, struct mm_struct *from)
{
    assert(to != NULL && from != NULL && to != from);
    assert(to->pgdir != NULL && from->pgdir != NULL);
    assert(mm_count(to) == 0 && list_empty(&to->mmap_list) && to->map_count == 0);
    list_entry_t *le = &from->mmap_list;
    while ((le = list_next(le)) != &from->mmap_list) {
        struct vma_struct *source = le2vma(le, list_link);
        struct vma_struct *copy = vma_create(source->vm_start, source->vm_end,
                                            source->vm_flags);
        if (copy == NULL) {
            return -E_NO_MEM;
        }
        insert_vma_struct(to, copy);
        int ret = copy_range(to->pgdir, from->pgdir, source->vm_start,
                             source->vm_end, 0);
        if (ret != 0) {
            return ret;
        }
    }
    return 0;
}



/* Lab5 COW challenge 2412351. A journal entry borrows a source PTE/Page;
 * only the child's actual leaf owns the extra page reference. */
struct cow_fork_entry {
    list_entry_t link;
    pte_t *source;
    pte_t original;
    uintptr_t va;
    struct Page *page;
    bool cow;
};

/* Zero means a supported walk, including a hole. Reject large leaves and
 * swapped/software-only entries rather than interpreting them as tables. */
static int cow_lookup(struct mm_struct *mm, uintptr_t va, pte_t **out)
{
    *out = NULL;
    if (mm == NULL || mm->pgdir == NULL || !USER_ACCESS(va, va + 1)) {
        return -E_FAULT;
    }
    pde_t entry = mm->pgdir[PDX1(va)];
    for (int level = 1; level >= 0; level--) {
        if (!(entry & PTE_V)) {
            return entry == 0 ? 0 : -E_FAULT;
        }
        if (entry & (PTE_R | PTE_W | PTE_X | PTE_COW)) {
            return -E_FAULT;
        }
        uintptr_t pa = PDE_ADDR(entry);
        if (PPN(pa) < nbase || PPN(pa) >= npage) {
            return -E_FAULT;
        }
        pte_t *table = KADDR(pa);
        if (level == 1) {
            entry = table[PDX0(va)];
        }
        else {
            pte_t *leaf = &table[PTX(va)];
            if (!(*leaf & PTE_V)) {
                return *leaf == 0 ? 0 : -E_FAULT;
            }
            if (!(*leaf & PTE_U) || !(*leaf & (PTE_R | PTE_X)) ||
                ((*leaf & PTE_W) && !(*leaf & PTE_R)) ||
                ((*leaf & PTE_COW) && ((*leaf & PTE_W) || !(*leaf & PTE_R))) ||
                (*leaf & PTE_G) || (*leaf >> 54)) {
                return -E_FAULT;
            }
            pa = PTE_ADDR(*leaf);
            if (PPN(pa) < nbase || PPN(pa) >= npage ||
                PageReserved(pa2page(pa)) || PageProperty(pa2page(pa)) ||
                page_ref(pa2page(pa)) <= 0) {
                return -E_FAULT;
            }
            *out = leaf;
        }
    }
    return 0;
}

void cow_fork_init(struct cow_fork_tx *tx)
{
    tx->from = NULL;
    tx->locked = 0;
    list_init(&tx->entries);
}

void cow_fork_finish(struct cow_fork_tx *tx)
{
    while (!list_empty(&tx->entries)) {
        struct cow_fork_entry *e = to_struct(list_next(&tx->entries),
                                            struct cow_fork_entry, link);
        list_del(&e->link);
        kfree(e);
    }
    if (tx->locked) {
        unlock_mm(tx->from);
    }
    cow_fork_init(tx);
}

int dup_mmap_cow(struct mm_struct *to, struct mm_struct *from, struct cow_fork_tx *tx)
{
    assert(to != NULL && from != NULL && to != from && !tx->locked);
    assert(to->pgdir != NULL && list_empty(&to->mmap_list) && mm_count(to) == 0);
    lock_mm(from);
    tx->from = from;
    tx->locked = 1;
    list_entry_t *le = &from->mmap_list;
    while ((le = list_next(le)) != &from->mmap_list) {
        struct vma_struct *vma = le2vma(le, list_link);
        if ((vma->vm_start & (PGSIZE - 1)) || (vma->vm_end & (PGSIZE - 1))) {
            return -E_INVAL;
        }
        struct vma_struct *copy = vma_create(vma->vm_start, vma->vm_end, vma->vm_flags);
        if (copy == NULL) {
            return -E_NO_MEM;
        }
        insert_vma_struct(to, copy); /* Own even partially populated tables. */
        for (uintptr_t va = vma->vm_start; va < vma->vm_end; va += PGSIZE) {
            pte_t *source;
            int ret = cow_lookup(from, va, &source);
            if (ret != 0) {
                return ret;
            }
            if (source == NULL) {
                continue;
            }
            pte_t old = *source;
            bool eligible = !!(old & (PTE_W | PTE_COW));
            struct Page *page = pte2page(old);
            if ((eligible && !(vma->vm_flags & VM_WRITE)) ||
                ((old & PTE_COW) && (old & PTE_W)) ||
                ((old & PTE_W) && page_ref(page) != 1) ||
                page_ref(page) == 2147483647) {
                return -E_INVAL;
            }
            list_entry_t *scan = &tx->entries;
            while ((scan = list_next(scan)) != &tx->entries) {
                struct cow_fork_entry *prior = to_struct(scan, struct cow_fork_entry, link);
                if (prior->page == page && (eligible || prior->cow)) {
                    return -E_INVAL; /* Unsupported writable intra-mm alias. */
                }
            }
            struct cow_fork_entry *e = kmalloc(sizeof(*e));
            if (e == NULL) {
                return -E_NO_MEM;
            }
            uint32_t flags = old & (PTE_R | PTE_W | PTE_X | PTE_U | PTE_SOFT);
            if (eligible) {
                flags = (flags & ~PTE_W) | PTE_COW;
            }
            ret = page_insert(to->pgdir, page, va, flags);
            if (ret != 0) {
                kfree(e);
                return ret;
            }
            e->source = source;
            e->original = old;
            e->page = page;
            e->va = va;
            e->cow = eligible;
            list_add_before(&tx->entries, &e->link);
        }
    }
    return 0; /* Parent still unchanged, and tx retains the source mm lock. */
}

void cow_fork_commit(struct cow_fork_tx *tx)
{
    if (!tx->locked) {
        return;
    }
    list_entry_t *le = &tx->entries;
    while ((le = list_next(le)) != &tx->entries) {
        struct cow_fork_entry *e = to_struct(le, struct cow_fork_entry, link);
        assert((*e->source & ~(PTE_A | PTE_D)) ==
               (e->original & ~(PTE_A | PTE_D)));
        if (e->original & PTE_W) {
            *e->source = (*e->source & ~PTE_W) | PTE_COW;
            tlb_invalidate(tx->from->pgdir, e->va);
        }
    }
}

/* mm_lock is held. Allocation is nonblocking; serialize the ref==1 decision
 * and replacement with local interrupts on this single-hart kernel. */
static int cow_resolve_locked(struct mm_struct *mm, uintptr_t addr)
{
    struct vma_struct *vma = find_vma(mm, addr);
    pte_t *pte;
    if (vma == NULL || !(vma->vm_flags & VM_WRITE) ||
        ((vma->vm_flags & VM_STACK) && addr < vma->vm_start + PGSIZE) ||
        cow_lookup(mm, addr, &pte) != 0 || pte == NULL ||
        !(*pte & PTE_COW) || (*pte & PTE_W)) {
        return -E_FAULT;
    }
    bool intr_flag;
    local_intr_save(intr_flag);
    struct Page *old = pte2page(*pte), *page = old;
    uint32_t flags = *pte & (PTE_R | PTE_X | PTE_U | PTE_SOFT | PTE_A | PTE_D);
    flags = (flags & ~PTE_COW) | PTE_W;
    if (page_ref(old) > 1) {
        page = alloc_page();
        if (page == NULL) {
            local_intr_restore(intr_flag);
            return -E_NO_MEM;
        }
        memcpy(page2kva(page), page2kva(old), PGSIZE);
        flags &= ~(PTE_A | PTE_D);
    }
    int ret = page_insert(mm->pgdir, page, ROUNDDOWN(addr, PGSIZE), flags);
    if (ret != 0 && page != old) {
        free_page(page);
    }
    if (ret == 0 && page != old && (flags & PTE_X)) {
        asm volatile("fence.i" ::: "memory");
    }
    local_intr_restore(intr_flag);
    return ret;
}

int cow_resolve_write(struct mm_struct *mm, uintptr_t addr)
{
    if (mm == NULL || !USER_ACCESS(addr, addr + 1)) {
        return -E_FAULT;
    }
    lock_mm(mm);
    int ret = cow_resolve_locked(mm, addr);
    unlock_mm(mm);
    return ret;
}

int user_write_begin(struct mm_struct *mm, uintptr_t addr, size_t len)
{
    if (len == 0 || len > (uintptr_t)-1 - addr ||
        (mm != NULL && (current == NULL || current->mm != mm))) {
        return -E_FAULT;
    }
    lock_mm(mm);
    if (!user_mem_check(mm, addr, len, 1)) {
        unlock_mm(mm);
        return -E_FAULT;
    }
    if (mm != NULL) {
        for (uintptr_t va = ROUNDDOWN(addr, PGSIZE); va < addr + len; va += PGSIZE) {
            pte_t *pte;
            int ret = cow_lookup(mm, va, &pte);
            if (ret == 0 && pte != NULL && !(*pte & PTE_W)) {
                ret = cow_resolve_locked(mm, va);
            }
            if (ret != 0 || pte == NULL) {
                unlock_mm(mm);
                return ret != 0 ? ret : -E_FAULT;
            }
        }
    }
    return 0; /* Keep mm locked through the final checked copy. */
}

bool copy_to_user_prepared(struct mm_struct *mm, void *dst, const void *src, size_t len)
{
    uintptr_t addr = (uintptr_t)dst;
    if (len == 0 || len > (uintptr_t)-1 - addr ||
        (mm != NULL && (current == NULL || current->mm != mm)) ||
        !user_mem_check(mm, addr, len, 1)) {
        return 0;
    }
    bool executable = 0;
    if (mm != NULL) {
        for (uintptr_t va = ROUNDDOWN(addr, PGSIZE); va < addr + len; va += PGSIZE) {
            pte_t *pte;
            if (cow_lookup(mm, va, &pte) != 0 || pte == NULL ||
                !(*pte & PTE_W) || (*pte & PTE_COW)) {
                return 0;
            }
            executable |= !!(*pte & PTE_X);
        }
    }
    memcpy(dst, src, len);
    if (executable) {
        asm volatile("fence.i" ::: "memory");
    }
    return 1;
}

void user_write_end(struct mm_struct *mm)
{
    unlock_mm(mm);
}

void exit_mmap(struct mm_struct *mm)
{
    assert(mm != NULL && mm_count(mm) == 0);
    pde_t *pgdir = mm->pgdir;
    list_entry_t *list = &(mm->mmap_list), *le = list;
    while ((le = list_next(le)) != list)
    {
        struct vma_struct *vma = le2vma(le, list_link);
        unmap_range(pgdir, vma->vm_start, vma->vm_end);
    }
    while ((le = list_next(le)) != list)
    {
        struct vma_struct *vma = le2vma(le, list_link);
        exit_range(pgdir, vma->vm_start, vma->vm_end);
    }
}

bool copy_from_user(struct mm_struct *mm, void *dst, const void *src, size_t len, bool writable)
{
    if (!user_mem_check(mm, (uintptr_t)src, len, writable))
    {
        return 0;
    }
    memcpy(dst, src, len);
    return 1;
}

bool copy_to_user(struct mm_struct *mm, void *dst, const void *src, size_t len)
{
#if LAB5_COW
    if (user_write_begin(mm, (uintptr_t)dst, len) != 0) {
        return 0;
    }
    bool ok = copy_to_user_prepared(mm, dst, src, len);
    user_write_end(mm);
    return ok;
#else
    if (!user_mem_check(mm, (uintptr_t)dst, len, 1))
    {
        return 0;
    }
    memcpy(dst, src, len);
    return 1;
#endif
}

// vmm_init - initialize virtual memory management
//          - now just call check_vmm to check correctness of vmm
void vmm_init(void)
{
    check_vmm();
}

// check_vmm - check correctness of vmm
static void
check_vmm(void)
{
    // size_t nr_free_pages_store = nr_free_pages();

    check_vma_struct();
    // check_pgfault();

    cprintf("check_vmm() succeeded.\n");
}

static void
check_vma_struct(void)
{
    // size_t nr_free_pages_store = nr_free_pages();

    struct mm_struct *mm = mm_create();
    assert(mm != NULL);

    int step1 = 10, step2 = step1 * 10;

    int i;
    for (i = step1; i >= 1; i--)
    {
        struct vma_struct *vma = vma_create(i * 5, i * 5 + 2, 0);
        assert(vma != NULL);
        insert_vma_struct(mm, vma);
    }

    for (i = step1 + 1; i <= step2; i++)
    {
        struct vma_struct *vma = vma_create(i * 5, i * 5 + 2, 0);
        assert(vma != NULL);
        insert_vma_struct(mm, vma);
    }

    list_entry_t *le = list_next(&(mm->mmap_list));

    for (i = 1; i <= step2; i++)
    {
        assert(le != &(mm->mmap_list));
        struct vma_struct *mmap = le2vma(le, list_link);
        assert(mmap->vm_start == i * 5 && mmap->vm_end == i * 5 + 2);
        le = list_next(le);
    }

    for (i = 5; i <= 5 * step2; i += 5)
    {
        struct vma_struct *vma1 = find_vma(mm, i);
        assert(vma1 != NULL);
        struct vma_struct *vma2 = find_vma(mm, i + 1);
        assert(vma2 != NULL);
        struct vma_struct *vma3 = find_vma(mm, i + 2);
        assert(vma3 == NULL);
        struct vma_struct *vma4 = find_vma(mm, i + 3);
        assert(vma4 == NULL);
        struct vma_struct *vma5 = find_vma(mm, i + 4);
        assert(vma5 == NULL);

        assert(vma1->vm_start == i && vma1->vm_end == i + 2);
        assert(vma2->vm_start == i && vma2->vm_end == i + 2);
    }

    for (i = 4; i >= 0; i--)
    {
        struct vma_struct *vma_below_5 = find_vma(mm, i);
        if (vma_below_5 != NULL)
        {
            cprintf("vma_below_5: i %x, start %x, end %x\n", i, vma_below_5->vm_start, vma_below_5->vm_end);
        }
        assert(vma_below_5 == NULL);
    }

    mm_destroy(mm);

    cprintf("check_vma_struct() succeeded!\n");
}
bool user_mem_check(struct mm_struct *mm, uintptr_t addr, size_t len, bool write)
{
    if (mm != NULL)
    {
        if (!USER_ACCESS(addr, addr + len))
        {
            return 0;
        }
        struct vma_struct *vma;
        uintptr_t start = addr, end = addr + len;
        while (start < end)
        {
            if ((vma = find_vma(mm, start)) == NULL || start < vma->vm_start)
            {
                return 0;
            }
            if (!(vma->vm_flags & ((write) ? VM_WRITE : VM_READ)))
            {
                return 0;
            }
            if (write && (vma->vm_flags & VM_STACK))
            {
                if (start < vma->vm_start + PGSIZE)
                { // check stack start & size
                    return 0;
                }
            }
            start = vma->vm_end;
        }
        return 1;
    }
    return KERN_ACCESS(addr, addr + len);
}
