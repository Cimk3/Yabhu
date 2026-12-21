# 更新说明

## v1.1.0

### 存储加密（AES-256-GCM + PBKDF2-HMAC-SHA256）
- 新增独立密码模块 `src/crypto.cpp`，实现标准 FIPS 197 AES-256-GCM 认证加密与 RFC 2898 PBKDF2-HMAC-SHA256（100,000 次迭代）密钥派生，随机数来自系统 CSPRNG（Windows `BCryptGenRandom` / POSIX `/dev/urandom`），并通过 NIST SP 800-38D 与 RFC 标准测试向量校验。
- 同时保留并支持三种模式切换：
  - `Plain`：明文存储（默认，兼容历史目录）
  - `Hardcoded`：硬编码内置密钥 + AES-256-GCM（支持编译期 `-DYABHU_HARDCODED_KEY=...` 覆盖）
  - `Password`：自定义口令 + PBKDF2-HMAC-SHA256 + AES-256-GCM（随机 16 字节 Salt 和 12 字节 Nonce，44 字节信封头纳入 GCM AAD 防篡改）
- 加密同时覆盖 `catalog.ydb` 和 `wal.log`。
- 新增 `Session::rekey`、`Engine::database_encryption`，CLI 新增 `--encrypt` / `--key` / `--key-env` / `--rekey` / `--new-key` 和 `.rekey` 元命令，GUI 新增「加密设置」弹窗支持解锁和在线转换加密方式。

### 字段类型扩充（4 种 → 10 种）
- 新增 6 种常用字段类型：
  - `DECIMAL(p, s)` / `NUMERIC(p, s)`（1..18 位定点数，支持精确加减与 `SUM` 聚合）
  - `TEXT`（独立长文本类型，最大 16 MiB）
  - `DATE`（`YYYY-MM-DD`，校验公历与闰年）
  - `DATETIME` / `TIMESTAMP`（`YYYY-MM-DD HH:MM:SS`）
  - `BLOB` / `BINARY` / `VARBINARY`（支持 `X'...'` 十六进制字面量）
  - `JSON`（写入时执行 RFC 8259 语法校验，CLI JSON 输出直接内嵌）
- 持久化格式升级为 `YABHU002`，向后兼容读取 `YABHU001` 与旧版 `MINIDB01`/`MINIDB02`。
- `ALTER TABLE`、CSV 导入导出、Qt 建表/设计表对话框、记录录入表单和筛选器均适配全部 10 种类型（日期/时间支持快捷「今天」「此刻」按钮，BLOB 支持选文件导入）。

## v1.0.0

### 改名与存储格式
- 项目正式更名为 **Yabhu**，统一调整了 CMake 目标（`yabhu_core`、`yabhu_cli`、`yabhu_gui`）、头文件（`include/yabhu/yabhu.hpp`）、C++ 命名空间（`yabhu` / `yabhu_gui`）、GUI 标题与配置项（`QSettings`）以及 CLI 提示符。
- 存储格式升级到 `YABHU001`（`catalog.ydb`、`YDBP` 页头、`YWAL0001` WAL 标识、`.yabhu.lock` 目录锁），持久化保存 `DEFAULT` 和 `AUTO_INCREMENT` 元数据。
- 保留对旧版 MiniDB 目录（`catalog.mdb`、`MINIDB01`/`MINIDB02`、`MDBP`、`MWAL0001`）的读取兼容，写入时自动转为新格式。

### 表结构修改与列属性
- 新增 `ALTER TABLE` 语句和对应的 `Session::alter_table` / `rename_table` / `truncate_table` 接口：
  - `ADD [COLUMN]`：新增列，已有行自动按 `AUTO_INCREMENT`、`DEFAULT` 或 `NULL` 填充
  - `DROP [COLUMN]`：删除列，检查外键依赖并清理关联索引
  - `RENAME COLUMN old TO new`、`RENAME TO new_table`：同步更新索引及其他表的外键引用
  - `MODIFY [COLUMN]`、`CHANGE [COLUMN]`、`ALTER [COLUMN] SET/DROP DEFAULT | SET/DROP NOT NULL | TYPE`：支持已有行类型转换，转换失败或违反约束时整条回滚
- 新增列级 `DEFAULT` 默认值和 `AUTO_INCREMENT` 自增（`BIGINT` 列，支持重启后保持计数），`INSERT` 和 `UPDATE` 支持 `DEFAULT` 关键字。

### SQL 语法补充
- 新增 `LIKE` / `NOT LIKE`（`_` 按 UTF-8 字符匹配）、`IN` / `NOT IN`（按三值逻辑处理 `NULL`）、`BETWEEN` / `NOT BETWEEN`。
- 新增 `SELECT DISTINCT`、不带 `FROM` 的 `SELECT` 表达式查询、`t.*` 限定星号、`%` 取模运算符、列别名省略 `AS`。
- 新增 `RIGHT [OUTER] JOIN` 和 `CROSS JOIN`。
- 新增 `IF NOT EXISTS` / `IF EXISTS`（库、表、索引）、`TRUNCATE [TABLE]`、`SHOW CREATE TABLE`（CLI 对应新增 `.ddl` 元命令）。
- 放宽等值索引查询条件，支持 `t.col = val` 和 `val = col` 命中 B+Tree 索引。

### 桌面端（Qt 6）补充
- 将原本只读的「查看结构」改为可编辑的「设计表（修改结构）」，支持改表名、增删改字段、调整列顺序以及配置默认值和自增。
- 筛选窗口新增「包含（模糊）」和「不包含」条件（对应内核 `FilterOp::Contains` / `NotContains`）。
- 新增「导入 CSV」（按表头匹配或按列位置原子导入）和「导出整表」；CSV 导出写入 UTF-8 BOM，解决 Windows Excel 打开中文乱码问题。
- SQL 工作台增加打开/保存 `.sql` 文件按钮，补充新关键字高亮。
- 数据表和 SQL 结果表支持 `Ctrl+C` 复制选中行；左侧对象树显示外键和自增信息，表右键菜单新增「生成 SELECT 查询」「重命名表…」「清空表数据…」。

### 问题修复
- 修复 CLI 输出表格时按 UTF-8 字节数算宽度导致中文列边框错位的问题，改为按终端显示宽度补齐。
- 修复打开的数据页在表结构变更或表重命名后，排序下拉框和已失效筛选条件不同步的问题。
- 修复 `TableHeap::insert` 和 `remove` 未同步维护 `rid_positions` 的问题。
- 补充单元、集成、CLI 和 Qt 离屏回归测试用例，覆盖上述全部新增与修复内容。
