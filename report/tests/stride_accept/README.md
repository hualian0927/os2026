# Stride 独立验收（杨昊冉 2312115）

独立于 `report/tests/stride/check.c` 的验收测试，方法是不变量检查 + 参考模型对拍。

```bash
# 在 lab6 根目录
CC=gcc python3 report/tests/stride_accept/run.py
python3 report/tests/stride_accept/ref_model.py
```

- `indep_check.c`：空队列/重复入队/idle 过滤、7 进程 400 步参考模型对拍 + 堆不变量、
  优先级 0/超大值、uint32 回绕、时间片、20000 次份额统计
- `ref_model.py`：纯 Python Stride 策略模拟（份额比例、priority.c 场景）
- 详见 `report/模块三独立验收说明.md`
