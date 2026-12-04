/* Real proc.c/vmm.c/pmm.c, SLOB and Best-Fit. No running child in this fixture. */
#include <proc.c>
#include <console.h>
#include <dtb.h>
#include <sbi.h>
static int budget=-1, heap_live;
static unsigned allocations;
static bool late_limit;
static uintptr_t addresses[4]={USERBASE,USERBASE+PTSIZE,UTEXT,0x40001000};
static struct Page *parent_pages[4];
static pte_t parent_bits[4];
static unsigned char parent_bytes[4][PGSIZE];
static struct trapframe user_tf;
extern void test_pmm_init(void),test_lab5_process_create(void),__alltraps(void);
extern void *__real_kmalloc(size_t n);
extern void __real_kfree(void *p);

void __noreturn __panic(const char *file,int line,const char *fmt,...) {
    clear_csr(sstatus,SSTATUS_SIE);cprintf("MODULE_THREE_FAIL %s:%d ",file,line);
    va_list ap;va_start(ap,fmt);vcprintf(fmt,ap);va_end(ap);cprintf("\n");
    sbi_shutdown();while(1){}
}
void trap(struct trapframe *tf) { panic("Unexpected trap %lu epc=%lx tval=%lx",tf->cause,tf->epc,tf->tval); }
void __warn(const char *file,int line,const char *fmt,...) { panic("Unexpected warning %s:%d",file,line); }
/* Link guards for paths outside this fixture; they never return fake success. */
void kmonitor(struct trapframe *tf) { panic("Monitor must not run in metadata fixture"); }
void __wrap_schedule(void) { panic("Real process scheduling is outside this fixture"); }
bool test_allocation_allowed(void) {
    allocations++;
    if(budget==0)return 0;
    if(budget>0)budget--;
    return 1;
}
void test_after_page_allocation(size_t n) {
    if(late_limit && n==KSTACKPAGE){late_limit=0;nr_process=MAX_PROCESS;}
}
void *__wrap_kmalloc(size_t n) {
    if(!test_allocation_allowed())return NULL;
    void *p=__real_kmalloc(n);if(p)heap_live++;return p;
}
void __wrap_kfree(void *p) { if(p)heap_live--;__real_kfree(p); }

static void destroy_mm(struct mm_struct *mm) {
    if(mm && mm_count_dec(mm)==0){exit_mmap(mm);put_pgdir(mm);mm_destroy(mm);}
}
static void reap_fixture_child(struct proc_struct *child) {
    int pid=child->pid;
    /* Fixture establishes exit's postconditions; this is NOT do_exit testing. */
    destroy_mm(child->mm);child->mm=NULL;
    child->exit_code=0x1234;child->state=PROC_ZOMBIE;
    assert(do_wait(pid,NULL)==0 && find_proc(pid)==NULL);
}
static struct proc_struct *fork_child(uint32_t flags) {
    int before=nr_process;int pid=do_fork(flags,user_tf.gpr.sp,&user_tf);
    assert(pid>0);struct proc_struct *child=find_proc(pid);assert(child);
    assert(nr_process==before+1 && child->parent==current && child->state==PROC_RUNNABLE);
    assert(child->wait_state==0 && child->cptr==NULL && child->runs==0);
    assert(child->tf==(struct trapframe *)(child->kstack+KSTACKSIZE)-1);
    assert(child->tf->gpr.a0==0 && child->tf->gpr.sp==user_tf.gpr.sp);
    assert(child->tf->epc==user_tf.epc && child->tf->gpr.s2==user_tf.gpr.s2);
    assert(child->tf->status==user_tf.status && child->context.ra==(uintptr_t)forkret);
    assert(child->context.sp==(uintptr_t)child->tf && child->pgdir==PADDR(child->mm->pgdir));
    assert(!memcmp(child->name,current->name,sizeof(child->name)));
    return child;
}
static void check_parent(void) {
    assert(mm_count(current->mm)==1 && current->mm->mm_lock==0);
    for(unsigned i=0;i<4;i++) {
        pte_t *pte=get_pte(current->mm->pgdir,addresses[i],0);
        assert(pte && *pte==parent_bits[i]);
        assert(pte2page(*pte)==parent_pages[i] && page_ref(parent_pages[i])==1);
        assert(!memcmp(page2kva(parent_pages[i]),parent_bytes[i],PGSIZE));
    }
}
static void make_parent_mm(void) {
    struct mm_struct *mm=mm_create();assert(mm && setup_pgdir(mm)==0);
    assert(mm_map(mm,USERBASE,PTSIZE+PGSIZE,VM_READ|VM_WRITE,NULL)==0);
    assert(mm_map(mm,UTEXT,PGSIZE,VM_READ|VM_EXEC,NULL)==0);
    assert(mm_map(mm,0x40001000,PGSIZE,VM_READ|VM_WRITE,NULL)==0);
    assert(mm_map(mm,0x1200000,PGSIZE,VM_READ,NULL)==0); /* Entirely unmapped VMA. */
    mm_count_inc(mm);current->mm=mm;current->pgdir=PADDR(mm->pgdir);
    for(unsigned i=0;i<4;i++) {
        parent_pages[i]=alloc_page();assert(parent_pages[i]);
        uint32_t perm=PTE_U|PTE_R|(i==2?PTE_X:PTE_W);
        assert(page_insert(mm->pgdir,parent_pages[i],addresses[i],perm)==0);
        for(size_t j=0;j<PGSIZE;j++)parent_bytes[i][j]=(i*73+j*11)&255;
        memcpy(page2kva(parent_pages[i]),parent_bytes[i],PGSIZE);
        parent_bits[i]=*get_pte(mm->pgdir,addresses[i],0);
    }
}
static void check_private(struct proc_struct *child) {
    assert(child->mm!=current->mm && mm_count(child->mm)==1 && child->mm->map_count==4);
    list_entry_t *a=list_next(&current->mm->mmap_list),*b=list_next(&child->mm->mmap_list);
    while(a!=&current->mm->mmap_list) {
        assert(b!=&child->mm->mmap_list);
        struct vma_struct *x=le2vma(a,list_link),*y=le2vma(b,list_link);
        assert(x!=y && y->vm_mm==child->mm && x->vm_start==y->vm_start);
        assert(x->vm_end==y->vm_end && x->vm_flags==y->vm_flags);
        a=list_next(a);b=list_next(b);
    }
    assert(b==&child->mm->mmap_list);
    for(unsigned i=0;i<4;i++) {
        pte_t *p=get_pte(child->mm->pgdir,addresses[i],0);assert(p && (*p&PTE_V));
        struct Page *copy=pte2page(*p);assert(copy!=parent_pages[i] && page_ref(copy)==1);
        assert((*p&PTE_USER)==(parent_bits[i]&PTE_USER));
        assert(!memcmp(page2kva(copy),parent_bytes[i],PGSIZE));
        ((unsigned char *)page2kva(copy))[0]^=0xff;
        assert(!memcmp(page2kva(parent_pages[i]),parent_bytes[i],PGSIZE));
    }
    assert(get_page(child->mm->pgdir,USERBASE+PGSIZE,NULL)==NULL);
    assert(get_page(child->mm->pgdir,0x1200000,NULL)==NULL);
    assert(child->mm->pgdir[2]==boot_pgdir_va[2] && child->mm->pgdir[511]==boot_pgdir_va[511]);
}
static void allocation_failures(void) {
    size_t pages_before=nr_free_pages();int heap_before=heap_live;
    unsigned failures=0;
    for(int limit=0;limit<100;limit++) {
        budget=limit;allocations=0;int pid=do_fork(0,user_tf.gpr.sp,&user_tf);budget=-1;
        if(pid>0){reap_fixture_child(find_proc(pid));break;}
        assert(pid==-E_NO_MEM);failures++;
        assert(nr_process==1 && current->cptr==NULL && list_empty(&proc_list));
        assert(nr_free_pages()==pages_before && heap_live==heap_before);check_parent();
    }
    assert(failures>8 && failures<99);
    assert(nr_free_pages()==pages_before && heap_live==heap_before);check_parent();
    cprintf("PASS allocation failure budgets 0..%u: no published child, no page/heap leak, parent intact\n",failures-1);
}
static void direct_range_tests(void) {
    size_t before=nr_free_pages();
    struct mm_struct *to=mm_create();assert(to && setup_pgdir(to)==0);
    assert(mm_map(to,USERBASE,PTSIZE+PGSIZE,VM_READ|VM_WRITE,NULL)==0);
    size_t empty=nr_free_pages();budget=0;
    assert(copy_range(to->pgdir,current->mm->pgdir,USERBASE,USERBASE+PGSIZE,1)==-E_NO_MEM);
    budget=-1;assert(nr_free_pages()==empty && page_ref(parent_pages[0])==1);
    assert(get_page(to->pgdir,USERBASE,NULL)==NULL);
    int ret=copy_range(to->pgdir,current->mm->pgdir,USERBASE,USERBASE+PTSIZE+PGSIZE,1);
    assert(ret==0);
    assert(get_page(to->pgdir,USERBASE,NULL)==parent_pages[0] && page_ref(parent_pages[0])==2);
    assert(copy_range(to->pgdir,current->mm->pgdir,USERBASE,USERBASE+PGSIZE,0)==-E_INVAL);
    assert(get_page(to->pgdir,USERBASE,NULL)==parent_pages[0] && page_ref(parent_pages[0])==2);
    exit_mmap(to);put_pgdir(to);mm_destroy(to);
    assert(nr_free_pages()==before);check_parent();
    cprintf("PASS explicit shared frames, collision rejection, refs and table recovery\n");
}

int kern_init(void) {
    extern char edata[],end[];
    memset(edata,0,end-edata);clear_csr(sstatus,SSTATUS_SIE);write_csr(sie,0);
    write_csr(sscratch,0);write_csr(stvec,(uintptr_t)__alltraps);
    cons_init();dtb_init();test_pmm_init();
    void *warm=kmalloc(3000);assert(warm);kfree(warm); /* One retained SLOB arena page. */
    size_t warmed=nr_free_pages();
    proc_init();test_lab5_process_create();
    assert(nr_process==2 && initproc->pid==1 && initproc->mm==NULL);
    assert(initproc->pgdir==boot_pgdir_pa && initproc->tf->gpr.sp==(uintptr_t)initproc->tf);
    assert(initproc->tf->epc==(uintptr_t)kernel_thread_entry && initproc->tf->gpr.s0==(uintptr_t)init_main);
    assert((initproc->tf->status&(SSTATUS_SPP|SSTATUS_SPIE))==(SSTATUS_SPP|SSTATUS_SPIE));
    assert(!(initproc->tf->status&SSTATUS_SIE));
    reap_fixture_child(initproc);initproc=NULL;assert(nr_process==1);
    cprintf("PASS real proc_init/kernel_thread/do_fork and unchanged Process Create assertions\n");

    memset(&user_tf,0,sizeof(user_tf));user_tf.epc=UTEXT+0x104;
    user_tf.gpr.a0=SYS_fork;user_tf.gpr.sp=USTACKTOP-64;user_tf.gpr.s2=0x123456789abcdef0ULL;
    user_tf.status=SSTATUS_SPIE|SSTATUS_SUM;current->tf=&user_tf;
    make_parent_mm();
    size_t before=nr_free_pages();int heap_before=heap_live;
    struct proc_struct *one=fork_child(0);check_private(one);reap_fixture_child(one);
    assert(nr_free_pages()==before && heap_live==heap_before);check_parent();
    cprintf("PASS private copy: sparse cross-table/root VMAs, bytes, permissions, frame and isolation\n");
    one=fork_child(CLONE_VM);assert(one->mm==current->mm && mm_count(current->mm)==2);
    for(unsigned i=0;i<4;i++)assert(page_ref(parent_pages[i])==1);
    reap_fixture_child(one);assert(nr_free_pages()==before && heap_live==heap_before);check_parent();
    cprintf("PASS CLONE_VM mm refs differ from page mapping refs\n");

    struct proc_struct *a=fork_child(CLONE_VM),*b=fork_child(CLONE_VM),*c=fork_child(CLONE_VM);
    assert(a->pid!=b->pid && b->pid!=c->pid && a->pid!=c->pid);
    assert(current->cptr==c && c->optr==b && b->optr==a && a->yptr==b && b->yptr==c);
    reap_fixture_child(b);assert(c->optr==a && a->yptr==c);
    reap_fixture_child(c);reap_fixture_child(a);check_parent();
    assert(nr_process==1 && list_empty(&proc_list) && nr_free_pages()==before && heap_live==heap_before);
    cprintf("PASS PID/hash/global list/parent-sibling publication and middle-child removal\n");

    allocation_failures();direct_range_tests();
    nr_process=MAX_PROCESS;unsigned prior=allocations;
    assert(do_fork(0,user_tf.gpr.sp,&user_tf)==-E_NO_FREE_PROC && allocations==prior);nr_process=1;
    for(unsigned shared=0;shared<2;shared++) {
        late_limit=1;assert(do_fork(shared?CLONE_VM:0,user_tf.gpr.sp,&user_tf)==-E_NO_FREE_PROC);
        assert(nr_process==MAX_PROCESS);nr_process=1;
        assert(nr_free_pages()==before && heap_live==heap_before);check_parent();
    }
    for(unsigned enabled=0;enabled<2;enabled++) {
        if(enabled)intr_enable();else intr_disable();
        one=fork_child(CLONE_VM);assert(!!(read_csr(sstatus)&SSTATUS_SIE)==enabled);
        reap_fixture_child(one);assert(!!(read_csr(sstatus)&SSTATUS_SIE)==enabled);
        budget=0;assert(do_fork(0,user_tf.gpr.sp,&user_tf)==-E_NO_MEM);budget=-1;
        assert(!!(read_csr(sstatus)&SSTATUS_SIE)==enabled);intr_disable();
    }
    check_parent();assert(current->cptr==NULL && nr_process==1 && list_empty(&proc_list));
    cprintf("PASS process limits, late unpublished-mm rollback, SIE=0/1 restoration\n");
    struct proc_struct *parent=current;destroy_mm(parent->mm);parent->mm=NULL;current=NULL;idleproc=NULL;kfree(parent);
    assert(heap_live==0 && nr_free_pages()==warmed);
    cprintf("MODULE_THREE_PASS: actual production memory/process functions; metadata/KADDR tests, NOT user fork/exit\n");
    sbi_shutdown();while(1){}
}
