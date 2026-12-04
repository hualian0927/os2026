# 操作系统实验报告

## 实验基本信息

| 项目 | 内容 |
|---|---|
| **实验名称** | Lab5：用户程序 |
| **小组成员** | 李华濂（2412351）、肖子昂（2412181）、杨昊冉（2312115） |
| **完成日期** | 2026-12-04 |
| **最终提交范围** | 前序迁移与双向 Trap、模块一至四、编译/页表打印收尾、必做集成与 130/130 回归、COW/Dirty COW 挑战、双重 GDB 与预加载思考题 |

**最终状态说明：** 必做全部实现完成，原评分判据在默认 QEMU 8.2.2 下达到 130/130；COW 挑战实现并通过独立与真实用户测试；双重 GDB 分支任务完成并有 12 张实时截图。页表非叶项已按 Sv39 规范修复（非叶 U=0 及对应自检），默认 QEMU 8.2.2 可正式启动并通过评分。最终提交尚未执行（所有改动暂存工作区，待明确授权后 commit/push）。

### 小组分工

**练习与模块分工（最终）：**

| 成员 | 负责的练习/模块 |
|---|---|
| 李华濂（2412351） | 必要前序迁移、启动适配、双向 Trap、完整模块一、编译/页表打印收尾；**接续完成模块三、模块四**；必做集成与 130/130 回归；COW/Dirty COW 挑战、双重 GDB、预加载思考题及最终报告 |
| 肖子昂（2412181） | 完整模块二：进程结构初始化、内核线程更新、首个用户程序装载、exec 及 wait |
| 杨昊冉（2312115） | 前期分工文档与历史迁移来源；模块三、四最终由李华濂接续实现 |

**实验报告分工：** 李华濂写迁移/Trap/模块一/模块三四/收尾/集成/挑战/双重 GDB/预加载；肖子昂写模块二正文；报告整合由李华濂完成。杨昊冉的模块三、四在最新安排下已改由李华濂接续实现，不把他的新实现标记为杨昊冉的学号。

---

## 一、实验目的

1. 理解用户程序通过 ecall 进入内核、通过 sret 返回的完整过程，区分用户栈、内核栈与 Trap 现场。
2. 掌握系统调用编号、寄存器参数、返回值、用户范围检查与进程后端之间的接口关系。
3. 掌握第一个用户进程的创建与装载、用户进程的 fork 复制、以及 exit/wait/yield/kill 构成的完整生命周期。
4. 实现 Copy on Write 机制，理解共享只读页、写故障复制、页引用与 TLB 一致性的状态转换。
5. 使用双重 GDB 观察 QEMU 对 ecall/sret 的翻译与执行，理解 TCG 翻译与执行阶段的区别，以及用户二进制嵌入内核镜像与按需装载的差异。

---

## 二、实验环境

### 2.1 开发和运行环境

| 项目 | 实际环境 |
|---|---|
| 虚拟环境 | Conda 环境 os2026，未重新安装 |
| 交叉编译器 | riscv64-unknown-elf-gcc 13.2.0（`-march=rv64gc -mabi=lp64d`） |
| 模拟器 | QEMU 8.2.2（默认，必做通过与正式评分所用）；QEMU 4.1.1 调试构建（双重 GDB 与 QEMU 源码级调试所用） |
| 调试器 | gdb-multiarch 15.1（客户机，riscv:rv64）；/usr/bin/gdb（宿主，调试 QEMU） |
| 固件 | QEMU 默认 OpenSBI |
| 检查优化级别 | 独立检查普遍使用 -O0/-O2；真实用户与评分使用默认优化级别 |

QEMU 4.1.1 调试构建路径为 `/home/lhl/anaconda3/envs/os2026/opt/qemu-debug-build/qemu-4.1.1/build/riscv64-softmmu/qemu-system-riscv64`，源码同源匹配，二进制 build ID 与源码行信息核对一致。

### 2.2 AI 工具与模型

| 成员 | AI 编程工具 | 底层模型 | 备注 |
|---|---|---|---|
| 李华濂（2412351） | Codex | 具体模型版本待本人确认 | 用于源码核对、受限实现、独立检查、结果审查与双重 GDB 脚本 |
| 肖子昂（2412181） | Codex | GPT-6 | 2026-11-30 模块二实现、审查及独立测试 |
| 杨昊冉（2312115） | 待本人填写 | 待本人填写 | 历史迁移来源保留，模块三四由李华濂接续 |

实际提示词材料按 2026-12-04 要求重新归档至 `report/prompt.md`（前 6 轮已记录，Dirty COW 与报告轮次待后续补充），此前暂停期间的对话不补录，不编造模型版本或交互内容。

---

## 三、实验整体逻辑分析

### 3.1 本章节的逻辑主线

Lab4 已经建立内核线程，本实验继续解决「用户程序怎样运行并获得内核服务」。系统先保留物理页、页表和线程切换基础，再用双向 Trap 连接用户态和内核态；模块一接收和分发系统调用，模块二准备第一个用户进程和程序映像，模块三复制进程，模块四处理退出、让出和终止，最终形成用户进程的完整生命周期。在此之上，COW 挑战把普通 fork 的「整页复制」优化为「只读共享 + 写时复制」，双重 GDB 分支任务则从模拟器层面观测 ecall/sret 的翻译与执行。

```text
前序内存/页表/线程基础
  → 用户与内核双向 Trap
  → 模块一：ecall、分发、sys_* 适配
  → 模块二：首个用户进程、ELF、exec、wait
  → 模块三：fork 和地址空间复制
  → 模块四：exit、yield、kill（生命周期闭环）
  → 必做集成与原 grade 回归（130/130，默认 QEMU 8.2.2）
  → COW / Dirty COW 挑战、双重 GDB、预加载思考题
```

### 3.2 功能的逐步实现

先迁移目标框架需要的内存、页映射和基础线程接口，保留其已有中断保护及数据结构；随后使 Trap 能够在用户栈和可信内核栈之间往返，最后接通系统调用分发与用户库。这样后续同学可以按固定接口完成进程业务，不必各自再写一套入口。

模块二负责从内核线程过渡到第一个用户程序：`proc_init → init_main → user_main → kernel_execve → do_execve → load_icode`，最终经 `forkrets/__trapret/sret` 首次进入 U 态。模块三在模块二基础上补齐 `do_fork/copy_mm/dup_mmap/copy_range`，实现进程复制。模块四补齐 `do_exit/do_yield/do_kill`，与模块二的 `do_wait` 形成回收闭环。

必做集成阶段发现并解决了五个实际问题：评分 GDB 连接设置、SLOB 整页空闲块回收、`divzero.c` 的 RV64 除法适配、评分加载方式/`idt_init` 顺序适配，以及页表非叶项 Sv39 编码修复。修复后默认 QEMU 8.2.2 正式启动与原评分 130/130 均通过。

---

## 四、实验内容与实现

### 前序依赖迁移与双向 Trap

**负责人：** 李华濂（2412351）。

迁移的主要接口包括 `page_init`、完整 Best-Fit、`page_insert/page_remove`、必要的基础创建/切换/调度，以及 `RESTORE_ALL` 和 `__alltraps`。迁移来源保留在代码注释中，没有覆盖 Lab5 新增的 `alloc_proc`、`kernel_thread`、`copy_mm` 等占位。既有调度和 switch 实现保留 2312115 的来源。

目标 Trap frame 共 288 字节，由 32 个通用寄存器槽和 status/epc/tval/cause 组成。U 态进入时交换 sp 与 sscratch，切到可信内核栈并保存用户 sp；S 态进入时继续使用原内核栈。`__alltraps` 将保存后的帧 sp 放入 a0，调用 `trap(tf)`。恢复时先采用 C 处理后的 status/epc，再恢复通用寄存器，最后恢复 sp。返回 U 态时 sscratch 指向可信内核栈顶，返回 S 态时为 0；sret 按 SPP 决定返回级别，以 SPIE 恢复 SIE。

本轮审查还发现时钟迁移遗漏：原处理只重装定时器和计数，没有设置 `need_resched`，导致 spin 用户程序的子进程一直自旋、父进程无法重新获得 CPU 去 kill。先保留失败证据（100 ticks 后仍超时），再只在 current 非空时设置 `need_resched`，仍由既有 Trap 出口在 U 态返回时调度。

### 功能模块一：用户态系统调用

**负责人：** 李华濂（2412351）。

**需要实现/修改的函数：**

```c
void exception_handler(struct trapframe *tf);
void syscall(void);
static int sys_exit(uint64_t arg[]);
static int sys_fork(uint64_t arg[]);
static int sys_wait(uint64_t arg[]);
static int sys_exec(uint64_t arg[]);
static int sys_yield(uint64_t arg[]);
static int sys_kill(uint64_t arg[]);
static int sys_getpid(uint64_t arg[]);
static int sys_putc(uint64_t arg[]);
static int sys_pgdir(uint64_t arg[]);
```

**功能说明：** 本模块负责用户请求进入、参数适配与结果返回，调用后续 `do_*` 接口，不负责复制进程、装载 ELF 或回收退出资源。链路为：

```text
用户封装：a0=编号，a1～a5=参数
 → ecall → __alltraps → trap(tf)
 → exception_handler：识别 CAUSE_USER_ECALL，EPC 先加 4
 → syscall：检查编号和空项，提取 5 个参数
 → sys_* → 对应 do_* 或控制台接口
 → 有符号结果写回帧内 a0 → 恢复处理后的帧 → sret
```

本实验使用 a0 而非 a7 存放调用号。分发表长度 32，实际支持 1/2/3/4/10/12/18/30/31；编号在范围内但表项为空也必须拒绝。先检查完整 64 位编号，再索引，避免截断后的大编号误命中。非法编号和入口参数错误返回 `-E_INVAL`，后端错误原样传回。

| 适配函数 | 实际转发与关键约定 |
|---|---|
| sys_exit | do_exit(int code)，检查整数范围；成功不返回由后端保证 |
| sys_fork | do_fork(0, tf->gpr.sp, tf)，普通复制；父 PID、子帧 a0=0 由后端区分 |
| sys_wait | do_wait(pid, store)，允许 NULL，非 NULL 检查 4 字节可写范围 |
| sys_exec | do_execve(name, len, binary, size)，依次取 a1～a4；检查输入可读范围，不解析 ELF |
| sys_yield | do_yield()，后端负责设置重新调度状态 |
| sys_kill | do_kill(pid)，后端负责目标状态、唤醒和退出意图 |
| sys_getpid | 返回实际 current->pid |
| sys_putc | 调用实际 cputchar 后返回 0 |
| sys_pgdir | 调用 print_pgdir 后返回 0 |

**实现迭代过程：** 第一阶段补齐静态声明和全部分发函数，解决分发表引用未声明 sys_* 的编译问题。第二阶段修复用户封装 ABI：原 `ret` 是 4 字节 int 但汇编用 `sd` 写 8 字节，且无条件读取 5 个可变参数、只声明 memory 约束；修复后保留公开用户函数签名，内部改为固定 5 参数、显式补零及 a0～a5 寄存器读写约束。第三阶段用软件接口镜像和真实 U 态镜像分别验证编号/参数/错误码/current->tf 及 8 种公开封装的 16 轮往返，后端缺失时仅在独立镜像使用明确标注的调用探针，正式源码没有空 do_* 或假返回。

### 功能模块二：创建加载第一个用户进程

**负责人：** 肖子昂（2412181）。实现日期：2026-11-30。

已完成 `alloc_proc/kernel_thread/init_main/user_main/kernel_execve/do_execve/load_icode/do_wait`，生产改动集中于 proc.c，对应 lab5 function2 注释均填入 2412181。完整 Spec、函数说明、真实问题、接口约定、测试边界及原理分析见[模块二实现与验证说明](模块二实现与验证说明.md)。

**功能与核心逻辑：** `alloc_proc` 初始化 PCB 及 Lab5 新字段；`kernel_thread` 构造 S 态帧并调用模块三 `do_fork`。`init_main` 创建 `user_main` 并等待回收全部后代；`user_main` 从内核链接的 ELF 符号选择默认 hello 或 TEST 程序。`kernel_execve` 成功后通过可信内核栈顶的帧进入 `forkrets`/异常返回路径，不能仅调用 `do_execve` 后返回 C 调用者。

**装载 Spec：** 校验 ELF64 小端 RV64 静态可执行格式、程序头与文件范围、`filesz≤memsz`、无溢出的用户区间、栈冲突、段权限和可执行入口；当前拒绝页范围重叠的 LOAD 段。先创建 mm/根表/VMA，逐页清零并复制段文件字节，完整清零 BSS。用户栈最低页保留保护，其余 255 页提前映射，因为当前没有按需缺页恢复。全部成功后设置引用、页表、用户入口/sp，并设置 SPIE/SUM、保留 RV64 UXL、清除 SPP/SIE。

**exec/wait Spec：** exec 先检查名称与二进制并保存 ELF 快照，防止旧 mm 回收后输入失效；格式或快照分配失败保留旧 mm。提交后切内核根表、递减旧 mm 引用并按零引用回收，再装载新映像；此后失败进入 `do_exit`。wait 只接受本进程子进程，pid=0 任意、NULL 输出合法；扫描与睡眠状态设置在短关中断段完成，唤醒后重新检查；先写 4 字节退出码，再摘链释放内核栈与 PCB，错误不能消耗僵尸。

**实际问题与修正：** 审查发现初版 status 丢弃 UXL，以及 init_main 返回会触发禁止 initproc 退出的路径，分别改为保留 UXL 和进入监视器。主机测试用 AddressSanitizer/UndefinedBehaviorSanitizer，覆盖 ELF 字节/BSS/权限/栈/帧、非法头与边界、逐个分配失败回滚、exec 旧映像和共享引用、wait 链表/阻塞/重验/kill，以及 kernel_execve 的返回入口交接，最终 9 项检查通过（run-pu0e5x3t）。CSR、页映射、模块三四及调度/返回在主机支架中有替身，故不代表真实用户运行或完整 grade 通过。

### 功能模块三：复制用户进程

**负责人：** 李华濂（2412351），按最新安排接续此前空缺。

**需要实现/修改的函数：**

```c
int do_fork(uint32_t clone_flags, uintptr_t stack, struct trapframe *tf);   // kern/process/proc.c
static int copy_mm(uint32_t clone_flags, struct proc_struct *proc);          // kern/process/proc.c
int dup_mmap(struct mm_struct *to, struct mm_struct *from);                  // kern/mm/vmm.c
int copy_range(pde_t *to, pde_t *from, uintptr_t start, uintptr_t end, bool share); // kern/mm/pmm.c
```

**功能说明与行为规格：** 复制父进程执行环境，使子进程拥有自己的 PCB、内核栈、trapframe 和用户地址空间映像。三种 mm 路径严格区分：

| 场景 | 规格 |
|---|---|
| 当前 mm 为空（内核线程） | copy_mm 不创建/引用用户 mm，子进程沿用 alloc_proc 初始化的 boot_pgdir_pa |
| CLONE_VM | 锁定原 mm，增加 mm_count，子进程引用同一 mm 和根表；不重复增加 Page.ref |
| 普通 fork | 创建新 mm 和根表，按 VMA 复制数据页；内容与 R/W/X/U 保持，成功后 mm_count=1 |
| copy_range share=1 | 显式物理页共享原语，独立页表增加映射引用；不等于共享同一 mm，也不具有 COW 写隔离 |

`dup_mmap` 保持 VMA 范围、顺序和权限，先登记目标 VMA 再复制数据，使部分失败也有完整清理范围。`copy_range` 遍历源页表，跳过空洞（缺整个末级表按 2MiB 边界跳过），拒绝目标已有有效映射（返回 `-E_INVAL`），复制整页或显式共享，再通过实际 `page_insert` 维护引用。

**失败资源所有权：** `do_fork` 完整建立父子兄弟链、哈希、全局进程链、PID 和计数后，在必要中断保护下发布可运行状态。任一阶段失败（alloc_proc、内核栈、新 mm/根表、VMA/数据页/中间表、发布前进程上限）都有明确清理，保持父进程有效、未发布子进程不可被调度、既有页表与共享 mm 不得误释放。`mm_count` 与 `Page.ref` 分别统计共享 mm 的进程引用和物理页映射引用，二者不混淆。

**实现中发现并修复的必要依赖：** 既有 `exit_range` 用局部遍历的 `free_pd0` 判断整个中间表是否为空，存在两个相反的问题——跨空洞时把不存在的项当作不能释放的理由而遗留中间表；只遍历一个范围时又可能在表外仍有有效映射时提前释放整个中间表。修改前真实 QEMU 日志分别显示空洞清理后少归还一页、范围外映射变为 NULL。本轮在局部末级表清理后增加整个中间表的有效项扫描，确认全部为空才释放，两个原失败检查修复后均通过。

**验证：** 独立镜像在 -O0/-O2 下链接真实生产 proc/pmm/vmm 和分配器，覆盖原 Process Create 断言、普通复制、CLONE_VM 引用区别、显式 share 分支、PID/哈希/全局链/父子兄弟登记、预算 0～17 共 18 个分配失败点、初始及发布前进程上限回滚、SIE 恢复。详见[模块三实现与验证说明](模块三实现与验证说明.md)。

### 功能模块四：其余系统调用

**负责人：** 李华濂（2412351），按最新安排接续此前空缺。

**需要实现/修改的函数：**

```c
int do_exit(int error_code);   // kern/process/proc.c
int do_yield(void);            // kern/process/proc.c
int do_kill(int pid);          // kern/process/proc.c
```

**接口与返回约定：**

| 接口 | 正常结果 | 拒绝或边界 | 资源与执行状态 |
|---|---|---|---|
| do_exit(error_code) | 成功不返回 | idle/init 触发 panic；有效 current/parent/init 和可用内核栈是前提 | 先回收不再共享的用户空间，变僵尸，通知父进程并托管子进程，最后调度 |
| do_yield() | 返回 0 | 沿用有效 current 的内核调用前提 | 仅置 need_resched=1，不直接销毁或切换进程 |
| do_kill(pid) | 第一次有效请求返回 0 | 无目标、idle/init 返回 -E_INVAL；已标记退出或已为僵尸返回 -E_KILLED | 置 PF_EXITING；可中断睡眠才唤醒，不直接回收目标 |

原题检查明确要求 `do_kill(-1) == -E_INVAL`、yield 返回 0 并设置标志。

**退出与回收顺序：** `do_exit` 先拒绝 idle/init，校验框架必需的进程关系；短暂关中断后令 `current->mm=NULL`、`current->pgdir=boot_pgdir_pa`，把真实 SATP 切到 boot 根表并刷新 TLB。随后对旧 mm 加锁减共享计数，仅在计数降为 0 时调用 `exit_mmap → put_pgdir → mm_destroy`。再短暂关中断保存退出码、设置 `PF_EXITING/PROC_ZOMBIE`、唤醒等待的父进程、把子进程托管给 init，最后调用调度器。当前内核栈、PCB、PID 哈希和全局进程链在退出时保留，由父进程 `do_wait` 复制退出码后摘链并释放，因为提前释放会破坏仍在执行的栈。

**kill/yield 衔接：** `do_kill` 的 PID 查找、PF_EXITING 设置和睡眠唤醒在一个短临界区内完成；`WT_CHILD` 包含 `WT_INTERRUPTED`，因此等待孩子的目标可被 kill 唤醒，`do_wait` 恢复后在安全位置调用 `do_exit(-E_KILLED)`。`do_yield` 设置标志并返回 0，用户 Trap 返回检查随后调用 `schedule()`。

**验证：** 独立镜像在 -O0/-O2 下完成 13 次真实退出/回收和 9 次阻塞等待，覆盖退出顺序、栈与 PCB 生命周期、最后 mm 引用、CLONE_VM 共享、孤儿托管、kill 与等待、SIE 恢复与 yield、idle/init 退出保护；模块三回归同步通过。详见[模块四实现与验证说明](模块四实现与验证说明.md)。

### 必做集成与阻塞解决

**负责人：** 李华濂（2412351）。

集成阶段把模块一至四连成完整内核，运行正式 `make`、`make qemu` 和原 `make grade`。在保留原评分注入器、断言、分值和输出判据的前提下，实际解决并修复了五个问题：

| 实际问题 | 处理 | 性质 |
|---|---|---|
| QEMU 4.1.1 下评分 GDB 报 `Truncated register 37 in remote 'g' packet` | 在评分生成的 GDB 命令中增加 `file bin/kernel` 和 RV64 架构设置 | 调试连接适配，没有改评分断言 |
| forktest 打印通过但 init 最终空闲页少 2 页 | GDB 确认进程数已回 2、SLOB 有整页空闲块；在 `kfree` 后回收完全空闲的后备页，保留不足一页的两端 | 必做资源回收修复，没有改最终页数断言 |
| divzero 输出 0，原评分要求 -1 | 原 C 表达式除零属未定义行为，实际反汇编无除法；改为真实 RV64 `divw` | 用户测试的 RV64 适配，原预期文本和分值保留 |
| 原 grade 用 `-device loader` 无法向 OpenSBI 提供下一阶段入口；`idt_init` 晚于触发访存异常的 PMM 自检 | `grade.sh` 改为 `-kernel` 启动；`init.c` 把 `idt_init()` 移到 `pmm_init()` 之前 | 启动适配，判据和注入位置不变 |
| 正式 `get_pte` 用 `pte_create(ppn, PTE_U | PTE_V)` 生成两个 U=1 的非叶项，原 `check_pgdir` 又断言 `boot_pgdir_va[0] & PTE_U`，均违反 Sv39「非叶项 U/A/D/R/W/X 清零」；默认 QEMU 8.2.2 正确拒绝该非叶项 | `get_pte` 两处非叶构造改为 `pte_create(ppn, PTE_V)`（U=0）；`check_pgdir` 非叶断言改为「V 有效且 R/W/X/U/A/D 为 0」 | 修复 Sv39 非叶项合法编码，叶权限检查、评分判据、分值与输出预期不变 |

评分实际经历 116/130、123/130，最后达到 **130/130**，并在默认 QEMU 8.2.2 下复现通过。各问题分别定位、保留失败日志后最小修复，没有整文件覆盖或抹除他人贡献。

**页表非叶项 Sv39 修复：** 旧 QEMU 4.1.1 对非叶项按 R/W/X 判断继续遍历、未拒绝 U 位，所以此前可运行；默认 QEMU 8.2.2 按规范拒绝 U=1 非叶项。修复不是放宽断言、也不是按测试阶段临时切换权限，而是把非叶构造与自检都改为符合 Sv39 的合法编码，叶权限检查与评分判据保持不变。修复后默认 QEMU 8.2.2 正式 `make qemu` 启动通过，原 `make grade` 达到 130/130。详见[必做集成检查与阻塞说明](必做集成检查与阻塞说明.md)。

### Challenge：COW 与 Dirty COW 及状态转换

**负责人：** 李华濂（2412351）。

在普通 fork 与生命周期通过后，以冻结基线上加入 COW。最小改动集中在 `kern/mm/mmu.h`（`PTE_COW=0x100` 软件保留位）、`kern/mm/vmm.h/.c`（COW 事务与写缓冲区准备）、`kern/process/proc.c`（`copy_mm/do_fork` 接入事务、`do_wait` 写回前解除 COW）、`kern/trap/trap.c`（仅接收已验证的用户 store/AMO 页故障）、`user/cowtest.c`（真实用户测试）。原 `dup_mmap`/`copy_range` 普通复制实现保留供必做对照，默认 fork 走新的 `dup_mmap_cow`。

**状态、引用与 TLB：** `mm_count` 表示共享同一地址空间的进程数，`Page.ref` 表示某物理数据页被映射引用的数量。核心状态转换：

| 场景 | 父/当前 PTE | 子/另一 PTE | 页引用与结果 |
|---|---|---|---|
| 原可写私有页 | W=1，COW=0 | 尚无 | 引用 1 |
| 普通 fork 成功 | W=0，COW=1 | 同一 PPN，W=0，COW=1 | 引用 2；父旧可写 TLB 失效 |
| 原本真正只读页 fork | W=0，COW=0 | 同一 PPN，W=0，COW=0 | 引用增加，写入不能升级权限 |
| 多引用 COW 页合法写入 | 写入者换新 PPN，W=1，COW=0 | 其他 PTE 不变 | 新页引用 1，旧页引用减 1 |
| 只剩一个引用的 COW 页写入 | 同一 PPN，W=1，COW=0 | 无其他引用 | 不分配、不复制，引用仍为 1 |
| COW 复制分配失败 | 原 PPN、权限、内容不变 | 其他映射不变 | 返回 -E_NO_MEM，不释放旧共享页 |
| 删除/退出 | 清除本地址空间 PTE | 其他映射保留 | 引用减 1，最后一个引用才释放 |

fork 准备阶段持有父 mm 锁，所有可能失败的分配完成前父 PTE 保持原状；子 PCB/栈/帧/上下文准备好后，`do_fork` 在发布临界区重新检查进程上限，通过后调用不分配内存的 `cow_fork_commit` 降权父页并刷新 TLB，再完成登记与发布。写故障由 `exception_handler` 只把来自 U 态的 `CAUSE_STORE_PAGE_FAULT` 交给 COW 处理，`cow_resolve_write` 要求地址位于允许写的 VMA、通过栈保护、已有有效 4KiB 用户叶项且 W=0、COW=1，成功后不推进 epc 让 sret 重试原指令。内核写用户缓冲区（`copy_to_user`/`do_wait` 写回退出码）先经 `user_write_begin` 逐页解除 COW，避免 S 态写绕过 COW。

**Dirty COW 受控模拟：** 题目所指 Dirty COW 漏洞依赖 Linux 对只读映射的 mmap/madvise 竞争，本教学内核不具备相同的宿主内核机制，因此没有声称复现 Linux CVE，而是在独立镜像中构造「确定性 COW 陈旧物理页 pin」反例：一个不安全的内核拷贝例程在解除 COW 之前缓存了旧物理页，随后该映射被替换，写旧页会污染另一个进程的数据；对照的正确路径走生产 `copy_to_user`，先解除 COW 再写，peer 数据保持不变。详细状态转换、失败回滚、验证边界和未覆盖项见[COW挑战实现与验证说明](COW挑战实现与验证说明.md)。

### 思考题：用户程序预加载时机及与常见 OS 的区别

**负责人：** 李华濂（2412351）。

1. **构建用户 ELF：** Makefile 用 `tools/user.ld` 把用户代码静态链接，起始 0x800020，入口 `_start`，生成 `obj/__user_hello.out` 等完整 ELF。
2. **把 ELF 文件作为数据嵌入内核：** 内核链接命令使用 `--format=binary $(USER_BINS) --format=default`，内核因此含完整用户 ELF 字节，链接器产生 `_binary_obj___user_hello_out_start/_size`，`KERNEL_EXECVE` 宏引用它们。此时用户 ELF 字节已随镜像存在于 RAM，**但还不是该进程的用户虚拟地址映射**。
3. **运行时创建用户地址空间：** `user_main → kernel_execve → do_execve → load_icode`，创建 mm 和根页表，对每个 PT_LOAD 建立 VMA、分配物理页、建立用户 PTE、复制文件字节并清零 BSS；用户栈 VMA 在 USTACKTOP 以下预分配，最低页作 guard。
4. **发布并首次进入 U 态：** 设置 mm 引用、satp 与 TLB 刷新、fence.i，将 tf.sp=USTACKTOP、tf.epc=ELF 入口、SPP=0，经 `forkrets/__trapret/sret` 首次进入 U 态。

常见操作系统从文件系统按需装载时，先建立文件映射与 VMA，等缺页时再从文件或页缓存取入页面；本 Lab5 从嵌入内核的 ELF 内存缓冲立即分配并复制用户页和栈，不实现文件系统按需装载或用户缺页置换。GDB 的 `file`/`add-symbol-file` 只加载调试符号，不替内核创建用户页表。

### 分支任务：双重 GDB 调试系统调用与返回

**负责人：** 李华濂（2412351）。

使用正式 `bin/kernel`、正式 ucore.img 与正式 hello 用户 ELF，执行真实 `proc_init → init_main → kernel_execve → load_icode`，无独立启动入口或 do_* 替身。两层 GDB 实际连接：宿主 GDB（/usr/bin/gdb）调试执行 QEMU 的 x86-64 宿主程序，客户机 GDB（gdb-multiarch）通过 QEMU 调试 stub 观察 ucore 与用户程序的 RV64 状态。观察到同一次 getpid 从 U 态 ecall（0x800094）进入 S 态并经 sret 返回 0x800098，返回值 a0=2。

实际宿主调用栈确认的路径为：

```text
翻译：gen_intermediate_code -> translator_loop -> riscv_tr_translate_insn
      -> decode_opc -> decode_insn32 -> trans_ecall -> generate_exception
执行：生成代码 -> helper_raise_exception -> riscv_raise_exception
      -> cpu_loop_exit_restore -> CPU 循环处理异常 -> riscv_cpu_do_interrupt -> S 态 __alltraps
内核：SAVE_ALL -> trap -> trap_dispatch -> exception_handler -> syscall
      -> sys_getpid -> 当前帧 a0 写回 -> RESTORE_ALL
返回翻译：trans_sret -> 生成 gen_helper_sret 对应调用
返回执行：生成代码 -> helper_sret -> 返回 retpc -> 生成代码写 cpu_pc -> 用户指令
```

**TCG 与 TB 缓存：** TCG 先把客户机指令翻译成中间操作再生成宿主机器码。`trans_ecall/generate_exception` 执行时是在生成「以后运行时调用 helper」的代码；生成代码真正执行才调用 helper、修改 exception_index 并切入异常处理。QEMU 缓存翻译块 TB，相同上下文再次执行时复用已生成机器码，因此翻译断点不一定每次触发，而运行时 helper 仍可能执行；遇到翻译断点不触发时，应先看运行时断点、核对 PC 与源码，再以全新 QEMU 进程和精确指令地址断点重做。Lab2 地址翻译调试也涉及 TCG：访存经软件 TLB 快速路径，未命中进入 `tlb_fill/get_physical_address` 页表遍历；TB 缓存与软件 TLB 缓存不是同一个缓存。

12 张实时调试界面截图保存在 `report/images/dual-*.png`，多终端操作、QEMU 关键代码位置、版本差异（QEMU 4.1.1 的 `op_helper.c` 实际把 SPIE 置 0，而非现行规范的置 1）、答辩简答与边界见[系统调用双重GDB调试与答辩说明](系统调用双重GDB调试与答辩说明.md)。

---

## 五、测试与验证

### 5.1 可复现命令

在 `/home/lhl/os2026-lab5` 分支根目录执行：

```bash
conda activate os2026
make -C code -j2                                   # 正式全量构建（返回 0，链接成功）

python3 report/tests/foundation/run.py             # 基础迁移独立检查
python3 report/tests/foundation_finish/run.py      # 页表打印收尾检查
python3 report/tests/module_one/run.py             # 模块一软件接口 + 真实 U 态链
python3 report/tests/module_one/run.py --timer-only
python3 report/tests/module_two/run.py             # 模块二主机检查（9 项）
python3 report/tests/module_three/run.py           # 模块三复制与失败回滚
python3 report/tests/module_three/run_exit_range.py
python3 report/tests/module_four/run.py            # 模块四生命周期与回收

python3 report/tests/cow/run.py                    # COW 独立检查（-O0/-O2）
python3 report/tests/cow/real_user.py              # COW 真实用户测试（QEMU 4.1.1）
python3 report/tests/cow/full_grade.py             # COW 原评分回归（130/130）
python3 report/tests/dirty_cow/run.py              # Dirty COW 确定性反例

# 正式原评分（默认 QEMU 8.2.2，需 conda 环境的 gdb-multiarch）：
conda activate os2026 && cd code && make grade
# 双重 GDB 复现截图：
/home/lhl/anaconda3/bin/python3 report/tools/dual_gdb/capture.py
```

### 5.2 实际验证结果

| 项目 | 真实结果 | 证明范围 |
|---|---|---|
| 前序迁移 13 个独立镜像 | 启动、-O0/-O2 内存与 S/U Trap、六个初始化边界通过 | 实际入口、DTB、分配器、Trap 汇编 |
| 模块一 4 个独立镜像 | -O0/-O2 软件接口与真实 U 态链通过 | 实际 trap/分发/适配/用户封装/编号/参数/指针/返回 |
| 模块二 9 项主机检查 | -O0/-O2 加 ASan/UBSan 通过 | 实际模块二函数、VMA 管理、失败回滚；CSR/调度为替身 |
| 模块三独立检查 | -O0/-O2，18 个分配失败点、共享/复制、进程链通过 | 真实复制与引用，不运行子用户进程 |
| 模块四独立检查 | -O0/-O2，13 次退出回收、9 次阻塞等待通过 | 真实内核线程退出/wait/回收 |
| print_pgdir | -O0/-O2，三级叶/范围合并/规范地址/权限通过 | 真实 Sv39 解码打印 |
| 正式 make | 返回 0，ELF 和 ucore.img 链接成功 | 构建链接，不代表启动成功 |
| 原 make grade | **130/130**（默认 QEMU 8.2.2） | 原注入器、断言、分值、13 个用户程序全通过 |
| COW 独立检查 | -O0/-O2，17 个分配失败点、单引用免复制、回滚通过 | 真实页表/字节/引用/链表 |
| COW 真实用户测试 | cowtest pass、init check memory pass | 正式内核、装载/调度/生命周期、无后端替身 |
| COW 原评分回归 | **130/130** | 原注入和判据 |
| Dirty COW 反例 | 不安全陈旧 pin 污染 peer=99；检查式写保持 peer=11 | 确定性教学内核反例，非 Linux CVE 复现 |
| 双重 GDB | 12 张截图，ecall 进入/sret 返回 a0=2 全链观察 | QEMU 4.1.1 正式 hello，两层 GDB 同源匹配 |

必做与 COW 原评分均在默认 QEMU 8.2.2 达到 130/130；双重 GDB 因需调试 QEMU 自身源码，仍在 QEMU 4.1.1 调试构建上完成。

### 5.3 测试截图

双重 GDB 的 12 张实时截图已保存：

![用户 ecall 前](images/dual-01-user-before-ecall.png)
![ecall 翻译](images/dual-02-host-ecall-translation.png)
![运行时异常](images/dual-03-host-runtime-exception.png)
![委托前](images/dual-04-host-delegation-before.png)
![进入 S 态](images/dual-05-host-s-mode-entry.png)
![内核分发](images/dual-06-kernel-dispatcher.png)
![sret 前](images/dual-07-guest-before-sret.png)
![sret 翻译](images/dual-08-host-sret-translation.png)
![sret 运行时入口](images/dual-09-host-sret-runtime-before.png)
![返回检查](images/dual-09a-host-sret-checks.png)
![helper 返回后](images/dual-10-host-sret-runtime-after.png)
![真正回到用户](images/dual-11-user-returned.png)

图：正式 hello 的 getpid 进入内核分发，tf 中调用号为 0x12，epc 已推进至 0x800098；以及 sret 返回后客户机停在原 ecall 后继指令，a0 为真实 PID 2。

其余独立检查（foundation、模块一、模块四、正式 make grade）的原始 console 与构建日志保存在 `report/evidence/`，尚未渲染为终端截图图片；`report/images/README.md` 保留了待补清单。这些日志不能当作伪造截图使用。

---

## 六、实验总结与收获

### 对操作系统的理解

| 本实验知识点 | 对应 OS 原理及关系 |
|---|---|
| U/S 切换、sscratch、可信内核栈 | 特权隔离与异常处理。硬件记录部分 CSR，软件保存通用寄存器，二者共同构成可恢复现场 |
| syscall/sys_* 与 do_* 分层 | 系统调用机制与内核服务。入口解决 ABI 和边界，后端处理具体业务与资源状态 |
| ELF 装载与 load_icode | 可执行映像装载。ELF 字节进入内存不等于建立用户地址空间，后者由运行时逐段建 VMA/PTE 完成 |
| fork 与地址空间复制 | 进程创建与虚拟内存。mm_count（进程引用）与 Page.ref（页映射引用）必须区分，CLONE_VM、share、COW 三者语义不同 |
| exit/wait/僵尸回收 | 进程生命周期与资源回收。退出先回收用户空间，栈和 PCB 留给父进程 wait 回收，父子关系与唤醒必须一致 |
| 引用计数与 COW | 共享资源与写时复制。共享只读、写故障复制、单引用免复制，父旧可写 TLB 必须失效 |
| 用户指针与 VMA 检查 | 地址空间保护。检查合法区间不等于数据永远驻留，也不能替代实际复制时的资源协调 |
| TCG 翻译/执行与 TB/TLB 缓存 | 模拟器与虚拟化。翻译时生成 helper 调用，执行时才真正产生异常；TB 与软件 TLB 不是同一缓存 |
| 局部关中断 | 单核临界区保护。恢复的是原状态，不能当成多核互斥锁 |

OS 原理中重要但本实验没有对应实现的内容包括：文件系统上的可执行文件与按需分页、多核同步与 TLB shootdown、完整信号与权限模型、可恢复的用户内存复制、换页/交换、动态链接与 ASLR、argv/envp/auxv 传递等。页表非叶 PTE_U 与旧断言矛盾已按 Sv39 规范修复，默认 QEMU 8.2.2 启动与评分均通过。

### AI 协作开发的经验

先核对实际占位、编号和接口，再限定实现范围，避免把同伴的函数一起生成；用户封装位宽问题说明「看懂注释不等于实际 ABI 正确」，时钟遗漏说明「中断计数正常也不等于调度链路完整」。软件帧、真实 U 态和完整进程检查需要分别提供证据，出现问题应保留失败日志后做最小修复，而不是改测试预期。对既有框架的问题（非叶 PTE_U、divzero 未定义行为、SLOB 空闲页回收）要分清「适配」「修复」与「擅自改评分判据」的边界：适配和修复保留原分值与输出预期，非叶项这类规范违规通过把构造和自检一起改为合法编码来修复，而不是放宽断言或改判据。COW 这类挑战要先冻结必做基线、明确 Spec 与状态机，再写增量，并区分「普通完整复制」「无条件共享可写」「写入即放宽权限」等错误算法。
