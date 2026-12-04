/* Actual production exit_range, on a fresh inactive root. No user MMU access. */
#include <pmm.c>
#include <console.h>
#include <dtb.h>
#include <trap.h>
#ifndef PROBE_CASE
#define PROBE_CASE 0
#endif
void __noreturn __panic(const char *file, int line, const char *fmt, ...) {
    cprintf("EXIT_RANGE_FAIL %s:%d ",file,line);
    va_list ap;va_start(ap,fmt);vcprintf(fmt,ap);va_end(ap);cprintf("\n");
    sbi_shutdown();while(1){}
}
void trap(struct trapframe *tf) { panic("Unexpected trap %lu",tf->cause); }
int kern_init(void) {
    extern char edata[],end[];
    memset(edata,0,end-edata);clear_csr(sstatus,SSTATUS_SIE);write_csr(sie,0);
    cons_init();dtb_init();init_pmm_manager();page_init();
    size_t before=nr_free_pages();
    struct Page *root=alloc_page();assert(root);
    pde_t *dir=page2kva(root);memset(dir,0,PGSIZE);
    uintptr_t first=USERBASE,other=USERBASE+2*PTSIZE;
    struct Page *one=alloc_page();assert(one);
    assert(page_insert(dir,one,first,PTE_R|PTE_W)==0);
    if(PROBE_CASE==0) {
        page_remove(dir,first);
        exit_range(dir,first,first+PTSIZE+PGSIZE);
        cprintf("SPARSE_RELEASE before=%lu after=%lu root=%lx\n",before,nr_free_pages(),dir[0]);
        assert(dir[0]==0 && nr_free_pages()==before-1);
    } else {
        struct Page *two=alloc_page();assert(two);
        assert(page_insert(dir,two,other,PTE_R|PTE_W)==0);
        page_remove(dir,first);exit_range(dir,first,first+PGSIZE);
        cprintf("OUTSIDE_PRESERVATION root=%lx mapping=%p expected=%p\n",dir[0],get_page(dir,other,NULL),two);
        assert(get_page(dir,other,NULL)==two && page_ref(two)==1);
        page_remove(dir,other);exit_range(dir,other,other+PGSIZE);
        assert(dir[0]==0 && nr_free_pages()==before-1);
    }
    free_page(root);assert(nr_free_pages()==before);
    cprintf("EXIT_RANGE_PASS case=%d\n",PROBE_CASE);sbi_shutdown();while(1){}
}
