# Yabhu

Yabhu 是一个用 C++17 写的小型关系型数据库，自带命令行客户端（`yabhu_cli`）和基于 Qt 6 Widgets 的桌面界面（`yabhu_gui`）。两边共用同一套内核库 `yabhu_core`，没有包装 SQLite 或 PostgreSQL。

## 目前支持的功能

SQL 与数据模型：

- 类型：`INT` / `INTEGER` / `BIGINT`（64 位有符号整数）、`DOUBLE` / `REAL` / `FLOAT`、`VARCHAR(n)` / `TEXT`（按 UTF-8 字节算长度）、`BOOLEAN` / `BOOL`、`NULL`
- 约束与列属性：`PRIMARY KEY`、`NOT NULL`、`UNIQUE`、`FOREIGN KEY ... REFERENCES`、`DEFAULT`、`AUTO_INCREMENT`
- DDL：`CREATE/DROP DATABASE`、`CREATE/DROP TABLE`、`CREATE/DROP [UNIQUE] INDEX`（支持 `IF [NOT] EXISTS`）、`ALTER TABLE`（增删改字段、改列名、改表名、改类型和默认值）、`TRUNCATE TABLE`、`DESCRIBE`、`SHOW DATABASES/TABLES/INDEXES/CREATE TABLE`
- DML 与查询：多行 `INSERT`、`UPDATE`、`DELETE`、`SELECT [DISTINCT]`（支持不带 `FROM` 的表达式计算和 `t.*`）、三值逻辑、`LIKE` / `IN` / `BETWEEN` / `IS [NOT] NULL` / `%` 取模、`INNER` / `LEFT` / `RIGHT` / `CROSS JOIN`、`GROUP BY`、`HAVING`、`COUNT/SUM/AVG/MIN/MAX`、`ORDER BY`、`LIMIT/OFFSET`

存储与事务：

- 递归下降 SQL 解析器，带语法位置报错和执行前绑定检查
- 内存表堆 + B+Tree 索引
- 8 KiB 页式快照（`catalog.ydb`，带 FNV-1a 校验）+ after-image WAL（`wal.log`）
- 自动提交与显式事务（`BEGIN` / `COMMIT` / `ROLLBACK`），单条语句失败只回滚该语句
- 跨进程目录文件锁（`.yabhu.lock`），防止多个进程同时写同一个数据目录

命令行与桌面端：

- `yabhu_cli`：支持交互模式、`-e` 单条/多条执行、`-f` 执行 SQL 文件，输出格式可选 `table`、`csv`、`json`
- `yabhu_gui`：浅色/深色主题，建库、建表、修改已有表结构（加减列、改类型/长度/默认值/自增/约束、重命名）、记录增删改、多条件和模糊筛选、排序分页、`Ctrl+C` 复制行、CSV 导入、本页/整表 CSV 导出（带 UTF-8 BOM）、索引管理、事务按钮以及 SQL 编辑器（支持读写 `.sql` 文件）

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

Windows 下如果需要独立运行 GUI，构建后用 Qt 自带的 `windeployqt` 把运行库部署到可执行文件同目录即可。

## 基本用法

执行自带示例脚本：

```powershell
.\build\yabhu_cli.exe --data .\data --file .\examples\demo.sql
```

进入交互模式或直接查一条：

```powershell
.\build\yabhu_cli.exe --data .\data --database demo
.\build\yabhu_cli.exe --data .\data --database demo --format json -e "SELECT * FROM employees;"
```

交互模式元命令：`.help`、`.databases`、`.use DB`、`.tables`、`.schema TABLE`、`.ddl TABLE`、`.indexes TABLE`、`.timer on|off`、`.exit`。

启动桌面端：

```powershell
.\build-release\yabhu_gui.exe --data .\data
```

## 目录结构

```text
CMakeLists.txt        构建与测试配置
include/yabhu/        公共头文件（Engine、Session、QueryResult 等）
src/                  存储、持久化、SQL 解析与执行器
apps/cli/             命令行客户端
apps/gui/             Qt 6 桌面界面
examples/             示例 SQL 脚本
tests/                单元测试、集成测试与 CLI/GUI 回归测试
docs/                 设计说明与使用文档
```

## 文档

- [设计说明](docs/design.md)
- [使用手册（CLI 与 SQL）](docs/user-guide.md)
- [图形界面操作说明](docs/graphical-guide.md)
- [测试说明](docs/testing.md)
- [更新记录](CHANGELOG.md)

## 数据格式与旧版兼容

数据写入格式为 `YABHU001`（`catalog.ydb`、`YDBP` 页头、`YWAL0001` 日志头）。程序兼容读取早期 MiniDB 的 `MINIDB01` / `MINIDB02` 数据目录（`catalog.mdb`、`MDBP`、`MWAL0001`），首次写入后会转为新格式，升级前建议先备份原目录。

## 当前限制

这个项目偏学习和单机工具定位，表数据和索引主要放在内存里，提交时会写全库快照（上限 1 GiB）。目前不支持网络服务、多用户并发/MVCC、子查询、视图、触发器、存储过程，也不支持复合主键和复合索引。
