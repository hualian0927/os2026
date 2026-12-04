# uCore Lab5：用户程序

源码为 `code/`，完整实验报告为 [report/report.md](report/report.md)，格式依据课程的《实验报告模板.md》。

四个必做模块、双向 Trap、COW 及状态转换、Dirty COW 机制对照与受控验证、预加载思考题和双重 GDB 记录均已整理。默认 QEMU 8.2.2 下正式 hello/COW/用户 exec 可运行，实时原评分为 **130/130**。另一次评分因 exit 父子输出按字符交错得到 123/130，该非确定性输出风险和失败证据均在报告保留，不能保证每次重复评分都满分。双重 GDB 的 12 张图来自匹配 QEMU 4.1.1 与对应历史 ELF，未冒充当前 8.2.2 现场。

```bash
conda activate os2026
make -C code -j2
make -C code qemu
python3 report/tests/cow/full_grade.py
python3 report/tests/cow/real_user.py
python3 report/tests/dirty_cow/run.py
```

更多独立检查、截图和原始失败见 [本次核验索引](report/evidence/2026-12-04-review/summary.json)。早期阶段说明保留为历史记录，以当前主报告为准；主机 shim 检查与完整内核运行的边界分别标注。代码格式配置在 `code/.clang-format`，格式化没有改变 C 词法记号，学号注释与历史贡献保留。

同一版源码和报告已同步至 `/home/lhl/os2026/lab5/lab5_new` 与 `/home/lhl/os2026/lab5/report`，目录差异核验见审查记录。推送前再次核验当前源码得到 130/130、退出码 0；按用户要求在 lab5 分支正常提交并推送。核验见 [推送前记录](report/evidence/2026-12-04-publish/summary.json)，实际提交版本以 Git 记录为准。
