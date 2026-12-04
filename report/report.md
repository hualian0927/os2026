# 操作系统实验报告

## 实验基本信息

| 项目 | 内容 |
|---|---|
| **实验名称** | Lab5：用户程序 |
| **小组成员** | 李华濂（2412351）、肖子昂（2412181）、杨昊冉（2312115） |
| **完成日期** | 2026-12-04 |
| **最终提交范围** | 前序迁移与双向 Trap、模块一至四、编译/页表打印收尾、必做集成与 130/130 回归、COW/Dirty COW 挑战、双重 GDB 与预加载思考题 |

**核验状态（2026-12-04）：** 必做全部实现完成，原评分判据在默认 QEMU 8.2.2 下达到 130/130；COW 挑战实现并通过独立与真实用户测试；双重 GDB 分支任务完成并有 12 张实时截图。页表非叶项已按 Sv39 规范修复（非叶 U=0 及对应自检），默认 QEMU 8.2.2 可正式启动并通过评分。本次另一次评分出现 123/130：父子进程的逐字符输出交错使 exit 的整句匹配失败，但退出码和最终回收通过；随后实时验收重新得到 130/130。该非确定性输出风险尚未通过本次格式整理消除，失败日志保留，不能声称任意重复运行都满分。本次交付按用户“当前评分为 130/130 后推送”的要求，在 lab5 分支进行正常提交并推送；实际提交版本以 Git 记录为准。

### 小组分工

**练习与模块分工（最终）：**

| 成员 | 负责的练习/模块 |
|---|---|
| 李华濂（2412351） | 必要前序迁移、启动适配、双向 Trap、完整模块一、编译/页表打印收尾；**接续完成模块三、模块四**；必做集成与 130/130 回归；COW/Dirty COW 挑战、双重 GDB、预加载思考题及最终报告 |
| 肖子昂（2412181） | 完整模块二：进程结构初始化、内核线程更新、首个用户程序装载、exec 及 wait |
| 杨昊冉（2312115） | 前期分工文档与历史迁移来源；模块三、四最终由李华濂接续实现 |

**实验报告分工：** 李华濂写迁移/Trap/模块一/模块三四/收尾/集成/挑战/双重 GDB/预加载；肖子昂写模块二正文；报告整合由李华濂完成。杨昊冉的模块三、四在最新安排下已改由李华濂接续实现，保留杨昊冉已有的迁移来源署名，新接续实现标记为李华濂的学号。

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
| 李华濂（2412351） | Codex | GPT-6（本次会话）；早期具体版本未留存 | 用于源码核对、受限实现、独立检查、结果审查与双重 GDB 脚本 |
| 肖子昂（2412181） | Codex | GPT-6 | 2026-11-30 模块二实现、审查及独立测试 |
| 杨昊冉（2312115） | 历史工具未记录 | 历史模型未记录 | 保留前序代码真实署名，不推测工具或模型 |

实际提示词材料按 2026-12-04 要求重新归档至 `report/prompt.md`（前 6 轮已记录，本次审查另行追加），此前暂停期间的对话不补录，不编造模型版本或交互内容。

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

#### 模块功能描述

迁移的主要接口包括 `page_init`、完整 Best-Fit、`page_insert/page_remove`、必要的基础创建/切换/调度，以及 `RESTORE_ALL` 和 `__alltraps`。迁移来源保留在代码注释中，没有覆盖 Lab5 新增的 `alloc_proc`、`kernel_thread`、`copy_mm` 等占位。既有调度和 switch 实现保留 2312115 的来源。

目标 Trap frame 共 288 字节，由 32 个通用寄存器槽和 status/epc/tval/cause 组成。U 态进入时交换 sp 与 sscratch，切到可信内核栈并保存用户 sp；S 态进入时继续使用原内核栈。`__alltraps` 将保存后的帧 sp 放入 a0，调用 `trap(tf)`。恢复时先采用 C 处理后的 status/epc，再恢复通用寄存器，最后恢复 sp。返回 U 态时 sscratch 指向可信内核栈顶，返回 S 态时为 0；sret 按 SPP 决定返回级别，以 SPIE 恢复 SIE。

#### 最终提示词

早期实现的逐字对话未完整保存。以下是依据现有接口、真实实现与验证边界整理的可复现规格提示词，不冒充历史原话；本次实际审查请求保存在 [交互记录](prompt.md)。

```text
[RELY] 保留 Lab5 的 SAVE_ALL 和 288 字节 trapframe，复用已经完成的页分配、页表和线程切换。
[SPECIFICATION] 在 lab2/lab3/lab4 指定迁移位置补入实现；RESTORE_ALL 根据 SPP 区分返回 U/S，U 返回时恢复可信内核栈指针到 sscratch，S 返回时清零；最后恢复 sp。
[CHECK] 验证 S/U 往返、寄存器与帧修改、中断状态、真实时钟通知；不把独立探针当作完整进程测试。
```

#### 实现迭代过程

2026-11-23 的独立检查发现时钟迁移遗漏：原处理只重装定时器和计数，没有设置 `need_resched`，导致 spin 用户程序的子进程一直自旋、父进程无法重新获得 CPU 去 kill。先保留失败证据（100 ticks 后仍超时），再只在 current 非空时设置 `need_resched`，仍由既有 Trap 出口在 U 态返回时调度。本次复核在原探针的普通复制编译模式下重新通过真实时钟检查，没有把历史 Bug 记成本次新发现。


### 功能模块一：用户态系统调用

**负责人：** 李华濂（2412351）。

#### 模块功能描述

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

#### 最终提示词

早期实现的逐字对话未完整保存。以下是依据现有接口、真实实现与验证边界整理的可复现规格提示词，不冒充历史原话；本次实际审查请求保存在 [交互记录](prompt.md)。

```text
[RELY] libs/unistd.h 编号、a0 编号及 a1 到 a5 参数约定、current->tf 和既有 do_* 接口。
[SPECIFICATION] 在 exception_handler 中先推进 ecall 的 EPC 4 字节；syscall 检查完整 64 位编号及空项，正确分发九个 sys_*，保留有符号返回及后端改帧。检查用户范围；用户封装显式补齐五槽，不用 sd 写入四字节 int。
[CHECK] 非法编号、指针、参数、返回与真实 U 态 ecall/sret；后端业务由完整内核和正式用户程序验收。
```

#### 实现迭代过程

第一阶段补齐静态声明和全部分发函数，解决分发表引用未声明 sys_* 的编译问题。第二阶段修复用户封装 ABI：原 `ret` 是 4 字节 int 但汇编用 `sd` 写 8 字节，且无条件读取 5 个可变参数、只声明 memory 约束；修复后保留公开用户函数签名，内部改为固定 5 参数、显式补零及 a0～a5 寄存器读写约束。第三阶段用软件接口镜像和真实 U 态镜像分别验证编号/参数/错误码/current->tf 及 8 种公开封装的 16 轮往返，后端缺失时仅在独立镜像使用明确标注的调用探针，正式源码没有空 do_* 或假返回。

### 功能模块二：创建加载第一个用户进程

**负责人：** 肖子昂（2412181）。实现日期：2026-11-30。

#### 模块功能描述

**需要实现/修改的函数：**

```c
static struct proc_struct *alloc_proc(void);
int kernel_thread(int (*fn)(void *), void *arg, uint32_t clone_flags);
static int init_main(void *arg);
static int user_main(void *arg);
static int kernel_execve(const char *name, unsigned char *binary, size_t size);
int do_execve(const char *name, size_t len, unsigned char *binary, size_t size);
static int load_icode(unsigned char *binary, size_t size);
int do_wait(int pid, int *code_store);
```

已完成 `alloc_proc/kernel_thread/init_main/user_main/kernel_execve/do_execve/load_icode/do_wait`，生产改动集中于 proc.c，对应 lab5 function2 注释均填入 2412181。完整 Spec、函数说明、真实问题、接口约定、测试边界及原理分析见[模块二实现与验证说明](模块二实现与验证说明.md)。

**功能与核心逻辑：** `alloc_proc` 初始化 PCB 及 Lab5 新字段；`kernel_thread` 构造 S 态帧并调用模块三 `do_fork`。`init_main` 创建 `user_main` 并等待回收全部后代；`user_main` 从内核链接的 ELF 符号选择默认 hello 或 TEST 程序。`kernel_execve` 成功后通过可信内核栈顶的帧进入 `forkrets`/异常返回路径，不能仅调用 `do_execve` 后返回 C 调用者。

**装载 Spec：** 校验 ELF64 小端 RV64 静态可执行格式、程序头与文件范围、`filesz≤memsz`、无溢出的用户区间、栈冲突、段权限和可执行入口；当前拒绝页范围重叠的 LOAD 段。先创建 mm/根表/VMA，逐页清零并复制段文件字节，完整清零 BSS。用户栈最低页保留保护，其余 255 页提前映射，因为当前没有按需缺页恢复。全部成功后设置引用、页表、用户入口/sp，并设置 SPIE/SUM、保留 RV64 UXL、清除 SPP/SIE。

**exec/wait Spec：** exec 先检查名称与二进制并保存 ELF 快照，防止旧 mm 回收后输入失效；格式或快照分配失败保留旧 mm。提交后切内核根表、递减旧 mm 引用并按零引用回收，再装载新映像；此后失败进入 `do_exit`。wait 只接受本进程子进程，pid=0 任意、NULL 输出合法；扫描与睡眠状态设置在短关中断段完成，唤醒后重新检查；先写 4 字节退出码，再摘链释放内核栈与 PCB，错误不能消耗僵尸。

#### 最终提示词

早期实现的逐字对话未完整保存。以下是依据现有接口、真实实现与验证边界整理的可复现规格提示词，不冒充历史原话；本次实际审查请求保存在 [交互记录](prompt.md)。

```text
[RELY] 保留 proc_struct、trapframe、mm/VMA 接口和同伴的模块一、三、四。
[SPECIFICATION] 在 lab5 function2 位置实现 alloc_proc、kernel_thread、init_main、user_main、kernel_execve、do_execve、load_icode、do_wait。验证 ELF64/RV64 边界，按段装载并清零 BSS，建立受保护的用户栈，正确构造 SPP/UXL/入口和 sp；exec 销毁旧 mm 前保存输入；wait 写回成功后才回收僵尸。
[CHECK] 正常装载、非法 ELF、分配失败清理、共享引用、等待唤醒与中断状态；主机 shim 与真实 QEMU 证据分别标注。
```

#### 实现迭代过程

**实际问题与修正：** 审查发现初版 status 丢弃 UXL，以及 init_main 返回会触发禁止 initproc 退出的路径，分别改为保留 UXL 和进入监视器。主机测试用 AddressSanitizer/UndefinedBehaviorSanitizer，覆盖 ELF 字节/BSS/权限/栈/帧、非法头与边界、逐个分配失败回滚、exec 旧映像和共享引用、wait 链表/阻塞/重验/kill，以及 kernel_execve 的返回入口交接，最终 9 项检查通过（run-pu0e5x3t）。CSR、页映射、模块三四及调度/返回在主机支架中有替身，故不代表真实用户运行或完整 grade 通过。

本次补充核验现有 `user/exectest.c`：由真实 U 态 `exec/sys_exec` 提交用户缓冲区中的 ELF，先验证非法 ELF 返回后旧程序仍可运行，再成功替换旧 mm；新映像执行退出码 42，由父进程 wait 取回。正式内核随后打印 `init check memory pass.`。该结果覆盖真实用户来源 exec，区别于模块二早期的主机替身检查。

### 功能模块三：复制用户进程

**负责人：** 李华濂（2412351），按最新安排接续此前空缺。

#### 模块功能描述

**需要实现/修改的函数：**

```c
int do_fork(uint32_t clone_flags, uintptr_t stack, struct trapframe *tf);   // kern/process/proc.c
static int copy_mm(uint32_t clone_flags, struct proc_struct *proc,
                   struct cow_fork_tx *tx); // kern/process/proc.c，COW 内部扩展
int dup_mmap(struct mm_struct *to, struct mm_struct *from);                  // kern/mm/vmm.c
int copy_range(pde_t *to, pde_t *from, uintptr_t start, uintptr_t end, bool share); // kern/mm/pmm.c
```

指导书普通复制版本的 `copy_mm` 原型为两个参数；COW 增量增加内部事务参数 `tx`，用于在发布子进程前统一提交父页降权和失败清理，不改变用户系统调用 ABI。原 `dup_mmap/copy_range` 的普通复制实现继续保留。

**功能说明与行为规格：** 复制父进程执行环境，使子进程拥有自己的 PCB、内核栈、trapframe 和用户地址空间映像。三种 mm 路径严格区分：

| 场景 | 规格 |
|---|---|
| 当前 mm 为空（内核线程） | copy_mm 不创建/引用用户 mm，子进程沿用 alloc_proc 初始化的 boot_pgdir_pa |
| CLONE_VM | 锁定原 mm，增加 mm_count，子进程引用同一 mm 和根表；不重复增加 Page.ref |
| 普通 fork | 创建新 mm 和根表，按 VMA 复制数据页；内容与 R/W/X/U 保持，成功后 mm_count=1 |
| copy_range share=1 | 显式物理页共享原语，独立页表增加映射引用；不等于共享同一 mm，也不具有 COW 写隔离 |

`dup_mmap` 保持 VMA 范围、顺序和权限，先登记目标 VMA 再复制数据，使部分失败也有完整清理范围。`copy_range` 遍历源页表，跳过空洞（缺整个末级表按 2MiB 边界跳过），拒绝目标已有有效映射（返回 `-E_INVAL`），复制整页或显式共享，再通过实际 `page_insert` 维护引用。

**失败资源所有权：** `do_fork` 完整建立父子兄弟链、哈希、全局进程链、PID 和计数后，在必要中断保护下发布可运行状态。任一阶段失败（alloc_proc、内核栈、新 mm/根表、VMA/数据页/中间表、发布前进程上限）都有明确清理，保持父进程有效、未发布子进程不可被调度、既有页表与共享 mm 不得误释放。`mm_count` 与 `Page.ref` 分别统计共享 mm 的进程引用和物理页映射引用，二者不混淆。

#### 最终提示词

以下原文已保存在 [实际交互记录](prompt.md)，不是事后虚构的对话。

```text
我是李华濂，2412351，现在接续完成此前尚未实现的Lab5完整模块三，请在/home/lhl/os2026-lab5/code核对最新实际源码和待填占位，先说明行为规格，再实际实现proc.c的copy_mm和do_fork、vmm.c的dup_mmap、pmm.c的copy_range。复用肖子昂已实现的alloc_proc/kernel_thread、setup_kstack/setup_pgdir、已有copy_thread和进程登记辅助函数，以及我已完成的Trap和页映射接口，不另写一套创建器，不整文件覆盖既有实现或改写原作者署名。区分当前进程mm为空的内核线程、CLONE_VM共享mm和普通fork复制mm；mm_count统计共享地址空间的进程关系，Page.ref统计页映射引用，二者不能混淆。普通fork先采用必做的独立复制，不提前加入COW；结合真实调用者明确copy_range的share参数语义，不把CLONE_VM、share和COW等同。保持VMA范围、顺序和权限，正确复制已映射页面和稀疏区，初始化子内核栈、子帧a0=0、已推进的epc和首次forkret上下文，成功时父返回子PID；完整建立父子兄弟链、哈希、全局进程链、PID和计数，在必要中断保护下发布可运行状态。逐项定义内存不足、页表分配失败和部分复制失败的资源所有权与回滚，保持父进程有效、未发布子进程不可被调度，既有页表与共享mm不得误释放。保留lab5 function3注释并在本次新填写位置用2412351，已有其他作者的注释和迁移来源保留，不改原测试或分值，不实现模块四或重写模块二；保留基线并进行当前可行的编译和真实实现独立检查，后端未齐时明确替身和完整运行缺项，不添加正式空函数，不自动commit/push
```

#### 实现迭代过程

**实现中发现并修复的必要依赖：** 既有 `exit_range` 用局部遍历的 `free_pd0` 判断整个中间表是否为空，存在两个相反的问题——跨空洞时把不存在的项当作不能释放的理由而遗留中间表；只遍历一个范围时又可能在表外仍有有效映射时提前释放整个中间表。修改前真实 QEMU 日志分别显示空洞清理后少归还一页、范围外映射变为 NULL。本轮在局部末级表清理后增加整个中间表的有效项扫描，确认全部为空才释放，两个原失败检查修复后均通过。

**验证：** 独立镜像在 -O0/-O2 下链接真实生产 proc/pmm/vmm 和分配器，覆盖原 Process Create 断言、普通复制、CLONE_VM 引用区别、显式 share 分支、PID/哈希/全局链/父子兄弟登记、预算 0～17 共 18 个分配失败点、初始及发布前进程上限回滚、SIE 恢复。详见[模块三实现与验证说明](模块三实现与验证说明.md)。

### 功能模块四：其余系统调用

**负责人：** 李华濂（2412351），按最新安排接续此前空缺。

#### 模块功能描述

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

#### 最终提示词

以下原文已保存在 [实际交互记录](prompt.md)，不是事后虚构的对话。

```text
我是李华濂，2412351，现在接续完成Lab5模块四，请在最新/home/lhl/os2026-lab5/code中先核对现有do_wait、模块三和进程关系辅助函数，再实际实现do_exit、do_yield和do_kill，保留lab5 function4并在新填写位置使用2412351，既有他人署名和来源保留。do_exit需要正确处理idle/init边界、退出码、用户mm共享引用及最后引用回收，切回安全根页表后释放不再使用的用户页表，转为僵尸态、通知等待父进程并将子进程按框架托管给init，保证与do_wait的兄弟链、唤醒和最终回收一致；当前正在使用的内核栈和PCB不能在退出路径提前释放，成功退出不能继续执行用户现场。do_yield按原检查返回0并设置need_resched，由已有调度路径接续；do_kill依据真实PID和状态契约拒绝无效目标，原检查要求do_kill(-1)返回-E_INVAL，通过PF_EXITING和可中断等待的唤醒使目标在安全位置退出，不直接从另一进程上下文销毁目标资源。复用现有schedule、wakeup_proc、局部中断保护和模块二do_wait，不把整个生命周期包进长期关中断区，不偷偷改等待规则、评分或模块一返回约定。先说明错误码、可能不返回和资源状态，再修改并检查差异；用真实实现验证退出顺序、共享mm、孤儿托管、等待唤醒、重复kill及资源恢复，本人错误先保留失败日志后最小修复；遇到跨模块依赖先给出接口证据，再由我在已接管的剩余范围内最小修复，保留肖子昂等人已完成主体及本次修改归属，不自动commit/push
```

#### 实现迭代过程

**退出与回收顺序：** `do_exit` 先拒绝 idle/init，校验框架必需的进程关系；短暂关中断后令 `current->mm=NULL`、`current->pgdir=boot_pgdir_pa`，把真实 SATP 切到 boot 根表并刷新 TLB。随后对旧 mm 加锁减共享计数，仅在计数降为 0 时调用 `exit_mmap → put_pgdir → mm_destroy`。再短暂关中断保存退出码、设置 `PF_EXITING/PROC_ZOMBIE`、唤醒等待的父进程、把子进程托管给 init，最后调用调度器。当前内核栈、PCB、PID 哈希和全局进程链在退出时保留，由父进程 `do_wait` 复制退出码后摘链并释放，因为提前释放会破坏仍在执行的栈。

**kill/yield 衔接：** `do_kill` 的 PID 查找、PF_EXITING 设置和睡眠唤醒在一个短临界区内完成；`WT_CHILD` 包含 `WT_INTERRUPTED`，因此等待孩子的目标可被 kill 唤醒，`do_wait` 恢复后在安全位置调用 `do_exit(-E_KILLED)`。`do_yield` 设置标志并返回 0，用户 Trap 返回检查随后调用 `schedule()`。

**验证：** 独立镜像在 -O0/-O2 下完成 13 次真实退出/回收和 9 次阻塞等待，覆盖退出顺序、栈与 PCB 生命周期、最后 mm 引用、CLONE_VM 共享、孤儿托管、kill 与等待、SIE 恢复与 yield、idle/init 退出保护；模块三回归同步通过。详见[模块四实现与验证说明](模块四实现与验证说明.md)。

### 代码填写位置与格式核验

必做实现保留指导书的 `lab5 function1/2/3/4` 注释，未留 `YOUR CODE`；模块二保留 2412181，接续实现及本次收尾保留 2412351，历史调度/切换来源 2312115 不被覆盖。新增 COW 类型、PTE 软件位和用户 exec 封装属于对应模块的支撑接口；`get_pte`、非叶自检、启动顺序、SLOB 和构建参数的必要改动另列于集成表，没有把它们伪称为原占位。

本次只对变更涉及的 C/H 代码及新增用户测试统一四空格缩进、函数括号与长行格式，保留汇编入口和评分源文件。`code/.clang-format` 给出可复现风格；格式化前后 C 词法记号一致，检查见 [格式核验](evidence/2026-12-04-review/format-verification.json)，原 `tools/test_lab5.c/.h` 与注入器仍和题目压缩包一致。

### 必做集成与阻塞解决

**负责人：** 李华濂（2412351）。

集成阶段把模块一至四连成完整内核，运行正式 `make`、`make qemu` 和原 `make grade`。在保留原评分注入器、断言、分值和输出判据的前提下，实际解决并修复了五个问题：

| 实际问题 | 处理 | 性质 |
|---|---|---|
| QEMU 4.1.1 下评分 GDB 报 `Truncated register 37 in remote 'g' packet` | 在评分生成的 GDB 命令中增加 `file bin/kernel` 和 RV64 架构设置 | 调试连接适配，没有改评分断言 |
| forktest 打印通过但 init 最终空闲页少 2 页 | GDB 确认进程数已回 2、SLOB 有整页空闲块；在 `kfree` 后回收完全空闲的后备页，保留不足一页的两端 | 必做资源回收修复，没有改最终页数断言 |
| divzero 输出 0，原评分要求 -1 | 原 C 表达式除零属未定义行为，实际反汇编无除法；改为真实 RV64 `divw` | 用户测试的 RV64 适配，原预期文本和分值保留 |
| 原 grade 用 `-device loader` 无法向 OpenSBI 提供下一阶段入口；`idt_init` 晚于触发访存异常的 PMM 自检 | `grade.sh` 改为 `-kernel` 启动；`init.c` 把 `idt_init()` 移到 `pmm_init()` 之前 | 启动适配，判据和注入位置不变 |
| 正式 `get_pte` 用 `pte_create(ppn, PTE_U | PTE_V)` 生成两个 U=1 的非叶项，原 `check_pgdir` 又断言 `boot_pgdir_va[0] & PTE_U`，均违反 Sv39「非叶项 U/A/D/R/W/X 清零」；默认 QEMU 8.2.2 正确拒绝该非叶项 | `get_pte` 两处非叶构造改为 `pte_create(ppn, PTE_V)`（U=0）；`check_pgdir` 非叶断言改为「两级非叶项 R/W/X/U/A/D 均为 0」 | 修复 Sv39 非叶项合法编码，叶权限检查、评分判据、分值与输出预期不变 |

评分实际经历 116/130、123/130，最后达到 **130/130**，并在默认 QEMU 8.2.2 下复现通过。各问题分别定位、保留失败日志后最小修复，没有整文件覆盖或抹除他人贡献。

**页表非叶项 Sv39 修复：** 旧 QEMU 4.1.1 对非叶项按 R/W/X 判断继续遍历、未拒绝 U 位，所以此前可运行；默认 QEMU 8.2.2 按规范拒绝 U=1 非叶项。修复不是放宽断言、也不是按测试阶段临时切换权限，而是把非叶构造与自检都改为符合 Sv39 的合法编码，叶权限检查与评分判据保持不变。修复后默认 QEMU 8.2.2 正式 `make qemu` 启动通过，原 `make grade` 达到 130/130。详见[必做集成检查与阻塞说明](必做集成检查与阻塞说明.md)。

### Challenge：COW 与 Dirty COW 及状态转换

**负责人：** 李华濂（2412351）。

#### 最终提示词

以下原文已保存在 [实际交互记录](prompt.md)，不是事后虚构的对话。

```text
依据已确认的COW规格，在全部必做已通过的可比Lab5基线上实际实现本人挑战增量，我是李华濂2412351。先列明需要修改的最小函数，区分我接续完成的普通fork/生命周期必做实现和本次COW挑战增量；肖子昂的模块二以及杨昊冉等人已有辅助代码、迁移来源和真实贡献继续保留，不把未发生的实现记到别人名下，也不抹除别人已有署名。实现独立父子mm内的只读共享、明确COW软件标记、合法写故障后的复制或已选定的单引用优化、页引用及父子TLB一致性；真正只读页和非法地址仍拒绝，CLONE_VM继续采用既有共享mm语义。缺页处理按实际scause、stval、访问类型、VMA和PTE检查，不靠对所有缺页重新执行或直接加PTE_W绕过权限；让已确认的内核写用户缓冲区路径遵守同一COW规则。正确处理部分fork、页表分配和数据页复制失败，保留其他进程有效映射，不误释放共享页；失败后父权限要么正确回滚，要么保留已在Spec说明且可安全恢复的合法COW状态，不能静默吞掉异常。必要回收衔接只在本次剩余任务接管范围内最小修改，不重写无关装载、syscall或调度，不更改原评分条件。先说明不变量再写入核对差异，运行当前可行编译和关键真实访存检查；遇本人问题保留失败再修复，未覆盖的页故障或资源顺序如实列出，不自动commit/push
```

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

#### 实现迭代过程与 Dirty COW 对照

COW 的设计先固定普通复制基线，再分别实现 fork 准备/提交、写故障解除、内核写回和失败清理，独立元数据检查与正式用户访存分开验证。本次审查发现 Dirty COW 测试的旧 runner 缺少实际 hello ELF 链接数据，因此只停在链接错误，报告原先的“已通过”没有证据。修复测试支架为嵌入真实 hello ELF（不加假后端或假符号）后，`-O0/-O2` 才实际完成反例、正确路径及页数恢复检查。证据见 [Dirty COW 检查](evidence/2026-12-04-final/dirty-cow-99xmale9/summary.json)。

```mermaid
stateDiagram-v2
    [*] --> PrivateWritable: 分配与装载，W=1/ref=1
    PrivateWritable --> SharedCOW: fork提交，父子W=0/COW=1
    SharedCOW --> PrivateWritable: 多引用写故障，复制并替换写入者映射
    SharedCOW --> PrivateWritable: 单引用写故障，仅恢复W
    SharedCOW --> SharedCOW: 分配失败，原映射/内容/引用不变
    SharedCOW --> Released: 最后映射退出并释放
    PrivateWritable --> Released: 最后映射退出并释放
    [*] --> TrueReadonly: 只读段装载
    TrueReadonly --> TrueReadonly: fork共享；写入被拒绝
    TrueReadonly --> Released: 最后映射退出并释放
    Released --> [*]
```

**Dirty COW 受控模拟：** 题目所指 Dirty COW（CVE-2016-5195）涉及 Linux 私有只读文件映射、GUP 写访问重试与映射丢弃之间的竞争；本教学内核没有对应的文件页缓存、madvise 和 GUP/pin 用户接口，因此没有声称复现 Linux CVE，而是在独立镜像中构造「确定性 COW 陈旧物理页 pin」反例：一个不安全的内核拷贝例程在解除 COW 之前缓存了旧物理页，随后该映射被替换，写旧页会污染另一个进程的数据；对照的正确路径走生产 `copy_to_user`，先解除 COW 再写，peer 数据保持不变。详细状态转换、失败回滚、验证边界和未覆盖项见[COW挑战实现与验证说明](COW挑战实现与验证说明.md)。

Linux 官方修复保留 `FOLL_WRITE` 所表达的写访问意图，引入 `FOLL_COW` 单独记录曾经完成 COW，并结合当前 PTE dirty 状态判断该事实是否仍有效。关键是不能把“过去解除过 COW”当作“现在取得的页仍可写”。这与教学反例中“物理页仍被引用，不代表仍有写入它的授权”相对应；两者没有相同的文件系统和并发路径，本文只称为机制类比和受控反例。[漏洞说明](https://dirtycow.ninja/)、[Linux 官方修复提交](https://github.com/torvalds/linux/commit/19be0eaffa3ac7d8eb6784ad9bdbc7d67ed8e619)。

| 对照步骤 | 错误路径 | 正确路径 |
|---|---|---|
| 父子 fork 后 | 同一物理页 P，双方 COW 只读 | 同样的生产 fork 与页引用 |
| 缓存/解析目标 | 错误路径缓存并 pin 旧 P；父映射已换成 Q | 按当前 mm/VMA/PTE 检查并解除 COW |
| 内核写入 99 | 直接写旧 P，另一进程变成 99，父 Q 仍为 11 | 生产 copy_to_user 写当前私有页，父为 99、另一进程仍为 11 |
| 真正只读区 | pin 不应成为提升写权限的理由 | 检查失败，原值保持 11 |
| 清理 | 释放测试 pin 和两个 mm | 两个优化级别均恢复初始空闲页数 |

### 思考题：用户程序预加载时机及与常见 OS 的区别

**负责人：** 李华濂（2412351）。

1. **构建用户 ELF：** Makefile 用 `tools/user.ld` 把用户代码静态链接，起始 0x800020，入口 `_start`，生成 `obj/__user_hello.out` 等完整 ELF。
2. **把 ELF 文件作为数据嵌入内核：** 内核链接命令使用 `--format=binary $(USER_BINS) --format=default`，内核因此含完整用户 ELF 字节，链接器产生 `_binary_obj___user_hello_out_start/_size`，`KERNEL_EXECVE` 宏引用它们。此时用户 ELF 字节已随镜像存在于 RAM，**但还不是该进程的用户虚拟地址映射**。
3. **运行时创建用户地址空间：** `user_main → kernel_execve → do_execve → load_icode`，创建 mm 和根页表，对每个 PT_LOAD 建立 VMA、分配物理页、建立用户 PTE、复制文件字节并清零 BSS；用户栈 VMA 在 USTACKTOP 以下预分配，最低页作 guard。
4. **发布并首次进入 U 态：** 设置 mm 引用、satp 与 TLB 刷新、fence.i，将 tf.sp=USTACKTOP、tf.epc=ELF 入口、SPP=0，经 `forkrets/__trapret/sret` 首次进入 U 态。

常见操作系统从文件系统按需装载时，先建立文件映射与 VMA，等缺页时再从文件或页缓存取入页面；本 Lab5 从嵌入内核的 ELF 内存缓冲立即分配并复制用户页和栈，不实现文件系统按需装载或用户缺页置换。这样安排是因为本阶段重点是用户进程、异常与生命周期，尚未建立从文件系统读取可执行文件和按需填页的完整路径；将 ELF 嵌入镜像可以减少前置依赖。GDB 的 `file`/`add-symbol-file` 只加载调试符号，不替内核创建用户页表。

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

**实际调试问题：** 首次只用 `si` 跨过 ecall 时，旧 QEMU 可能处理完整次系统调用后才停住，后续断点反而落到下一次 putc；过早设置通用 Trap 断点又会先命中打印或时钟中断。最终在用户 ecall 前定位特定调用，设置实际内核分发与用户返回地址硬件断点，锁定同一次 getpid。TCG helper 已返回但 `env->pc` 尚未被生成代码写回的中间状态，也不能被误判为返回失败。这些问题、断点修订和 AI 协作过程有原始失败日志与实际提示词记录。

这 12 张截图属于页表修复前的匹配 QEMU 4.1.1 与当时 ELF；这里的地址来自其归档反汇编，不应直接用于当前重新编译的内核。当前版本调试前应重新执行 objdump/nm；本次没有把历史图标成 QEMU 8.2.2 的调试现场。

12 张实时调试界面截图保存在 `report/images/dual-*.png`，多终端操作、QEMU 关键代码位置、版本差异（QEMU 4.1.1 的 `op_helper.c` 实际把 SPIE 置 0，而非现行规范的置 1）、答辩简答与边界见[系统调用双重GDB调试与答辩说明](系统调用双重GDB调试与答辩说明.md)。

---

## 五、测试与验证

### 5.1 可复现命令

在 `/home/lhl/os2026-lab5` 分支根目录执行：

```bash
conda activate os2026
make -C code -j2
make -C code qemu   # 看到 init check memory pass 后，Ctrl+A 再按 X 退出

python3 report/tests/foundation/run.py
python3 report/tests/foundation_finish/run.py
python3 report/tests/module_one/run.py
python3 report/tests/module_one/run.py --timer-only
python3 report/tests/module_three/run.py
python3 report/tests/module_three/run_exit_range.py
python3 report/tests/module_four/run.py
python3 report/tests/cow/run.py
python3 report/tests/cow/real_user.py   # 当前默认 QEMU 8.2.2；LAB5_QEMU 可显式指定
python3 report/tests/cow/full_grade.py # 独立副本，保留评分日志和原判据
python3 report/tests/dirty_cow/run.py

# 使用独立临时目录，避免删除其他人的 /tmp/lab5_grade：
LAB5_GRADE_WORK=$(mktemp -d /tmp/lab5-own-grade.XXXXXX)
make -C code grade GRADE_TMP="$LAB5_GRADE_WORK"

# 以下入口必须从分支根目录执行，不能先 cd code：
QT_QPA_PLATFORM=xcb /home/lhl/anaconda3/bin/python3 report/tools/capture_review.py
/home/lhl/anaconda3/bin/python3 report/tools/dual_gdb/capture.py
```

模块二的 9 项 ASan/UBSan/RV64 检查来自模块二交付时的真实历史版本；其主机 shim 假定模块三四尚缺，不能直接当作当前完整 COW 源码的测试入口。当前模块二由真实 hello、exectest、原评分与生命周期集成共同核验。模块一独立镜像固定 `LAB5_COW=0`，只测试入口和探针约定；COW 的生产默认仍为 1，由其专用检查验证。

### 5.2 实际验证结果

**推送前复核：** 当前源码再次运行原 `make grade`，QEMU 8.2.2 下 13 个用例全部通过，`Total Score: 130/130`，退出码 0。当前源码与本次评分副本逐文件哈希一致，见 [推送前核验](evidence/2026-12-04-publish/summary.json) 和 [完整输出](evidence/2026-12-04-publish/make-grade.log)。这次通过不删除前文记录的历史输出交错风险。

| 项目 | 真实结果 | 证明范围 |
|---|---|---|
| 前序迁移 13 个独立镜像 | 启动、-O0/-O2 内存与 S/U Trap、六个初始化边界通过 | 实际入口、DTB、分配器、Trap 汇编 |
| 模块一 4 个独立镜像 | -O0/-O2 软件接口与真实 U 态链通过 | 实际 trap/分发/适配/用户封装/编号/参数/指针/返回 |
| 模块二 9 项主机检查 | -O0/-O2 加 ASan/UBSan 通过 | 实际模块二函数、VMA 管理、失败回滚；CSR/调度为替身 |
| 模块三独立检查 | -O0/-O2，18 个分配失败点、共享/复制、进程链通过 | 真实复制与引用，不运行子用户进程 |
| 模块四独立检查 | -O0/-O2，13 次退出回收、9 次阻塞等待通过 | 真实内核线程退出/wait/回收 |
| print_pgdir | -O0/-O2，三级叶/范围合并/规范地址/权限通过 | 真实 Sv39 解码打印 |
| 正式 make | 返回 0，ELF 和 ucore.img 链接成功 | 构建链接，不代表启动成功 |
| 原 make grade | 实时验收 **130/130**；另一次 123/130 的输出交错失败已保留 | 原注入器、断言、分值、13 个用户程序全通过 |
| COW 独立检查 | -O0/-O2，17 个分配失败点、单引用免复制、回滚通过 | 真实页表/字节/引用/链表 |
| COW 真实用户测试 | 本次 QEMU 8.2.2 的 cowtest pass、init check memory pass | 正式内核、装载/调度/生命周期、无后端替身 |
| COW 原评分回归 | **130/130** | 原注入和判据 |
| Dirty COW 反例 | 本次 -O0/-O2 通过；不安全陈旧 pin 污染 peer=99，正确写回保持 peer=11 | 确定性教学内核反例，非 Linux CVE 复现 |
| 双重 GDB | 12 张截图，ecall 进入/sret 返回 a0=2 全链观察 | QEMU 4.1.1 正式 hello，两层 GDB 同源匹配 |

本次各项命令、源文件摘要和结果见 [审查索引](evidence/2026-12-04-review/summary.json)。正式实时评分见 [130/130 原始输出](evidence/2026-12-04-review/live-xq6bmjvv/formal-grade.log)。另一次评分中，`exit` 实际输出为父进程字符串被子进程插入（`I am the parent, waI am the child.` / `iting now..`），使原脚本无法匹配完整句子，得 123/130；同一日志仍有 `exit pass.` 和最终内存回收通过。[保留的失败评分](evidence/2026-12-04-cow/increment-2412351/full-grade-sn03jzdw/grade.log)。本次没有改调度、打印语义或评分规则来掩盖它。

双重 GDB 则是 QEMU 4.1.1 的已归档正式 hello 实验；其版本、源码和符号与本次默认 QEMU 8.2.2 的评分证据分别标注。

### 5.3 测试截图

指导书必做函数的实际定义位置见 [逐函数位置核验](evidence/2026-12-04-review/guide-function-locations.json)。

模板要求的正式启动与评分截图如下，均来自本次实际运行的 PTY 窗口，原始输出及图片哈希保存在截图索引中，未从历史日志生成图片。

![默认 QEMU 8.2.2 正式启动及 hello 回收](images/formal-qemu-current.png)

图：正式 make qemu，显示页表自检、hello pass 及 init 资源回收。

![原评分实时结果 130/130](images/formal-grade.png)

图：原注入与判据下的完整评分输出；另一次输出交错失败见上文，不从记录中删除。

![真实用户 COW 写入隔离及预期保护故障，最终回收见原始日志](images/formal-cow-current.png)

![真实用户 exec 替换旧地址空间](images/formal-exec-current.png)

双重 GDB 的 12 张历史实时截图已保存：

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

独立检查原始 console 与构建日志保存在 `report/evidence/`。本次正式启动、评分、COW 和 exec 已补实际运行截图；基础与探针类日志不伪装成正式用户进程截图。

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
