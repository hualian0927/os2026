> 2026-12-04 本次复核更新：本文正文保留对应历史阶段及当时的版本限制。当前非叶项修复、QEMU 8.2.2 评分、Dirty COW 对照、截图及已知输出交错风险，以 [主报告](report.md) 与 [审查索引](evidence/2026-12-04-review/summary.json) 为准；不要把历史“待实现/默认环境失败”当作当前状态。

# Lab5系统调用进入与返回：双重GDB调试及答辩说明

李华濂，2412351；2026-12-04。

## 一、实际完成范围和环境

本次使用**正式`code/bin/kernel`、正式ucore.img及正式hello用户ELF**，执行真实`proc_init -> init_main -> kernel_execve -> load_icode`，没有使用独立启动入口、手工用户映射、do_*替身或修改用户数据。两层GDB实际连接，观察同一次getpid从U态ecall进入S态并经sret返回U态，之后正式hello继续完成退出与内存回收。

**演示限定为QEMU 4.1.1（因需调试 QEMU 自身源码），不能据此单独宣称全部评分已通过。** 本轮双重 GDB 时默认 8.2.2 仍在 PMM 访问 0x100 时发生页异常；此后页表非叶项已按 Sv39 修复（非叶 U=0 及对应自检），默认 8.2.2 现已正式启动并原评分 130/130。同一正式镜像在 4.1.1 调试版上输出 `check_boot_pgdir() succeeded!`、`hello pass.` 和 `init check memory pass.`。完整起始日志与本轮源码摘要见[evidence目录](evidence/2026-12-04-dual-gdb/round-9xjb4jt8/)及[formal-preconditions.json](evidence/2026-12-04-dual-gdb/round-9xjb4jt8/formal-preconditions.json)。

我检查了`lab5/题目.txt`的分支任务：它要求沿用双重GDB方案，但全文没有硬性写出QEMU版本号。本机已存在带符号的QEMU 4.1.1及其源码，因此沿用它调试。具体匹配关系如下：

| 项目 | 实际使用 |
| --- | --- |
| 默认正式启动工具 | `/usr/bin/qemu-system-riscv64`，8.2.2；双重 GDB 时因非叶 U 位失败，其后已修复并通过 |
| 实际宿主被调试程序 | `/home/lhl/anaconda3/envs/os2026/bin/qemu-system-riscv64-debug` |
| 上述软链接真实文件 | `/home/lhl/anaconda3/envs/os2026/opt/qemu-debug-build/qemu-4.1.1/build/riscv64-softmmu/qemu-system-riscv64` |
| 该二进制对应源码 | `/home/lhl/anaconda3/envs/os2026/opt/qemu-debug-build/qemu-4.1.1` |
| 宿主调试器 | `/usr/bin/gdb`，调试x86-64宿主程序QEMU |
| 客户机调试器 | `/home/lhl/anaconda3/envs/os2026/bin/gdb-multiarch`，RV64目标 |
| 客户机内核符号 | 当前`code/bin/kernel` |
| 客户机用户符号 | 当前`code/obj/__user_hello.out`，额外add-symbol-file |

QEMU源码的8个关键文件逐一与已有`qemu-4.1.1.tar.xz`比对一致；build配置的VERSION、SRC_PATH及DWARF行信息指向同一源码树。二进制build ID为`f11a456d2d49d6c7072e7f0960c01229e9be8461`，实际函数断点能显示对应源码行。完整哈希和工具版本见[source-symbol-match.json](evidence/2026-12-04-dual-gdb/round-9xjb4jt8/source-symbol-match.json)。这不是拿4.1.1源码解释运行中的8.2.2。

4.1.1能运行当前镜像，有一个必须说明的兼容性局限：其`cpu_helper.c:258`附近对非叶项仅根据R/W/X判断继续遍历，没有像当前8.2.2那样拒绝本工程非叶项的U位。本轮双重 GDB 没有修改 get_pte 或原断言，也没有因此认定该编码符合现行 Sv39。其后页表修正已获应用：非叶构造改为 `PTE_V`、非叶断言改为「V 有效且 R/W/X/U/A/D 为 0」，默认 8.2.2 已通过。

## 二、复现实测和截图

已有工具均复用，没有安装环境。实时界面使用现有Anaconda基础Python中的PyQt5/pexpect；RV64工具和客户机GDB仍取os2026已有工具。可直接运行本次驱动：

```bash
conda activate os2026
cd /home/lhl/os2026-lab5
make -C code -j2
/home/lhl/anaconda3/bin/python3 report/tools/dual_gdb/capture.py
```

这是实际启动两层GDB、发送调试命令并抓取可见界面的脚本。已有归档存在时，重复运行会创建新的`live-*`目录和对应图片子目录，避免覆盖本次证据。若工程以后更改了默认用户程序，应先确认正式镜像仍装载hello；脚本针对hello的getpid，不能将另一个程序的地址混用。若没有X11或PyQt5，脚本明确失败，需要人工截图，不能用日志绘图替代。

本次最终原始材料：

- [宿主GDB日志](evidence/2026-12-04-dual-gdb/round-9xjb4jt8/host.log)、[完整宿主命令](evidence/2026-12-04-dual-gdb/round-9xjb4jt8/host-commands.json)。
- [客户机GDB日志](evidence/2026-12-04-dual-gdb/round-9xjb4jt8/guest.log)、[完整客户机命令](evidence/2026-12-04-dual-gdb/round-9xjb4jt8/guest-commands.json)。
- [真实串口输出](evidence/2026-12-04-dual-gdb/round-9xjb4jt8/qemu-console.log)、[镜像与12张截图摘要](evidence/2026-12-04-dual-gdb/round-9xjb4jt8/dual-summary.json)。
- [实际选中指令的反汇编](evidence/2026-12-04-dual-gdb/round-9xjb4jt8/selected-disassembly.txt)，以及`artifacts/`保存的匹配ELF、镜像和链接脚本。

图片通过实际GDB PTY进程的可见Qt前端窗口截图取得，没有回放日志、拼接终端或修改图像。每张图片记录抓取时原始输出的字节前缀和SHA256，已逐一校验一致。

| 图片 | 证明内容 |
| --- | --- |
| [01 用户ecall前](images/dual-01-user-before-ecall.png) | PC=0x800094、a0=18、a1至a5为0 |
| [02 ecall翻译](images/dual-02-host-ecall-translation.png) | trans_ecall和generate_exception实际翻译调用栈 |
| [03 运行时异常](images/dual-03-host-runtime-exception.png) | riscv_raise_exception、priv=0、exception=8、生成代码调用栈 |
| [04 委托前](images/dual-04-host-delegation-before.png) | async=false、cause=8、medeleg第8位为1 |
| [05 进入S态](images/dual-05-host-s-mode-entry.png) | priv=1、PC=stvec、sepc=原ecall、scause=8 |
| [06 内核分发](images/dual-06-kernel-dispatcher.png) | 真实PID=2、当前tf、内核syscall调用栈 |
| [07 sret前](images/dual-07-guest-before-sret.png) | a0=2、sepc=0x800098、sp已恢复用户值 |
| [08 sret翻译](images/dual-08-host-sret-translation.png) | trans_sret生成helper调用 |
| [09 sret运行时入口](images/dual-09-host-sret-runtime-before.png) | helper_sret实际入口、权限与状态 |
| [09a 返回检查](images/dual-09a-host-sret-checks.png) | retpc、prev_priv、RVC、TSR分支条件和实际源码位置 |
| [10 helper返回后](images/dual-10-host-sret-runtime-after.png) | priv=0、mstatus=0x40002；TCG调用者尚未写回PC |
| [11 真正回到用户](images/dual-11-user-returned.png) | PC=0x800098、a0=2，未进入下一次系统调用 |

![同一次调用的真实内核分发](images/dual-06-kernel-dispatcher.png)

图：正式hello的getpid进入内核分发，tf中调用号为0x12，epc已经推进至0x800098；这不是软件构造的测试帧。

![真正返回用户态](images/dual-11-user-returned.png)

图：本次sret返回之后，客户机停在原ecall后的指令，a0为真实PID 2。宿主日志同时确认CPU priv=0。

## 三、多终端手动操作

下列地址来自本次匹配ELF，工程重建后须重新反汇编核对：

| 位置 | 本次地址 |
| --- | --- |
| hello的sys_getpid中ecall | 0x800094 |
| 该ecall后继 | 0x800098 |
| 正式内核syscall | 0xffffffffc0205b1a |
| 正式__alltraps/stvec | 0xffffffffc0200d6c |
| 正式__trapret中的sret | 0xffffffffc0200e36 |

终端一先启动宿主GDB。15345应为空闲端口；如被使用，双方同时更换，不能结束别人的进程。

```bash
conda activate os2026
cd /home/lhl/os2026-lab5/code
LAB5_DUAL_SESSION=$(mktemp -d /tmp/lab5-dual.XXXXXX)
echo "$LAB5_DUAL_SESSION"
gdb -q --args /home/lhl/anaconda3/envs/os2026/bin/qemu-system-riscv64-debug \
  -machine virt -m 128M -smp 1 -nographic -bios default \
  -kernel bin/ucore.img -S -gdb tcp:127.0.0.1:15345 \
  -monitor none -serial "file:$LAB5_DUAL_SESSION/console.log"
```

宿主GDB执行：

```gdb
set pagination off
set confirm off
set debuginfod enabled off
set print thread-events off
info line helper_sret
run
```

这里的run启动真实QEMU；它因`-S`等待客户机继续，宿主界面显示Continuing是正常状态。宿主GDB作为QEMU父进程启动它，避免事后attach的ptrace权限差异。

终端二连接客户机：

```bash
conda activate os2026
cd /home/lhl/os2026-lab5/code
gdb-multiarch -q bin/kernel
```

```gdb
set pagination off
set confirm off
set architecture riscv:rv64
target remote 127.0.0.1:15345
add-symbol-file obj/__user_hello.out
info functions syscall
hbreak *0x800094
continue
x/3i $pc
info registers pc sp a0 a1 a2 a3 a4 a5
```

此时必须真停在ecall，a0=18。不要在启动前就断住所有`__alltraps`：hello先用putc打印字符串，还可能有时钟Trap，会抢先打断选定调用。用户态时本版客户机GDB读取部分内核内存和特权CSR会失败；此处仅读取用户寄存器，等S态再读取current/tf，特权信息也可由宿主读取env。

在客户机已经停到选定ecall后，先布置真实内核分发断点：

```gdb
hbreak *0xffffffffc0205b1a
```

然后到终端一的宿主GDB按Ctrl+C，再执行：

```gdb
break trans_ecall if ctx->base.pc_next == 0x800094
break riscv_raise_exception if exception == 8 && env->pc == 0x800094
break riscv_cpu_do_interrupt if cs->exception_index == 8
continue
```

宿主必须先continue，才能由客户机GDB发送下一步。在终端二执行`si`，然后回到终端一，应停在trans_ecall：

```gdb
p/x ctx->base.pc_next
bt 6
list
step
list
continue
```

step进入generate_exception，显示的是生成TCG操作，不是硬件此刻已经发生Trap。continue之后实际停到riscv_raise_exception：

```gdb
p env->priv
p/x env->pc
p exception
bt 6
list
continue
```

下一站为riscv_cpu_do_interrupt。以下均为GDB方便变量赋值，不修改客户机内存：

```gdb
set $observed_env = &((RISCVCPU *)cs)->env
tbreak cpu_helper.c:552
continue
p async
p cause
p/x deleg
p $observed_env->priv
p/x (($observed_env->medeleg >> 8) & 1)
p/x $observed_env->pc
p/x $observed_env->stvec
p/x $observed_env->mstatus
finish
p $observed_env->priv
p/x $observed_env->pc
p/x $observed_env->sepc
p/x $observed_env->scause
p/x $observed_env->mstatus
disable breakpoints
continue
```

实际为async=false、cause=8、deleg=0xb109，满足S态委托分支；finish后priv=1、pc=stvec。随后客户机GDB停在真实内核syscall入口：

```gdb
p current->pid
p/x *current->tf
p/x current->tf->gpr.a0
p/x current->tf->epc
bt 4
hbreak *0xffffffffc0200e36
continue
x/i $pc
info registers pc sp a0 sepc scause sstatus sscratch
hbreak *0x800098
disable 2
```

在全新会话中客户机2号断点是内核syscall，禁用它可以防止下一个putc混入；已有其他断点时须先`info breakpoints`核对编号。此时a0=2，sepc=0x800098。增加用户返回目标断点，可以准确观察这一条sret，而不依赖旧QEMU对跨特权级si的停止时机。

终端一再次Ctrl+C：

```gdb
break trans_sret if ctx->base.pc_next == 0xffffffffc0200e36
break helper_sret if cpu_pc_deb == 0xffffffffc0200e36 && env->sepc == 0x800098
continue
```

终端二执行`si`，回终端一跟踪：

```gdb
p/x ctx->base.pc_next
bt 6
list
continue
set $return_env = env
p env->priv
p/x env->sepc
p/x env->mstatus
p/x env->misa
list
tbreak op_helper.c:90
continue
next
next
p/x retpc
p prev_priv
p/x (env->mstatus & 0x400000)
p/x (env->misa & 4)
p/x mstatus
list
finish
p $return_env->priv
p/x $return_env->mstatus
p/x $return_env->pc
disable breakpoints
continue
```

函数检查通过后retpc=0x800098、prev_priv=0、TSR=0、RVC位为4。**helper刚返回时env->pc仍可能是sret地址**，因为返回目标值还要由生成代码写到cpu_pc；这不能直接判为返回失败。终端二随后停到用户目标：

```gdb
x/3i $pc
info registers pc sp a0
```

实际PC=0x800098、sp=0x7fffffe0、a0=2。此时可在宿主Ctrl+C后读取：

```gdb
p $return_env->priv
p/x $return_env->pc
p/x $return_env->mstatus
continue
```

实际priv=0、pc=0x800098。回客户机清理断点并让正式hello继续：

```gdb
delete breakpoints
detach
quit
```

终端三可用`tail -f`查看终端一打印出的临时目录内`console.log`；能看到正式hello、退出及init回收输出。结束时在**本次宿主GDB**按Ctrl+C，执行`kill`、`quit`结束自己的QEMU，不使用全局pkill。

重新核对地址的命令：

```bash
riscv64-unknown-elf-objdump -d --disassemble=sys_getpid obj/__user_hello.out
riscv64-unknown-elf-objdump -d --disassemble=__trapret bin/kernel
riscv64-unknown-elf-nm bin/kernel
```

## 四、QEMU关键路径、分支与状态

实际宿主调用栈确认的路径为：

```text
翻译：gen_intermediate_code -> translator_loop -> riscv_tr_translate_insn
      -> decode_opc -> decode_insn32 -> trans_ecall -> generate_exception
执行：生成的宿主代码 -> helper_raise_exception -> riscv_raise_exception
      -> cpu_loop_exit_restore -> CPU执行循环处理异常
      -> riscv_cpu_do_interrupt -> S态__alltraps
内核：SAVE_ALL -> trap -> trap_dispatch -> exception_handler -> syscall
      -> sys_getpid -> 当前帧a0写回 -> RESTORE_ALL
返回翻译：trans_sret -> 生成gen_helper_sret对应的调用
返回执行：生成代码 -> helper_sret -> 返回retpc -> 生成代码写cpu_pc -> 用户指令
```

`tb_gen_code`在冷TB生成时调用目标翻译入口；实际采集的六层栈从gen_intermediate_code到trans_ecall可见。更上层`tb_gen_code`与CPU循环的关系来自同一份源码阅读，不将未展开的栈层伪称为本轮断点。

| 代码位置（均为本机QEMU4.1.1） | 作用和关键分支 |
| --- | --- |
| `target/riscv/insn_trans/trans_privileged.inc.c:21` | trans_ecall统一生成U_ECALL异常号8，真正按特权级调整在运行时完成；本次原本就来自U态 |
| `target/riscv/translate.c:87` | generate_exception生成PC写入与raise_exception helper调用，设置TB不再顺序继续 |
| `target/riscv/op_helper.c:28` | riscv_raise_exception实际设置CPUState.exception_index，通过退出CPU执行循环处理异常 |
| `accel/tcg/cpu-exec.c:467` | CPU异常处理路径调用目标的do_interrupt；这是运行时CPU循环，不是译码函数 |
| `target/riscv/cpu_helper.c:503` | 分离同步/异步原因，ecall_cause_map根据原priv重映射；检查原priv<=S、cause位宽和委托位 |
| `target/riscv/cpu_helper.c:552` | 本次async=false、cause=8，medeleg第8位=1，走S分支，不是先进入M态再由SBI模拟转发 |
| `target/riscv/cpu_helper.c:555–566` | SPIE保存原SIE，SPP保存原priv，清SIE；写scause/sepc、选择stvec地址并切换到S |
| `target/riscv/insn_trans/trans_privileged.inc.c:43` | trans_sret检查目标是否有S扩展，生成运行时helper调用，结束当前TB且不直接链到旧上下文 |
| `target/riscv/op_helper.c:74–101` | helper_sret检查当前priv>=S；无C扩展时检查retpc对齐；检查TSR；取SPP为返回priv并恢复SIE |

本次S态入口stvec低两位为0，且异常不是异步中断，所以PC取stvec基址，不加cause×4。硬件在此只保存控制状态，GPR及用户sp仍要由正式SAVE_ALL保存。C层把epc加4并把getpid结果放入帧a0；RESTORE_ALL恢复用户通用寄存器和sp后，sret才完成特权级控制转移。

| 观测点 | priv/PC | 控制状态和返回值 |
| --- | --- | --- |
| ecall执行前 | U；0x800094 | a0=18；宿主mstatus=0x40002 |
| 委托完成 | S；0xffffffffc0200d6c | sepc=0x800094，scause=8，mstatus=0x40020 |
| 内核分发 | S；0xffffffffc0205b1a | tf.a0=18，tf.epc=0x800098，真实PID=2 |
| sret执行前 | S；0xffffffffc0200e36 | a0=2，sepc=0x800098，sstatus=0x40020，sp已是用户sp |
| helper返回但调用者未存PC | U；env.pc暂仍为sret地址 | helper返回0x800098，mstatus=0x40002 |
| 返回目标硬件断点 | U；0x800098 | a0=2、sp=0x7fffffe0，宿主再次确认priv=0 |

**架构要求和旧实现必须分开说明：** 按现行[RISC-V Supervisor规范](https://docs.riscv.org/reference/isa/v20240411/priv/supervisor.html)，sret后SIE取SPIE、SPIE置1、SPP清零，并按原SPP选择返回特权级。本机4.1.1的`op_helper.c:96`实际把SPIE置0；本轮实测0x40020变为0x40002，正好符合这份旧实现，而不是现行规范的SPIE置1行为。不能为迎合规范改截图、改状态值或声称两者完全相同。整个sstatus前后逐位相等本来就不是正确的验收条件。

## 五、TCG、TB缓存及与Lab2的关系

TCG先把客户机指令翻译成中间操作，再生成可以由宿主CPU执行的机器码。`trans_ecall/generate_exception`执行时是在生成“以后运行时调用helper”的代码；当生成代码真正执行，才调用helper_raise_exception、修改exception_index并切入异常处理。只看到trans_ecall断点，不能说明ucore此刻已经进入S态；本轮把翻译、运行时raise和do_interrupt前后分开观察。

QEMU会缓存翻译块TB，相同上下文再次执行代码时可以复用已生成机器码，因此trans_ecall/trans_sret不一定每次触发，而对应的运行时helper仍可能执行。若翻译断点不触发，先看运行时断点是否命中、核对PC与实际源码，再以**全新QEMU进程、精确指令地址断点**重做。本脚本每次启动新QEMU，并在选定指令前设置宿主断点；成功日志中两种翻译函数都实际命中。不要把`-d nochain`或`-singlestep`理解为清空全部TB缓存，也不要在不了解锁和线程状态时从宿主GDB随意调用tb_flush。

Lab2中的访存调试也涉及TCG：取指时需要找到客户机PC对应的物理代码页；访存指令翻译后，执行生成代码中的软件TLB快速路径，未命中时进入慢路径、tlb_fill和get_physical_address进行页表遍历。TLB命中时很多工作在生成代码中完成，不能要求每次访存都进入同一个C函数。**TB缓存保存翻译后的宿主代码，软件TLB缓存地址翻译和访问相关信息，二者不是同一个缓存。** 本轮没有重新运行Lab2页表遍历或宣称取得新的Lab2截图；比较依据来自已完成Lab2的源码路径和本轮同源QEMU代码。

## 六、用户二进制何时进内存，何时有用户地址空间

1. **构建用户ELF。** Makefile使用`tools/user.ld`把用户代码静态链接，起始位置为0x800020，入口为_start，生成`obj/__user_hello.out`等完整ELF。用户_start调用umain，umain调用main并在返回后调用exit。
2. **把ELF文件作为数据嵌入内核。** 内核链接命令使用`--format=binary $(USER_BINS) --format=default`，所以内核中含完整用户ELF字节，而不是把用户.text调试信息合并成内核函数。链接器产生`_binary_obj___user_hello_out_start/_size`，KERNEL_EXECVE宏引用它们。`tools/kernel.ld`将内核链接到0xffffffffc0200000；启动镜像加载到物理0x80200000并建立内核映射。此时用户ELF字节确实已随镜像存在于RAM，**但还不是该进程的用户虚拟地址映射**。
3. **运行时创建用户地址空间。** 正式init_main创建user_main内核线程；user_main调用kernel_execve，再进入真实do_execve/load_icode。do_execve先复制并检查输入ELF，load_icode创建mm和根页表，继承内核映射；对每个PT_LOAD建立VMA、分配物理页、建立用户PTE，复制p_filesz数据并清零BSS。用户栈VMA在USTACKTOP以下，实际预分配可用栈页，最低页作为guard。
4. **发布并第一次进入U态。** load_icode设置mm共享计数和current的mm/pgdir，写satp并刷新TLB、执行fence.i；将tf.sp设为USTACKTOP=0x80000000、tf.epc设为ELF入口，并构造SPP=0的状态。kernel_execve经正式forkrets/__trapret/sret首次进入U态。调试时sp=0x7fffffe0是用户函数已建立栈帧后的值，不是装载器把栈顶设错。

常见操作系统从文件系统按需装载时，可以先建立文件映射与VMA，等缺页时再从文件或页缓存取入页面；本Lab5从嵌入内核的ELF内存缓冲立即分配并复制用户页和栈，不实现文件系统按需装载或用户缺页置换。COW尚未实现，也不影响本次普通getpid链路演示。

GDB的`file bin/kernel`和`add-symbol-file obj/__user_hello.out`只加载宿主端调试符号，不替内核创建用户页表、不把程序装入客户机。不能用GDB的load写入来制造装载现场。本轮没有使用load或修改客户机数据。

## 七、实际遇到的问题及AI协作素材

失败日志按真实发生顺序保留，没有把失败截图当成最终演示：

| 目录 | 真实情况与调整 |
| --- | --- |
| `failed-first-attempt/` | ecall的si一路走完处理后返回U；后续内核断点落在下一次putc，导致指定getpid返回条件不满足。还观察到U态客户机读部分内核内存/CSR失败 |
| `failed-second-attempt/` | __alltraps断点在启动前就设置，先截住hello前面的putc，选错调用 |
| `failed-third-attempt/` | 将__alltraps后置仍未形成完整目标流程，宿主等待运行时目标断点超时；根因未充分证明，不武断归因于TLB或时钟 |
| `failed-fourth-attempt/` | 已走完所选getpid的两种翻译和运行时helper，但sret的si没有停在预期用户后继，反而撞到下一次syscall断点 |
| `successful-first-run/` | 以真实C分发断点和用户返回目标硬件断点锁定同一调用，11图完整成功 |
| 最终本轮根目录 | 增补委托分支和sret检查，12图完整成功，随后hello正常退出并由init回收 |

以上调整仅涉及调试脚本和断点，未修改生产函数、用户数据或原测试。宿主GDB偶尔显示缺少发行版libc的ppoll.c源码，发生在Ctrl+C打断主线程时；QEMU目标函数的本地源码行已成功匹配，二者不能混称“QEMU源码不匹配”。

本轮已获授权的AI协作素材包括：本次实际提示词、公开进度与最终回答；版本匹配核对、真实断点停止位置的诊断、可复现脚本及其失败修订。实际对话按当前记录约定归档至prompt.md，不补写未发生的问题，不虚构助教反馈或模型版本。上表是基于日志的过程总结，不冒充新的历史对话。

## 八、答辩简答与交付边界

**为什么要两个GDB？** 客户机GDB通过QEMU的调试stub观察ucore和用户程序的RV64状态；宿主GDB直接调试执行QEMU的宿主C程序，观察模拟硬件如何翻译指令、产生异常和改动模拟CPU状态。

**ecall是否先去M态？** 不一定。本次medeleg第8位为1，原priv=U，直接走QEMU的S态异常入口分支；内核调用OpenSBI的S态ecall则是另一类原因和委托路径，不能与用户系统调用混淆。

**sepc为什么会变？** 异常进入时保存故障ecall地址0x800094，ucore的exception_handler将帧epc推进4字节，恢复时写回sepc=0x800098，sret按它返回，避免反复调用。

**sret恢复了所有寄存器吗？** GPR和用户sp由RESTORE_ALL从帧恢复，sret处理控制转移和状态；本次C分发写入的a0=2因此能够带回用户态。

**为什么helper结束了PC却还是sret？** helper返回目标地址，之后由TCG调用者把返回值存到模拟CPU的PC；最终用户目标断点和再次读取宿主env才证明PC已更新。

**为什么断不到trans_ecall？** 它是翻译时入口，可能命中了已缓存TB；要区分未翻译和未执行，检查运行时helper，再用新进程和准确指令断点复现。

**这次能否算正式用户演示？** 是在明确注明QEMU4.1.1及其兼容性局限时的正式hello演示，使用实际全部后端；不是独立测试镜像。本次双重 GDB 本身不能证明 8.2.2 启动通过；但页表非叶项修复后，默认 8.2.2 的正式启动、原评分 130/130 与 COW 均已另行验证通过。

本轮双重 GDB 未改生产源码、未改默认模拟器设置；原非叶 U 断言的修复是在此后的集成阶段单独完成。没有自动 commit/push。报告使用时应保留上述环境标签和限制，不能只保留成功截图而删去版本条件。
