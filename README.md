# Yabhu

Yabhu 是一个用 C++17 写的小型关系型数据库，自带命令行客户端（`yabhu_cli`）和基于 Qt 6 Widgets 的桌面界面（`yabhu_gui`）。两边共用同一套内核库 `yabhu_core`，没有包装 SQLite 或 PostgreSQL。

## 目前支持的功能

字段类型（10 种）：

- 数值：`INT` / `INTEGER` / `BIGINT` / `SMALLINT` / `TINYINT`（64 位有符号整数）、`DOUBLE` / `REAL` / `FLOAT`、`DECIMAL(p, s)` / `NUMERIC(p, s)`（1..18 位高精度定点数）
- 文本：`VARCHAR(n)` / `CHAR(n)`（按 UTF-8 字节计长）、`TEXT`（长文本，最大 16 MiB）
- 布尔与时间：`BOOLEAN` / `BOOL`、`DATE`（`YYYY-MM-DD`）、`DATETIME` / `TIMESTAMP`（`YYYY-MM-DD HH:MM:SS`）
- 二进制与文档：`BLOB` / `BINARY` / `VARBINARY`（`X'...'` 十六进制字面量）、`JSON`（写入时校验语法）

SQL 与约束：

- 约束与列属性：`PRIMARY KEY`、`NOT NULL`、`UNIQUE`、`FOREIGN KEY ... REFERENCES`、`DEFAULT`、`AUTO_INCREMENT`
- DDL：`CREATE/DROP DATABASE`、`CREATE/DROP TABLE`、`CREATE/DROP [UNIQUE] INDEX`（支持 `IF [NOT] EXISTS`）、`ALTER TABLE`（增删改字段、改列名、改表名、改类型和默认值）、`TRUNCATE TABLE`、`DESCRIBE`、`SHOW DATABASES/TABLES/INDEXES/CREATE TABLE`
- DML 与查询：多行 `INSERT`、`UPDATE`、`DELETE`、`SELECT [DISTINCT]`（支持不带 `FROM` 的表达式计算和 `t.*`）、三值逻辑、`LIKE` / `IN` / `BETWEEN` / `IS [NOT] NULL` / `%` 取模、`INNER` / `LEFT` / `RIGHT` / `CROSS JOIN`、`GROUP BY`、`HAVING`、`COUNT/SUM/AVG/MIN/MAX`、`ORDER BY`、`LIMIT/OFFSET`

存储、事务与加密：

- 内存表堆 + B+Tree 索引，8 KiB 页式快照（`catalog.ydb`）+ after-image WAL（`wal.log`）
- 自动提交与显式事务（`BEGIN` / `COMMIT` / `ROLLBACK`），跨进程目录文件锁（`.yabhu.lock`）
- 三种存储加密方式（支持在线互相转换）：
  - 明文模式（默认，兼容早期数据）
  - 硬编码内置密钥模式（AES-256-GCM，支持通过编译选项 `-DYABHU_HARDCODED_KEY=...` 自定义内置密钥）
  - 口令加密模式（PBKDF2-HMAC-SHA256 100,000 次迭代 + 随机 Salt/Nonce + AES-256-GCM 认证加密，同时覆盖快照与 WAL）

命令行与桌面端：

- `yabhu_cli`：交互模式、`-e` 执行、`-f` 执行文件，输出 `table` / `csv` / `json`，支持 `--encrypt` / `--key` / `--key-env` / `--rekey`
- `yabhu_gui`：浅色/深色主题，建库、建表、修改已有表结构、记录增删改、多条件和模糊筛选、排序分页、`Ctrl+C` 复制行、CSV 导入、本页/整表 CSV 导出（带 UTF-8 BOM）、索引管理、加密模式切换/重加密、事务按钮以及 SQL 编辑器

## 编译

环境要求：CMake 3.22+、Ninja、支持 C++17 的编译器。如果要编译桌面端，另外需要 Qt 6 Widgets。

只编译内核、CLI 和测试：

```powershell
cmake -S . -B build -G Ninja -DYABHU_BUILD_GUI=OFF
cmake --build build --parallel 4
ctest --test-dir build --output-on-failure
```

带 Qt 6 GUI 编译（将路径换成你本机的 Qt 6 和配套编译器目录）：

```powershell
cmake -S . -B build-release -G Ninja `
  -DCMAKE_BUILD_TYPE=Release `
  -DCMAKE_CXX_COMPILER="<MinGW或编译器路径>/g++.exe" `
  -DCMAKE_PREFIX_PATH="<Qt6安装路径>"
cmake --build build-release --parallel 4
ctest --test-dir build-release --output-on-failure
```

如果需要覆盖硬编码模式的内置密钥，可在 CMake 配置时追加 `-DYABHU_HARDCODED_KEY="your-key"`。Windows 下构建后可用 Qt 自带的 `windeployqt` 将运行库部署到可执行文件同目录。

## 基本用法

明文模式执行示例：

```powershell
.\build\yabhu_cli.exe --data .\data --file .\examples\demo.sql
.\build\yabhu_cli.exe --data .\data --database demo --format json -e "SELECT * FROM employees;"
```

口令加密与硬编码密钥模式：

```powershell
# 使用口令加密创建或打开（也可以用 --key-env 从环境变量读取口令）
.\build\yabhu_cli.exe --data .\data-enc --encrypt password --key "your-pass" -e "CREATE DATABASE vault;"

# 使用硬编码内置密钥
.\build\yabhu_cli.exe --data .\data-hc --encrypt hardcoded -e "CREATE DATABASE app;"

# 将已有数据库转换加密方式（例如明文转口令加密）
.\build\yabhu_cli.exe --data .\data --database demo --rekey password --new-key "your-pass"
```

交互模式元命令：`.help`、`.databases`、`.use DB`、`.tables`、`.schema TABLE`、`.ddl TABLE`、`.indexes TABLE`、`.rekey plain|hardcoded|password [KEY]`、`.timer on|off`、`.exit`。

启动桌面端：

```powershell
.\build-release\yabhu_gui.exe --data .\data
```

## 目录结构

```text
CMakeLists.txt        构建与测试配置
include/yabhu/        公共头文件（Engine、Session、EncryptionConfig 等）
src/                  加密模块、存储、持久化、SQL 解析与执行器
apps/cli/             命令行客户端
apps/gui/             Qt 6 桌面界面
examples/             示例 SQL 脚本
tests/                单元测试（含 NIST/RFC 加密向量）、集成测试与 CLI/GUI 回归测试
docs/                 设计说明与使用文档
```

## 文档

- [设计说明](docs/design.md)
- [使用手册（CLI 与 SQL）](docs/user-guide.md)
- [图形界面操作说明](docs/graphical-guide.md)
- [测试说明](docs/testing.md)
- [更新记录](CHANGELOG.md)

## 数据格式与旧版兼容

当前写入格式为 `YABHU002`（开启加密时整体封装在 `YENC0001` AES-256-GCM 信封中）。兼容读取早期 `YABHU001` 和 MiniDB 的 `MINIDB01` / `MINIDB02` 数据目录（`catalog.mdb`、`MDBP`、`MWAL0001`），首次写入后会转为新格式，升级前建议先备份原目录。

## 当前限制

这个项目偏学习和单机工具定位，表数据和索引主要放在内存里，提交时会写全库快照（上限 1 GiB）。目前不支持网络服务、多用户并发/MVCC、子查询、视图、触发器、存储过程，也不支持复合主键和复合索引。硬编码密钥模式仅适合离线/演示或基础混淆场景，存放敏感数据请使用口令加密模式。

## 开源协议

本项目基于 [GNU General Public License v3.0 (GPL-3.0)](LICENSE) 开源。
