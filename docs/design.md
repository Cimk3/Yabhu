# Yabhu 设计文档

## 1. 架构

Yabhu 公共内核为 `yabhu_core`（命名空间 `yabhu`，头文件 `include/yabhu/yabhu.hpp`），命令行 `yabhu_cli` 与 Qt 6 桌面端 `yabhu_gui` 均通过 `Engine`、`Session` 与 `QueryResult` 访问数据库。

```text
yabhu_cli / yabhu_gui
    │ Engine + Session + QueryResult
    ▼
SQL Lexer → Recursive-descent Parser → AST
    ▼
Name binding / expression evaluation / ALTER TABLE & constraint validation
    ▼
Relation operators: scan, join (INNER/LEFT/RIGHT/CROSS), filter, project, aggregate, distinct, sort, limit
    ▼
TableHeap + B+Tree indexes
    ▼
Paged snapshot file (catalog.ydb) + WAL (wal.log) + DiskManager
```

## 2. 数据格式与兼容

- **页式快照**：8 KiB 页（64 字节页头 + 8128 字节负载 + FNV-1a 校验），写入魔数 `YDBP`，读取兼容 `YDBP` 与历史 `MDBP`。
- **快照内容**：写入魔数 `YABHU001`，保存数据库名、表、`next_rid`、`next_auto_inc`、列定义（含 `auto_increment` 与 `default_value`）、行数据与索引（含 `constraint_owned`）。读取兼容 `MINIDB01` 与 `MINIDB02`。
- **WAL**：写入魔数 `YWAL0001`，读取兼容 `YWAL0001` 与 `MWAL0001`。提交先落盘 WAL，再原子写入 `catalog.ydb` 并压缩 WAL，随后清理旧 `catalog.mdb`。
- **目录锁**：跨进程系统文件锁 `.yabhu.lock`。

## 3. 表结构修改（ALTER TABLE）与约束

SQL `ALTER TABLE` 与 GUI `Session::alter_table` 共用 `apply_table_alter` 原子路径：
1. 变更前序列化全库 before-image；
2. 校验表名/列名合法性、转换已有行数据、填充新增列的默认值或自增序列、保留有效用户索引并重建主键/唯一约束索引、同步更新所有表的外键引用目标；
3. 执行全库约束校验与索引重建，任一步骤失败均完整回滚。

## 4. 明确边界

Yabhu 定位为轻量单机关系型 DBMS，表和索引主要驻留内存，持久化采用全库快照 + after-image WAL（快照上限 1 GiB）。暂未实现多用户网络协议、MVCC、子查询、视图、触发器、存储过程与复合主键/索引。
