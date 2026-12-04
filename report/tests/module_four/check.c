/* Real lifecycle on real kernel stacks. The fixture replaces init's workload,
 * not exit/wait/fork/scheduling or the assembly context switch. */
#include <proc.c>
#include <console.h>
#include <dtb.h>
#include <sbi.h>
#ifndef PANIC_CASE
#define PANIC_CASE 0
#endif
extern void test_pmm_init(void), __alltraps(void);
extern void test_lab5_process_create(void), test_lab5_process_control(void);
extern void __real_schedule(void);
extern void *__real_kmalloc(size_t);
extern void __real_kfree(void *);
static int heap_live, exits_seen, waits_seen, stacks_reaped;
static struct proc_struct *dead[32];
static int ndead;
static struct mm_struct *watched_mm;
static struct Page *watched_root, *watched_data;
static unsigned root_frees, data_frees;
static int live_pid, zombie_pid, existing_pid, waiter_pid, grand_pid;

void __noreturn __panic(const char *file,int line,const char *fmt,...) {
    clear_csr(sstatus,SSTATUS_SIE);
    cprintf("%s %s:%d ",PANIC_CASE?"EXPECTED_GUARD_PANIC:":"MODULE_FOUR_FAIL:",file,line);
    va_list ap;va_start(ap,fmt);vcprintf(fmt,ap);va_end(ap);cprintf("\n");
    sbi_shutdown();while(1){}
}
void trap(struct trapframe *tf) {
    panic("Unexpected trap cause=%lu pc=%lx tval=%lx",tf->cause,tf->epc,tf->tval);
}
void __warn(const char *file,int line,const char *fmt,...) {
    panic("Unexpected warning %s:%d",file,line);
}
void kmonitor(struct trapframe *tf) { panic("Production init workload must not run in fixture"); }
void *__wrap_kmalloc(size_t n) {
    void *p=__real_kmalloc(n);if(p)heap_live++;return p;
}
void __wrap_kfree(void *p) {
    if(p) {
        for(int i=0;i<ndead;i++)if(p==dead[i]) {
            assert(current!=dead[i] && dead[i]->state==PROC_ZOMBIE);
            assert(find_proc(dead[i]->pid)==NULL);
            dead[i]=NULL;stacks_reaped++;
        }
        heap_live--;
    }
    __real_kfree(p);
}
void observe_free(struct Page *base,size_t n) {
    for(int i=0;i<ndead;i++)if(dead[i]) {
        struct Page *stack=kva2page((void *)dead[i]->kstack);
        if(base<=stack && stack<base+n) {
            assert(current!=dead[i] && dead[i]->state==PROC_ZOMBIE);
            assert(find_proc(dead[i]->pid)==NULL);
        }
    }
    if(watched_mm) {
        bool root=base<=watched_root && watched_root<base+n;
        bool data=base<=watched_data && watched_data<base+n;
        if(root||data) {
            assert(current->mm==NULL && current->pgdir==boot_pgdir_pa);
            assert((read_csr(satp)&SATP64_PPN)==(boot_pgdir_pa>>PGSHIFT));
            assert(mm_count(watched_mm)==0);
            root_frees+=root;data_frees+=data;
        }
    }
}
void __wrap_schedule(void) {
    if(current && current->state==PROC_ZOMBIE) {
        uintptr_t sp;asm volatile("mv %0, sp":"=r"(sp));
        assert(current->kstack<=sp && sp<current->kstack+KSTACKSIZE);
        assert(current->mm==NULL && current->pgdir==boot_pgdir_pa);
        assert((read_csr(satp)&SATP64_PPN)==(boot_pgdir_pa>>PGSHIFT));
        assert(current->cptr==NULL && current->wait_state==0);
        assert(current->flags&PF_EXITING);
        assert(find_proc(current->pid)==current);
        assert(ndead<32);dead[ndead++]=current;exits_seen++;
    }
    if(current && current->state==PROC_SLEEPING && current->wait_state==WT_CHILD)waits_seen++;
    __real_schedule();
}
static void family_links(void) {
    int seen=0;
    list_entry_t *le=&proc_list;
    while((le=list_next(le))!=&proc_list) {
        struct proc_struct *p=le2proc(le,list_link),*younger=NULL;
        int children=0;
        for(struct proc_struct *c=p->cptr;c;c=c->optr) {
            assert(c->parent==p && c->yptr==younger);
            assert(c!=p && ++children<MAX_PROCESS);younger=c;
        }
        assert(find_proc(p->pid)==p);seen++;
    }
    assert(seen==nr_process-1);
}
static void resources(size_t pages,int objects) {
    family_links();assert(nr_process==2 && initproc->cptr==NULL);
    assert(nr_free_pages()==pages && heap_live==objects);
}
static int return_code(void *arg) { return (int)(uintptr_t)arg; }
static int sleeper(void *arg) {
    current->state=PROC_SLEEPING;current->wait_state=2; /* Not interruptible. */
    schedule();
    return current->flags&PF_EXITING ? -E_KILLED : (int)(uintptr_t)arg;
}
static int orphan_family(void *arg) {
    live_pid=kernel_thread(sleeper,(void *)44,0);assert(live_pid>0);
    zombie_pid=kernel_thread(return_code,(void *)33,0);assert(zombie_pid>0);
    schedule();
    assert(find_proc(zombie_pid)->state==PROC_ZOMBIE);
    assert(find_proc(live_pid)->state==PROC_SLEEPING);
    assert(initproc->state==PROC_SLEEPING && initproc->wait_state==WT_CHILD);
    return 55;
}
static int waiting_parent(void *arg) {
    grand_pid=kernel_thread(sleeper,(void *)17,0);assert(grand_pid>0);
    do_wait(grand_pid,NULL);
    panic("Killed waiting parent returned to its workload");
}
static struct mm_struct *make_mm(void) {
    struct mm_struct *mm=mm_create();assert(mm && setup_pgdir(mm)==0);
    assert(mm_map(mm,UTEXT,PGSIZE,VM_READ|VM_WRITE,NULL)==0);
    struct Page *p=alloc_page();assert(p);
    assert(page_insert(mm->pgdir,p,UTEXT,PTE_U|PTE_R|PTE_W)==0);
    memset(page2kva(p),0x5a,PGSIZE);mm_count_inc(mm);
    watched_mm=mm;watched_root=kva2page(mm->pgdir);watched_data=p;
    root_frees=data_frees=0;
    return mm;
}
static int mm_worker(void *arg) {
    assert(current->mm==watched_mm);
    assert((read_csr(satp)&SATP64_PPN)==(current->pgdir>>PGSHIFT));
    assert(mm_count(current->mm)==(int)(uintptr_t)arg);
    assert(root_frees==0 && data_frees==0);
    assert(page_ref(watched_data)==1 && *(unsigned char *)page2kva(watched_data)==0x5a);
    return 61;
}
static void mm_case(bool shared) {
    size_t before=nr_free_pages();int objects=heap_live;
    struct mm_struct *mm=make_mm();
    current->mm=mm;current->pgdir=PADDR(mm->pgdir);
    int first=kernel_thread(mm_worker,(void *)1,0);assert(first>0);
    int second=shared?kernel_thread(mm_worker,(void *)2,0):-1;
    if(shared)assert(second>0);
    /* Test-driver detaches init's reference. Both children inherited the real
     * CLONE_VM path; neither may free pages while the other still owns mm. */
    current->mm=NULL;current->pgdir=boot_pgdir_pa;
    assert(mm_count_dec(mm)==(shared?2:1));
    int code;
    if(shared)assert(do_wait(second,&code)==0 && code==61);
    assert(do_wait(first,&code)==0 && code==61);
    assert(root_frees==1 && data_frees==1);watched_mm=NULL;
    resources(before,objects);
    cprintf("PASS %s mm exit: safe SATP before free; final root/data reclaimed once\n",shared?"shared":"last-reference");
}
static int self_kill(void *arg) {
    intr_disable();
    assert(do_kill(current->pid)==0 && (current->flags&PF_EXITING));
    assert(!(read_csr(sstatus)&SSTATUS_SIE));
    intr_enable();
    assert(do_kill(current->pid)==-E_KILLED);
    assert(read_csr(sstatus)&SSTATUS_SIE);
    assert(current->state==PROC_RUNNABLE && current->kstack!=0);
    return -E_KILLED; /* Controlled kernel-thread safe point. */
}
static int test_init(void *arg) {
    assert(current==initproc);
    size_t baseline=nr_free_pages();int objects=heap_live;
    test_lab5_process_control();
    int ids[3],code;
    for(int i=0;i<3;i++){ids[i]=kernel_thread(return_code,(void *)(uintptr_t)(20+i),0);assert(ids[i]>0);}
    assert(do_wait(ids[0],&code)==0 && code==20);
    assert(find_proc(ids[2])->state==PROC_ZOMBIE);
    assert(do_kill(ids[2])==-E_KILLED);
    assert(do_wait(ids[2],&code)==0 && code==22);
    assert(do_wait(ids[1],&code)==0 && code==21);
    assert(do_wait(0,NULL)==-E_BAD_PROC);resources(baseline,objects);
    cprintf("PASS real wait/schedule/exit: out-of-order zombies, exit codes, delayed stack/PCB reap\n");

    mm_case(0);mm_case(1);

    existing_pid=kernel_thread(sleeper,(void *)77,0);assert(existing_pid>0);
    int family=kernel_thread(orphan_family,NULL,0);assert(family>0);
    assert(do_wait(family,&code)==0 && code==55);
    assert(find_proc(live_pid)->parent==initproc && find_proc(zombie_pid)->parent==initproc);
    assert(find_proc(existing_pid)->parent==initproc);family_links();
    assert(do_wait(zombie_pid,&code)==0 && code==33);
    wakeup_proc(find_proc(live_pid));wakeup_proc(find_proc(existing_pid));
    assert(do_wait(live_pid,&code)==0 && code==44);
    assert(do_wait(existing_pid,&code)==0 && code==77);resources(baseline,objects);
    cprintf("PASS live/zombie orphan adoption into nonempty init family; sibling links and reaping\n");

    waiter_pid=kernel_thread(waiting_parent,NULL,0);assert(waiter_pid>0);schedule();
    struct proc_struct *waiter=find_proc(waiter_pid);
    assert(waiter->state==PROC_SLEEPING && waiter->wait_state==WT_CHILD);
    for(int irq=0;irq<=1;irq++) {
        if(irq)intr_enable();else intr_disable();
        assert(do_kill(-1)==-E_INVAL && do_kill(MAX_PID)==-E_INVAL);
        assert(do_kill(0)==-E_INVAL && do_kill(initproc->pid)==-E_INVAL);
        assert(!!(read_csr(sstatus)&SSTATUS_SIE)==irq);
        current->need_resched=0;assert(do_yield()==0 && current->need_resched);
        assert(!!(read_csr(sstatus)&SSTATUS_SIE)==irq);
    }
    assert(do_kill(waiter_pid)==0);
    assert(read_csr(sstatus)&SSTATUS_SIE);
    assert(waiter->state==PROC_RUNNABLE && waiter->wait_state==0 && waiter->mm==NULL);
    assert(do_kill(waiter_pid)==-E_KILLED);
    assert(do_wait(waiter_pid,&code)==0 && code==-E_KILLED);
    struct proc_struct *grand=find_proc(grand_pid);
    assert(grand && grand->parent==initproc && grand->state==PROC_SLEEPING);
    assert(do_kill(grand_pid)==0 && grand->state==PROC_SLEEPING && grand->wait_state==2);
    assert(do_kill(grand_pid)==-E_KILLED);
    wakeup_proc(grand);
    assert(do_wait(grand_pid,&code)==0 && code==-E_KILLED);
    int self=kernel_thread(self_kill,NULL,0);assert(self>0);
    assert(do_wait(self,&code)==0 && code==-E_KILLED);
    resources(baseline,objects);
    assert(exits_seen==stacks_reaped && waits_seen>0);
    cprintf("PASS kill: invalid/protected/zombie/repeated/self, interruptible wake, deferred uninterruptible wait\n");
    cprintf("MODULE_FOUR_PASS: actual switches and stacks, %d exits/reaps, %d blocking waits; page/heap/count restored\n",exits_seen,waits_seen);
    sbi_shutdown();while(1){}
}
int kern_init(void) {
    extern char edata[],end[];
    memset(edata,0,end-edata);clear_csr(sstatus,SSTATUS_SIE);write_csr(sie,0);
    write_csr(sscratch,0);write_csr(stvec,(uintptr_t)__alltraps);
    cons_init();dtb_init();test_pmm_init();
    void *warm=kmalloc(3000);assert(warm);kfree(warm);
    proc_init();test_lab5_process_create();
    if(PANIC_CASE) {
        current=PANIC_CASE==1?idleproc:initproc;
        do_exit(0);panic("Protected process returned");
    }
    initproc->tf->gpr.s0=(uintptr_t)test_init;
    schedule();panic("Test init unexpectedly returned to idle");
}
