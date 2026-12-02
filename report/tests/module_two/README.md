# 肖子昂（2412181）模块二独立检查

从 os2026-lab5 根目录运行：

```bash
python3 report/tests/module_two/run.py
# 可选：用已有 Zig/LLVM 生成实际 RV64 对象
python3 report/tests/module_two/run.py --zig /absolute/path/to/zig
```

依赖 Python 3、支持 AddressSanitizer/UndefinedBehaviorSanitizer 的 Clang。无需 QEMU；此入口是主机逻辑检查，不能代替真实内核运行。日志保存在 report/evidence/2026-11-30-module-two/run-*，latest.txt 指向最近运行。

check.c 包含实际 proc.c 的临时副本和实际 vmm.c、链接原 string.c。它验证进程字段/线程帧、ELF/BSS/权限/用户栈、每个分配点失败清理、exec 旧映像与共享引用、wait 摘链/写回/睡眠/重验/被kill，以及内核 exec 的异常返回交接。原注入器在临时生产副本中原样运行。

主机副本仅将 fence.i 改为空注释。shim/riscv.h、sync.h、pmm.h 明确替换硬件 CSR/中断/页映射；atomic.h 不实现未使用的架构原子指令；defs.h 只把框架的 offsetof 改为编译器 intrinsic，以便 UBSan 检查其余实际代码。依赖函数替身位于 check.c；user_mem_check/copy_to_user 的主机替身接受本机地址，实际 VMA 函数仍来自 vmm.c。do_fork、do_exit、schedule 和 forkrets 是参数/状态观察器，没有实现真实 fork、退出、切换或 sret。ASan/UBSan 遇到问题会立即失败。

可选 RV64 检查编译未替换任何指令/头文件的正式 proc.c；只证明该对象可生成，不代表完整内核链接。Zig 使用的 LLVM 对框架原 static_assert 可能报告 switch-bool 警告，日志原样保存。

更完整的规格、错误语义、限制和对接契约见 ../../模块二实现与验证说明.md。模块三四尚缺且页表有已知冲突时，不用生产假函数凑链接或修改原评分预期。
