/* Actual COW/process/PMM functions. Metadata/failure fixture, NOT user execution. */
#include <proc.c>
#include <console.h>
#include <dtb.h>
#include <sbi.h>
extern void test_pmm_init(void),__alltraps(void);
extern void *__real_kmalloc(size_t);
extern void __real_kfree(void *);
static int budget=-1,heap_live;
static bool late_limit;
static uintptr_t vas[4]={USERBASE,USERBASE+PTSIZE,UTEXT,0x40001000};
static struct trapframe user_tf;
void __noreturn __panic(const char *file,int line,const char *fmt,...) {
    clear_csr(sstatus,SSTATUS_SIE);cprintf("COW_CHECK_FAIL %s:%d ",file,line);
    va_list ap;va_start(ap,fmt);vcprintf(fmt,ap);va_end(ap);cprintf("\n");
    sbi_shutdown();while(1){}
}
void trap(struct trapframe *tf) {panic("Unexpected fixture trap %lu",tf->cause);}
void __warn(const char *file,int line,const char *fmt,...) {panic("Unexpected warning");}
void kmonitor(struct trapframe *tf) {panic("No production init workload in fixture");}
void __wrap_schedule(void) {panic("No process execution in metadata fixture");}
bool test_allocation_allowed(void) {
    if(budget==0)return 0;if(budget>0)budget--;return 1;
}
void test_after_page_allocation(size_t n) {
    if(late_limit && n==KSTACKPAGE){late_limit=0;nr_process=MAX_PROCESS;}
}
void *__wrap_kmalloc(size_t n) {
    if(!test_allocation_allowed())return NULL;
    void *p=__real_kmalloc(n);if(p)heap_live++;return p;
}
void __wrap_kfree(void *p) {if(p)heap_live--;__real_kfree(p);}
static pte_t *leaf(struct proc_struct *p,uintptr_t va) {
    pte_t *pte=get_pte(p->mm->pgdir,va,0);assert(pte && (*pte&PTE_V));return pte;
}
static void reap(struct proc_struct *p) {
    /* Establish exit postconditions only. Real user exit is tested separately. */
    if(p->mm && mm_count_dec(p->mm)==0){exit_mmap(p->mm);put_pgdir(p->mm);mm_destroy(p->mm);}
    p->mm=NULL;p->state=PROC_ZOMBIE;
    assert(do_wait(p->pid,NULL)==0);
}
static struct proc_struct *child(uint32_t flags) {
    int pid=do_fork(flags,user_tf.gpr.sp,&user_tf);assert(pid>0);
    struct proc_struct *p=find_proc(pid);assert(p && p->parent==current && p->state==PROC_RUNNABLE);
    return p;
}
static void normalize(void) {
    for(unsigned i=0;i<4;i++)if(i!=2 && (*leaf(current,vas[i])&PTE_COW)) {
        assert(cow_resolve_write(current->mm,vas[i])==0);
    }
}
static void check_seed(void) {
    assert(current->mm->mm_lock==0 && mm_count(current->mm)==1);
    for(unsigned i=0;i<4;i++) {
        pte_t pte=*leaf(current,vas[i]);assert(page_ref(pte2page(pte))==1);
        assert(!(pte&PTE_COW) && (i==2?!(pte&PTE_W):!!(pte&PTE_W)));
        assert(*(unsigned char *)page2kva(pte2page(pte))==(unsigned char)(0x31+i));
    }
}
static void failure_tests(void) {
    pte_t bits[4];for(unsigned i=0;i<4;i++)bits[i]=*leaf(current,vas[i]);
    size_t pages=nr_free_pages();int heap=heap_live,failures=0;
    for(int n=0;n<96;n++) {
        budget=n;int pid=do_fork(0,user_tf.gpr.sp,&user_tf);budget=-1;
        if(pid>0){reap(find_proc(pid));normalize();break;}
        assert(pid==-E_NO_MEM);failures++;
        assert(nr_process==1 && current->cptr==NULL && list_empty(&proc_list));
        assert(nr_free_pages()==pages && heap_live==heap);check_seed();
        for(unsigned i=0;i<4;i++)assert(*leaf(current,vas[i])==bits[i]);
    }
    assert(failures>8 && failures<95);
    assert(nr_free_pages()==pages && heap_live==heap);check_seed();
    late_limit=1;assert(do_fork(0,user_tf.gpr.sp,&user_tf)==-E_NO_FREE_PROC);
    nr_process=1;assert(nr_free_pages()==pages && heap_live==heap);check_seed();
    for(unsigned i=0;i<4;i++)assert(*leaf(current,vas[i])==bits[i]);
    cprintf("PASS %d allocation failure points and late publication rejection: parent flags/refs/data intact\n",failures);
}
static void sharing_and_faults(void) {
    struct proc_struct *parent=current,*one=child(0);
    for(unsigned i=0;i<4;i++) {
        pte_t a=*leaf(parent,vas[i]),b=*leaf(one,vas[i]);assert(pte2page(a)==pte2page(b));
        assert(page_ref(pte2page(a))==2 && !(a&PTE_W) && !(b&PTE_W));
        assert(i==2?!(a&PTE_COW)&&!(b&PTE_COW):(a&PTE_COW)&&(b&PTE_COW));
    }
    pte_t unchanged=*leaf(one,vas[1]);size_t before=nr_free_pages();
    budget=0;assert(cow_resolve_write(one->mm,vas[1])==-E_NO_MEM);budget=-1;
    assert(*leaf(one,vas[1])==unchanged && nr_free_pages()==before);
    assert(cow_resolve_write(one->mm,vas[2])==-E_FAULT);
    assert(cow_resolve_write(one->mm,USERBASE+PGSIZE)==-E_FAULT);
    struct Page *old=pte2page(*leaf(parent,vas[0]));
    assert(cow_resolve_write(one->mm,vas[0])==0);
    struct Page *copy=pte2page(*leaf(one,vas[0]));assert(copy!=old && page_ref(copy)==1 && page_ref(old)==1);
    assert(!memcmp(page2kva(copy),page2kva(old),PGSIZE));
    *(unsigned char *)page2kva(copy)=0x99;
    assert(*(unsigned char *)page2kva(old)==0x31);
    before=nr_free_pages();budget=0;
    assert(cow_resolve_write(parent->mm,vas[0])==0);budget=-1;
    assert(pte2page(*leaf(parent,vas[0]))==old && page_ref(old)==1 && nr_free_pages()==before);
    current=one;struct proc_struct *grand=child(0);
    assert(pte2page(*leaf(one,vas[0]))==pte2page(*leaf(grand,vas[0])));
    assert(page_ref(copy)==2 && (*leaf(one,vas[0])&PTE_COW));
    assert(cow_resolve_write(grand->mm,vas[0])==0);
    assert(*(unsigned char *)page2kva(pte2page(*leaf(grand,vas[0])))==0x99);
    reap(grand);current=parent;reap(one);normalize();check_seed();
    cprintf("PASS shared/true-RO leaves, COW OOM, copy isolation, single-ref no-allocation and repeated fork\n");
}
static void copyout_preparation(void) {
    size_t baseline=nr_free_pages();
    struct Page *extra=alloc_page();assert(extra);
    memset(page2kva(extra),0x5a,PGSIZE);
    assert(page_insert(current->mm->pgdir,extra,USERBASE+PGSIZE,PTE_U|PTE_R|PTE_W)==0);
    struct proc_struct *one=child(0);
    pte_t second=*leaf(current,USERBASE+PGSIZE);
    budget=1;
    assert(user_write_begin(current->mm,USERBASE+PGSIZE-2,4)==-E_NO_MEM);
    budget=-1;
    assert(current->mm->mm_lock==0 && (*leaf(current,USERBASE)&PTE_W));
    assert(*leaf(current,USERBASE+PGSIZE)==second);
    assert(*(unsigned char *)page2kva(pte2page(*leaf(current,USERBASE)))==0x31);
    assert(*(unsigned char *)page2kva(extra)==0x5a);
    assert(user_write_begin(current->mm,USERBASE+PGSIZE-2,4)==0);
    user_write_end(current->mm);
    assert(pte2page(*leaf(current,USERBASE+PGSIZE))!=extra);
    reap(one);page_remove(current->mm->pgdir,USERBASE+PGSIZE);normalize();check_seed();
    assert(nr_free_pages()==baseline);
    cprintf("PASS cross-page kernel-write preparation/OOM: no payload write, valid partial split, lock/resources restored\n");
}
static void wait_copyout_failure(void) {
    size_t before=nr_free_pages();int objects=heap_live;
    struct proc_struct *holder=child(0),*target=child(0);
    assert(mm_count_dec(target->mm)==0);
    exit_mmap(target->mm);put_pgdir(target->mm);mm_destroy(target->mm);
    target->mm=NULL;target->state=PROC_ZOMBIE;target->exit_code=0x2468;
    pte_t bits=*leaf(current,USERBASE);
    assert((bits&PTE_COW) && page_ref(pte2page(bits))==2);
    budget=0;assert(do_wait(target->pid,(int *)USERBASE)==-E_INVAL);budget=-1;
    assert(find_proc(target->pid)==target && target->state==PROC_ZOMBIE);
    assert(*leaf(current,USERBASE)==bits && current->mm->mm_lock==0);
    reap(target);reap(holder);normalize();check_seed();
    assert(nr_free_pages()==before && heap_live==objects);
    cprintf("PASS actual do_wait COW-copyout OOM: zombie/hash/tree retained until a successful reap\n");
}
int kern_init(void) {
    extern char edata[],end[];
    memset(edata,0,end-edata);clear_csr(sstatus,SSTATUS_SIE);write_csr(sie,0);
    write_csr(sscratch,0);write_csr(stvec,(uintptr_t)__alltraps);
    cons_init();dtb_init();test_pmm_init();size_t total=nr_free_pages();
    proc_init();reap(initproc);initproc=NULL;
    struct mm_struct *mm=mm_create();assert(mm && setup_pgdir(mm)==0);
    assert(mm_map(mm,USERBASE,PTSIZE+PGSIZE,VM_READ|VM_WRITE,NULL)==0);
    assert(mm_map(mm,UTEXT,PGSIZE,VM_READ|VM_EXEC,NULL)==0);
    assert(mm_map(mm,0x40001000,PGSIZE,VM_READ|VM_WRITE,NULL)==0);
    mm_count_inc(mm);current->mm=mm;current->pgdir=PADDR(mm->pgdir);
    for(unsigned i=0;i<4;i++) {
        struct Page *page=alloc_page();assert(page);memset(page2kva(page),0x31+i,PGSIZE);
        assert(page_insert(mm->pgdir,page,vas[i],PTE_U|PTE_R|(i==2?PTE_X:PTE_W))==0);
    }
    user_tf.epc=UTEXT+4;user_tf.gpr.sp=USTACKTOP-64;user_tf.status=SSTATUS_SPIE|SSTATUS_SUM;
    size_t baseline=nr_free_pages();int heap=heap_live;
    failure_tests();sharing_and_faults();copyout_preparation();wait_copyout_failure();
    struct Page *page=pte2page(*leaf(current,USERBASE));
    assert(page_insert(mm->pgdir,page,USERBASE+PGSIZE,PTE_U|PTE_R|PTE_W)==0);
    assert(do_fork(0,user_tf.gpr.sp,&user_tf)==-E_INVAL);
    page_remove(mm->pgdir,USERBASE+PGSIZE);check_seed();
    struct proc_struct *shared=child(CLONE_VM);
    assert(shared->mm==mm && mm_count(mm)==2 && page_ref(page)==1);
    assert(*leaf(current,USERBASE)&PTE_W);
    struct proc_struct *private=child(0);
    assert(mm_count(mm)==2 && private->mm!=mm && page_ref(page)==2);
    assert(cow_resolve_write(private->mm,USERBASE)==0);
    assert(pte2page(*leaf(shared,USERBASE))==page && page_ref(page)==1);
    reap(private);normalize();reap(shared);check_seed();
    assert(nr_free_pages()==baseline && heap_live==heap);
    cprintf("PASS writable-alias rejection and unchanged CLONE_VM semantics\n");
    struct proc_struct *parent=current;current=NULL;idleproc=NULL;
    assert(mm_count_dec(mm)==0);exit_mmap(mm);put_pgdir(mm);mm_destroy(mm);kfree(parent);
    assert(heap_live==0 && nr_free_pages()==total);
    cprintf("COW_CHECK_PASS: actual production COW/PMM, no user execution in this fixture\n");
    sbi_shutdown();while(1){}
}
