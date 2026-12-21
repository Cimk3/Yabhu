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
YABHU002 Snapshot → Optional YENC0001 (AES-256-GCM) → Paged catalog.ydb + wal.log
```

## 2. 字段类型

支持 10 种类型：`BIGINT`、`DOUBLE`、`DECIMAL(p, s)`（1..18 位定点数，64 位整数缩放存储）、`VARCHAR(n)`、`TEXT`、`BOOLEAN`、`DATE`（自 1970-01-01 起的天数）、`DATETIME`（自 1970-01-01 00:00:00 起的秒数）、`BLOB`、`JSON`（写入时执行 RFC 8259 语法校验）。

## 3. 存储格式与加密

- **页式快照**：8 KiB 页（64 字节页头 + 8128 字节负载 + FNV-1a 校验），写入魔数 `YDBP`，读取兼容 `YDBP` 与历史 `MDBP`。
- **快照内容**：写入魔数 `YABHU002`，兼容读取 `YABHU001`、`MINIDB02` 与 `MINIDB01`。
- **加密信封（`YENC0001`）**：
  - `Plain`：不封装，直接明文存储。
  - `Hardcoded`：使用内置密钥（默认常量或编译宏 `YABHU_HARDCODED_KEY`）+ 每写随机 16 字节 Salt 派生 256 位密钥，AES-256-GCM 加密。
  - `Password`：用户口令 + 随机 16 字节 Salt 经 PBKDF2-HMAC-SHA256（100,000 次迭代）派生 256 位密钥，随机 12 字节 Nonce，AES-256-GCM 加密，44 字节信封头作为 AAD 参与认证。
  - 加密同时作用于 `catalog.ydb` 和 `wal.log` 负载；口令错误或篡改任意字节均会触发 GCM 认证失败。
- **目录锁**：跨进程系统文件锁 `.yabhu.lock`。

## 4. 明确边界

表和索引主要驻留内存，持久化采用全库快照 + after-image WAL（快照上限 1 GiB）。暂未实现多用户网络协议、MVCC、子查询、视图、触发器、存储过程与复合主键/索引。
