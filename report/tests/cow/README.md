# COW检查入口

从`/home/lhl/os2026-lab5`执行，优先激活`os2026`。

```bash
python3 report/tests/cow/run.py
python3 report/tests/cow/real_user.py
python3 report/tests/cow/full_grade.py
```

- `run.py`：链接真实proc/pmm/vmm/SLOB/Best-Fit，O0/O2核验17个分配失败点、事务回滚、引用与页权限、单引用免分配、跨页写准备失败、do_wait拒绝且保留僵尸、CLONE_VM与私有fork。`check.c`用独立启动及受控分配失败支架；没有执行真实用户指令，不证明正式启动。
- `real_user.py`：复制当前生产工程，构建`cowtest`并用默认 QEMU 8.2.2 运行真实用户程序，无后端替身；`LAB5_QEMU` 可显式选择其他已安装模拟器。实际断言检查用户写隔离、AMO、内核wait写回、只读和非法写拒绝，要求完成init资源回收。
- `full_grade.py`：复制当前工程，用默认 QEMU 执行原`make grade`。SH包装仅在原脚本返回后复制证据，保留退出码、原注入器、分值与判据，归档13个用例日志。

三者使用自己创建的证据子目录。正式grade占用端口1234，脚本在开始前检查端口；测试只清理本次创建的进程。原必做`user/divzero.c`的计算曾适配为实际DIVW，原评分仍要求输出-1，详见[设计与验证说明](../../COW挑战实现与验证说明.md)。

普通复制对照为`python3 report/tests/module_three/run.py`，只在该独立镜像编译时定义`LAB5_COW=0`，不改原断言，不与COW运行混用。各程序结果应按镜像和QEMU版本解释。非叶项已改为合法 U=0，自检同步核验两级非叶编码；默认 QEMU 8.2.2 已正式启动并得到 130/130。一次原评分出现 exit 的逐字符交错导致 123/130，失败与成功日志均保留在本次审查索引中。

原始日志、编译命令、匹配ELF、源码副本与summary保存在`report/evidence/2026-12-04-cow/increment-2412351/`。当前已验证结果和未覆盖事项见上面的设计说明。
