# Lab5模块一独立检查

这些检查链接实际模块一代码，不是完整Lab5、正式进程运行或官方评分结果。正式源码没有加入任何测试后端。

在仓库根目录执行：

```bash
conda activate os2026
python3 report/tests/module_one/run.py
python3 report/tests/module_one/run.py --timer-only
```

脚本复用`os2026`工具路径，常规检查分别使用`-O0`和`-O2`、8秒运行超时；`--timer-only`使用`-O2`和2秒超时。仅终止自己创建的进程。日志、命令、独立ELF和镜像保存在`report/evidence/2026-11-23-module-one/run-*/`，最近一次目录见该证据目录的`latest.txt`。

## 被测实现与观测

| 镜像 | 实际被测内容 | 观察方式 |
|---|---|---|
| interface | 实际syscall.c、trap.c、trapentry.S、vmm.c中的user_mem_check/find_vma；原tools/test_lab5.c中的test_lab5_syscall不改动 | 原断言；非法编号不触发后端；参数逐项比对；有符号返回；原current->tf恢复；后端修改EPC/SP/s2/status保留 |
| user | 实际user/libs/syscall.c、正式trapentry/trap/exception_handler/syscall、真实页分配器与用户检查/复制函数 | 在真实U态连续16轮调用8个现有公开用户封装，检查正负返回、内核实际收到的参数、用户栈哨兵、真实4字节copy_to_user，以及返回U态继续执行和最后按修改后的帧返回S态 |

interface还检查32项分发表的空洞和完整64位编号、五个64位参数槽、整数范围；NULL等待地址、4字节边界、只读VMA、跨空洞、栈保护页、内核地址、mm为空和范围溢出的拒绝。五参数检查只在该测试镜像内暂时替换一个静态分发表项为观察函数，之后恢复；不修改生产文件。

2026-11-23阶段审查补充：user镜像在16轮公开封装之前，还从真实U态执行原始ecall，检查getpid、编号0/空项5/边界32/64位大编号/负编号，以及内核指针、只读代码地址、未覆盖VMA、4字节越界、地址溢出、过宽PID和无效exec输入的拒绝。直接比较完整64位负返回，检查符号扩展。这些拒绝用例不得进入do_*观察函数；测试专属user_raw.S仅发起ecall并ret，不实现被测Trap或分发逻辑。

`--timer-only`使用同一个真实U态程序，在最后一次受控exit探针中启用实际clock_init的主管时钟源，再返回U态自旋。必须由真实硬件时钟中断进入正式trapentry/interrupt_handler/trap，设置need_resched并到达schedule观察函数，后者只记录通知并选择返回S态测试入口，不实现进程切换。修复前run-1vgg8sxw已经发生100次tick但超时，修复后run-qh0n7lno在tick 1通过，差异只在生产时钟分支的重新调度通知。这不等于原spin父子进程测试通过。

## 支架和覆盖边界

- interface使用软件构造的Trap帧和测试VMA，调用真正的trap/exception_handler；其低地址缓冲区未建立硬件映射，只检查验证与转发，不执行这些指针的复制。
- user使用实际内存初始化与分配器、真实DTB，并用测试专属的合法Sv39页表装入独立用户探针二进制。这不是同伴的ELF装载器，也不验证生产get_pte的非叶权限问题。
- user的入口脚手架复用`tests/foundation/user.S`，该文件未修改。用户探针和实际用户库独立编译链接，编译使用`rv64gc`、禁用小数据和链接松弛，以便使用明确的测试入口和无需重定位的原始镜像。2026-12-04生产Makefile也已显式采用RV64GC/LP64D，测试仍保留自身独立构建参数。
- 所有do_*都是仅在独立镜像内存在的调用探针：观察输入并返回指定测试结果；wait探针只测试真实copy_to_user，未实现等待、父子关系或资源回收。最后一次exit探针主动修改本次有效帧，检验正式返回链采用修改后的PC、SP和特权级，未实现退出业务。
- interface的print_pgdir仍是调用观察函数；2026-12-04补齐真实打印后，user镜像已删除同名替身，实际调用生产print_pgdir，脚本核对16次输出。打印的页表解码、保护和内容不变性另由foundation_finish测试覆盖。完整内核仍缺模块三四，生产非叶权限冲突另行保留。
- 原评分测试仅运行其中Syscall检查；Process Create、Process Control和完整grade没有据此通过。真实fork/exec/wait/exit/kill、调度、恶意访存异常、COW和SMP不在本次通过范围。
- user没有用户sys_exec封装，exec通过interface测试验证参数、失败码及帧修改；不能称为真实用户exec成功。

脚本在运行前后比较生产文件哈希；已有评分测试、Trap帧布局、SAVE_ALL和生产汇编均保持不变。原始用户封装及其反汇编对比另存于同级证据目录，未用修正后的测试结果反推旧版本一定崩溃。
