# Lab5 模块四独立验证

在工作树根目录执行：

```bash
conda activate os2026
cd /home/lhl/os2026-lab5
python3 report/tests/module_four/run.py
python3 report/tests/module_three/run.py
```

`run.py`在独立目录构建RV64镜像，分别运行`-O0/-O2`生命周期检查，以及idle/init退出保护的两个隔离panic检查；每个QEMU均有超时，只停止自己创建的进程。原始命令、编译输出和串口日志保存在`report/evidence/2026-12-04-module-four/checks-*`，入口索引是该目录的`latest.txt`。

被测对象是正式`proc.c`中的创建、退出、kill、yield和模块二的`do_wait`，以及正式`pmm.c/vmm.c/kmalloc.c/default_pmm.c/sched.c`和线程切换、Trap汇编。原`tools/test_lab5.c`不修改，实际调用其中Process Create和Process Control两组检查。

测试先执行真实`proc_init()`，再把独立镜像的init线程工作函数换成测试入口，使用真实`kernel_thread/do_fork/forkret/forkrets/sret/schedule/proc_run/switch_to`运行各个内核线程。线程返回后进入真实`do_exit`，父线程真实阻塞于`do_wait`再被唤醒。没有do_exit/do_wait/do_fork的替身，没有用手工标记僵尸代替退出。

`--wrap=schedule`只观察并转调真实调度器；`kmalloc/kfree`包装只记录真实堆分配；物理管理器free回调观察后转调真实Best-Fit释放算法。观察点检查退出时还在自身内核栈上、根表已切到boot、PCB/栈留待另一线程wait时回收，并检查最终空闲页、堆对象、进程数与链表恢复。

共享mm场景通过真实`CLONE_VM`创建子线程。测试驱动在创建前给init挂载受控mm，在运行子线程前撤掉init自身引用；子线程在S态执行，真实使用对应根表的内核映射，数据页内容通过内核直接映射检查。测试不声称完成了用户虚拟地址真实读写。

独立测试采用真实启动汇编、真实DTB解析和原物理内存初始化，但不调用包含已知硬件冲突的完整`pmm_init()`启动自测。测试Trap入口只在意外Trap时panic，异步来源`sie=0`，SIE检查不代表真实设备中断覆盖。未执行正式`init_main`装载用户程序、真实用户系统调用退出或完整grade。

正式镜像故障可复核：

```bash
cd /home/lhl/os2026-lab5/code
make
cd ..
python3 report/tests/module_four/observe_formal.py
```

该GDB脚本不修改寄存器、内存或正式实现，在实际`strcpy`存储指令和当前正式镜像的异常入口观察CSR。它使用本轮`current-round.txt`指定的证据目录；脚本针对当前源文件617行及实测`stvec=0x80200000`。工程更新后应重新核对源码位置、符号和stvec，不能机械沿用故障断点。
