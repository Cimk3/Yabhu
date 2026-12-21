# 回归测试

本目录存放 Yabhu 的扩展回归测试，运行时会在 `data/` 下生成隔离的临时数据目录。

- `regression.cpp`：22 组内核与类型化接口回归测试
- `cli_regression.py`：CLI 输出格式、REPL、旧数据兼容升级、中文对齐与跨进程锁测试
- `gui_regression.cpp`：Qt 6 离屏界面交互回归测试
- `verify_delivery.py`：发行目录与文档 SQL 一致性检查
- `run.ps1`：本地构建与测试脚本

在项目根目录运行：

```powershell
.\tests\review\run.ps1
.\tests\review\run.ps1 -WithGui -QtRoot "<Qt6路径>" -Compiler "<g++路径>"
```

也可以直接通过 CTest 运行已构建目录的测试：

```powershell
ctest --test-dir build --output-on-failure
```
