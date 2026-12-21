# Yabhu 使用文档

适用于 Yabhu 1.0.0 中文图形化桌面端、命令行 CLI 和 SQL 工作台。无需输入 SQL 的图形化教程见 [图形化操作手册](graphical-guide.md)。

## 1. 启动程序

源码构建目录中的程序位于 `build-release/yabhu_cli.exe`、`build-release/yabhu_gui.exe`。独立发行目录位于 `dist/Yabhu/`，可直接运行 `run-cli.cmd` 或 `run-gui.cmd`。

```powershell
.\build-release\yabhu_cli.exe --help
.\build-release\yabhu_cli.exe --data .\data-first-run --file .\examples\demo.sql
.\build-release\yabhu_cli.exe --data .\data-first-run --database demo
```

同一数据根目录由 `.yabhu.lock` 跨进程独占锁定，请避免 GUI 与 CLI 同时打开同一目录。

## 2. CLI 参数与元命令

| 参数 | 用途 |
|---|---|
| `--data DIR` | 数据根目录 |
| `--database DB` | 启动时选择已有数据库 |
| `--execute SQL` / `-e SQL` | 执行 SQL 后退出 |
| `--file FILE` / `-f FILE` | 执行 UTF-8 SQL 文件后退出 |
| `--format table/csv/json` | 输出格式（默认 table，支持中文宽字符对齐） |
| `--encrypt plain/hardcoded/password` | 存储加密方式（默认 `plain`） |
| `--key SECRET` / `--key-env VAR` | 口令加密模式的密钥来源 |
| `--rekey plain/hardcoded/password` | 转换当前选中数据库的加密方式 |
| `--new-key SECRET` | `--rekey password` 时的新口令 |
| `--help` | 帮助 |

交互元命令：`.help`、`.databases`、`.use DB`、`.tables`、`.schema TABLE`、`.ddl TABLE`（查看建表 SQL）、`.indexes TABLE`、`.rekey plain|hardcoded|password [KEY]`、`.timer on|off`、`.exit` / `.quit`。

## 3. 完整 SQL 示例

```sql
CREATE DATABASE IF NOT EXISTS shop;
USE shop;
CREATE TABLE IF NOT EXISTS customers (
    id BIGINT PRIMARY KEY AUTO_INCREMENT,
    email VARCHAR(120) UNIQUE,
    name VARCHAR(50) NOT NULL,
    tier VARCHAR(20) DEFAULT 'standard'
);
CREATE TABLE IF NOT EXISTS orders (
    id BIGINT PRIMARY KEY AUTO_INCREMENT,
    customer_id BIGINT REFERENCES customers(id),
    amount DOUBLE DEFAULT 0,
    paid BOOLEAN DEFAULT FALSE
);
INSERT INTO customers (email, name) VALUES
    ('alice@example.com', 'Alice'),
    ('bob@example.com', 'Bob');
INSERT INTO orders (customer_id, amount, paid) VALUES
    (1, 99.5, TRUE),
    (1, 20.0, FALSE),
    (2, NULL, FALSE);

ALTER TABLE customers ADD COLUMN phone VARCHAR(30) DEFAULT '';
ALTER TABLE customers RENAME COLUMN tier TO vip_level;
SHOW CREATE TABLE customers;

SELECT DISTINCT c.name, c.vip_level
FROM customers c
INNER JOIN orders o ON c.id = o.customer_id
WHERE c.name LIKE 'A%' OR o.amount BETWEEN 10 AND 100
ORDER BY c.name;

SELECT c.name, COUNT(o.id) AS order_count, SUM(o.amount) AS total
FROM customers AS c
LEFT JOIN orders AS o ON c.id = o.customer_id
GROUP BY c.name
HAVING COUNT(o.id) > 0
ORDER BY total DESC;

CREATE INDEX IF NOT EXISTS idx_orders_amount ON orders(amount);
SHOW INDEXES FROM orders;

BEGIN;
UPDATE orders SET paid = TRUE WHERE id = 2;
ROLLBACK;

BEGIN;
UPDATE customers SET name = 'Alicia' WHERE id = 1;
COMMIT;
SELECT * FROM customers WHERE id IN (1, 2) ORDER BY id;
SELECT 10 % 3 AS remainder;
```

常用结构修改语句：

```sql
ALTER TABLE orders ADD COLUMN note VARCHAR(100) DEFAULT '';
ALTER TABLE orders MODIFY COLUMN note VARCHAR(200);
ALTER TABLE orders RENAME COLUMN note TO remark;
ALTER TABLE orders DROP COLUMN remark;
ALTER TABLE orders RENAME TO customer_orders;
ALTER TABLE customer_orders RENAME TO orders;
TRUNCATE TABLE orders;
```

## 4. 类型、约束与 SQL 规则

- 数值类型：`INT`/`INTEGER`/`BIGINT`/`SMALLINT`/`TINYINT`（64 位有符号整数）、`DOUBLE`/`REAL`/`FLOAT`、`DECIMAL(p, s)`/`NUMERIC(p, s)`（精度 1..18，默认 `DECIMAL(18, 2)`，精确加减与 `SUM` 聚合）。
- 文本与布尔：`VARCHAR(n)`/`CHAR(n)`（按 UTF-8 字节计长，默认 65535）、`TEXT`（长文本，上限 16 MiB）、`BOOLEAN`/`BOOL`、`NULL`。
- 日期时间、二进制与 JSON：`DATE`（`YYYY-MM-DD`）、`DATETIME`/`TIMESTAMP`（`YYYY-MM-DD HH:MM:SS`）、`BLOB`/`BINARY`/`VARBINARY`（`X'...'` 十六进制字面量）、`JSON`（写入时校验合法 JSON 语法）。
- 约束与列属性：`NOT NULL`、`PRIMARY KEY`（单列）、`UNIQUE`、`FOREIGN KEY ... REFERENCES`、`DEFAULT <literal>`、`AUTO_INCREMENT`（单个 BIGINT 列，插入省略或 `NULL` 时自动递增）。
- 查询：`SELECT [DISTINCT]`（支持无 `FROM` 计算与 `t.*`）、`WHERE`（`= != <> < <= > >=`、`LIKE/NOT LIKE`、`IN/NOT IN`、`BETWEEN/NOT BETWEEN`、`IS [NOT] NULL`、`AND/OR/NOT`、`+ - * / %`）、`INNER/LEFT/RIGHT/CROSS JOIN`、`GROUP BY`、`HAVING`、`ORDER BY`、`LIMIT/OFFSET`。
- `ALTER TABLE` 均在原子快照保护下执行，若已有数据无法转换为目标类型或违反新约束，将自动回滚。

## 5. 数据目录与旧版兼容

```text
数据根目录/
  .yabhu.lock
  shop/
    catalog.ydb
    wal.log
```

Yabhu 向后兼容读取旧 MiniDB 的 `catalog.mdb`（`MINIDB01`/`MINIDB02`）及 `MWAL0001` 日志；首次提交写入后自动升级为 `catalog.ydb`（`YABHU001`）与 `YWAL0001`。升级前建议备份原数据目录。
