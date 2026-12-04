/* Exercise the actual SLOB and Best-Fit, independently of user ELF loading. */
#include <pmm.c>
#include <kmalloc.h>
#include <console.h>
#include <dtb.h>
extern void __alltraps(void);
static void *slots[64];
static size_t lengths[64];
static unsigned char tags[64];
void __noreturn __panic(const char *file,int line,const char *fmt,...) {
    clear_csr(sstatus,SSTATUS_SIE);cprintf("MANDATORY_HEAP_FAIL %s:%d ",file,line);
    va_list ap;va_start(ap,fmt);vcprintf(fmt,ap);va_end(ap);cprintf("\n");
    sbi_shutdown();while(1){}
}
void trap(struct trapframe *tf) { panic("Unexpected trap cause=%lu",tf->cause); }
static void verify(unsigned i) {
    if(slots[i])for(size_t j=0;j<lengths[i];j++)assert(((unsigned char *)slots[i])[j]==tags[i]);
}
int kern_init(void) {
    extern char edata[],end[];
    memset(edata,0,end-edata);clear_csr(sstatus,SSTATUS_SIE);write_csr(sie,0);
    write_csr(sscratch,0);write_csr(stvec,(uintptr_t)__alltraps);
    cons_init();dtb_init();init_pmm_manager();page_init();
    size_t baseline=nr_free_pages();unsigned random=0x2412351;
    for(unsigned step=0;step<1024;step++) {
        random=random*1664525u+1013904223u;
        unsigned i=(random>>16)%64;
        if(slots[i]){verify(i);kfree(slots[i]);slots[i]=NULL;}
        else {
            lengths[i]=1+((random>>5)%3000);tags[i]=(step*17+i)|1;
            slots[i]=kmalloc(lengths[i]);assert(slots[i]);
            memset(slots[i],tags[i],lengths[i]);
        }
        verify((i+13)%64);verify((i+39)%64);
    }
    for(unsigned i=0;i<64;i++){verify(i);kfree(slots[i]);slots[i]=NULL;}
    assert(nr_free_pages()==baseline);
    cprintf("PASS 1024 varied-size operations: live payloads intact, every empty arena returned\n");
    void *a=kmalloc(33),*b=kmalloc(PGSIZE),*c=kmalloc(2*PGSIZE);assert(a&&b&&c);
    memset(a,0x12,33);memset(b,0x34,PGSIZE);memset(c,0x56,2*PGSIZE);
    kfree(b);assert(((unsigned char *)a)[32]==0x12 && ((unsigned char *)c)[PGSIZE+1]==0x56);
    kfree(a);kfree(c);assert(nr_free_pages()==baseline);
    for(unsigned irq=0;irq<2;irq++) {
        if(irq)intr_enable();else intr_disable();
        a=kmalloc(127);assert(a && !!(read_csr(sstatus)&SSTATUS_SIE)==irq);
        kfree(a);assert(!!(read_csr(sstatus)&SSTATUS_SIE)==irq);
        assert(nr_free_pages()==baseline);
    }
    cprintf("MANDATORY_HEAP_PASS: actual small/big heap, page recovery, SIE=0/1\n");
    sbi_shutdown();while(1){}
}
