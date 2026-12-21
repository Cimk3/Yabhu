# Yabhu 测试说明

Yabhu 的自动化测试由 CTest 统一驱动，包含以下 4 项：

| CTest 项目 | 覆盖范围 |
|---|---|
| `yabhu_tests` | 单元与集成测试（B+Tree、TableHeap RID 同步、页存储、BufferPool、端到端 CRUD/事务/WAL、`ALTER TABLE`/`DEFAULT`/`AUTO_INCREMENT`/SQL 扩展） |
| `yabhu_review_tests` | 22 组核心回归（索引等价、BIGINT 精度溢出、分组绑定、NULL 排序、WAL/快照故障注入与恢复、并发隔离、`ALTER TABLE` 与外键联动、`DEFAULT/AUTO_INCREMENT`、`LIKE/IN/BETWEEN/DISTINCT/RIGHT JOIN`、模糊筛选与批量导入导出） |
| `yabhu_cli_review` | 9 组 CLI 回归（JSON 类型、REPL 恢复、分句、历史 MiniDB 兼容升级到 Yabhu、中文路径与表格宽字符对齐、`ALTER TABLE`/`SHOW CREATE TABLE`、跨进程锁、退出码） |
| `yabhu_gui_review` | Qt 6 离屏完整交互回归（建库建表、外键、表单增删改、AND 与中文模糊筛选、可视化修改表结构与排序联动、CSV 导入、重命名表、索引管理、分页批量删除、事务、持久化、安全关闭） |

运行方式：

```powershell
cmake --build build-release --parallel 4
ctest --test-dir build-release --output-on-failure
```

打包一致性与文档 SQL 验证：

```powershell
python .\tests\review\verify_delivery.py
```
