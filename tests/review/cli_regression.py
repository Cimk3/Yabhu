"""CLI checks for Yabhu. All generated data/results stay under tests/review/."""
import json
from pathlib import Path
import struct
import subprocess
import sys
import uuid

HERE = Path(__file__).resolve().parent
EXE = Path(sys.argv[1]).resolve()
DATA = HERE / 'data' / ('cli-' + uuid.uuid4().hex)
DATA.mkdir(parents=True)
RESULTS = []

def run(*args, stdin=None, data=DATA):
    result = subprocess.run([str(EXE), '--data', str(data), *args], input=stdin,
                            text=True, encoding='utf-8', capture_output=True, timeout=30)
    RESULTS.append(dict(args=args, returncode=result.returncode,
                        stdout=result.stdout, stderr=result.stderr))
    return result

def execute(sql, *args, data=DATA):
    result = run('--execute', sql, *args, data=data)
    assert result.returncode == 0, result.stderr
    return result

def legacy_snapshot():
    def string(value):
        value = value.encode()
        return struct.pack('<I', len(value)) + value
    payload = (b'MINIDB01' + string('legacy') + struct.pack('<I', 1) + string('t') +
               struct.pack('<qI', 2, 1) + string('id') + struct.pack('<BI3B', 1, 255, 1, 1, 1) +
               string('') + string('') + struct.pack('<IqI', 1, 1, 1) +
               struct.pack('<BBqd', 1, 0, 7, 0.0) + string('') + struct.pack('<B', 0) +
               struct.pack('<I', 1) + string('idx_legacy') + string('id') + struct.pack('<B', 0))
    checksum = 2166136261
    for byte in payload:
        checksum = ((checksum ^ byte) * 16777619) & 0xffffffff
    header = b'MDBP' + struct.pack('<IIII', 0, len(payload), 1, checksum)
    directory = DATA / 'legacy'
    directory.mkdir()
    (directory / 'catalog.mdb').write_bytes(header.ljust(64, b'\0') + payload + bytes(8128 - len(payload)))
    (directory / 'wal.log').write_bytes(b'')

def test_json_types():
    execute("CREATE DATABASE test; USE test; CREATE TABLE t (id INT, n DOUBLE, s VARCHAR(20), b BOOLEAN); INSERT INTO t VALUES (1, 1.25, 'hello', TRUE);")
    result = execute('SELECT id, n, s, b, NULL AS z FROM t;', '--database', 'test', '--format', 'json')
    row = json.loads(result.stdout)[0]
    assert row == dict(id=1, n=1.25, s='hello', b=True, z=None), row

def test_repl_error_recovery():
    result = run(stdin='.tables\n.databases\n.exit\n')
    assert result.returncode == 0 and 'No database selected' in result.stderr and 'test' in result.stdout

def test_repl_incomplete_suffix():
    result = run('--database', 'test', stdin='SELECT id FROM t; SELECT\nid FROM t;\n.exit\n')
    assert result.returncode == 0 and not result.stderr and result.stdout.count('1 row(s)') == 2, result

def test_comments_and_eof():
    result = run('--database', 'test', stdin="SELECT id -- ignored ;\nFROM t;\n.exit\n")
    assert result.returncode == 0 and not result.stderr and '1 row(s)' in result.stdout, result
    result = run('--database', 'test', stdin='SELECT id FROM t\n')
    assert result.returncode != 0 and 'Incomplete SQL' in result.stderr
    execute('-- only a comment;\n/* nothing to run */')
    empty = DATA / 'empty.sql'
    empty.write_text('', encoding='utf-8')
    result = run('--file', str(empty))
    assert result.returncode == 0 and not result.stdout, result

def test_legacy_minidb_read_and_upgrade_to_yabhu():
    legacy_snapshot()
    result = execute('SELECT id FROM t; SHOW INDEXES FROM t;', '--database', 'legacy', '--format', 'json')
    rows = [json.loads(line) for line in result.stdout.splitlines()]
    assert rows[0] == [dict(id=7)] and len(rows[1]) == 2, rows
    execute('INSERT INTO t VALUES (8);', '--database', 'legacy')
    assert (DATA / 'legacy/catalog.ydb').read_bytes()[:4] == b'YDBP'
    assert (DATA / 'legacy/catalog.ydb').read_bytes()[64:72] == b'YABHU002'
    result = execute('SELECT id FROM t ORDER BY id;', '--database', 'legacy', '--format', 'json')
    assert json.loads(result.stdout) == [dict(id=7), dict(id=8)]

def test_unicode_directory_and_table_alignment():
    directory = DATA / '\u6570\u636e\u5e93\u76ee\u5f55'
    execute("CREATE DATABASE sample; USE sample; CREATE TABLE t (id INT, name VARCHAR(20)); INSERT INTO t VALUES (1, '张三'), (2, 'Alice');", data=directory)
    result = execute('SELECT id, name FROM t ORDER BY id;', '--database', 'sample', data=directory)
    lines = [ln for ln in result.stdout.splitlines() if ln.startswith('+')]
    assert len(lines) == 3 and len(set(lines)) == 1, result.stdout
    result = execute('SELECT id FROM t;', '--database', 'sample', '--format', 'json', data=directory)
    assert json.loads(result.stdout) == [dict(id=1), dict(id=2)]

def test_alter_and_sql_features_cli():
    result = execute("SELECT 1 + 2 AS sum_val, 10 % 3 AS rem;", '--format', 'json')
    assert json.loads(result.stdout) == [dict(sum_val=3, rem=1)]
    execute("ALTER TABLE t ADD COLUMN tag VARCHAR(20) DEFAULT 'ok';", '--database', 'test')
    result = execute("SHOW CREATE TABLE t;", '--database', 'test', '--format', 'json')
    assert 'DEFAULT' in json.loads(result.stdout)[0]['Create Table']

def test_cross_process_lock():
    holder = subprocess.Popen([str(EXE), '--data', str(DATA)], stdin=subprocess.PIPE,
                              stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, encoding='utf-8')
    try:
        for _ in range(300):
            char = holder.stdout.read(1)
            if char == '>':
                break
            assert char, 'holder exited before prompt'
        else:
            raise AssertionError('missing REPL prompt')
        result = run('--execute', 'SHOW DATABASES;')
        assert result.returncode != 0 and 'already in use' in result.stderr, result
    finally:
        holder.kill()
        holder.communicate(timeout=10)
    execute('SHOW DATABASES;')

def test_encryption_and_extended_types_cli():
    enc_dir = DATA / 'encrypted_cli'
    execute("CREATE DATABASE sec; USE sec; CREATE TABLE tx (id BIGINT PRIMARY KEY, amt DECIMAL(10,2), d DATE, dt DATETIME, b BLOB, j JSON); "
            "INSERT INTO tx VALUES (1, 12.50, '2026-12-21', '2026-12-21 10:00:00', X'ABCD', '{\"k\":1}');",
            '--encrypt', 'password', '--key', 'my-secret', data=enc_dir)
    raw = (enc_dir / 'sec/catalog.ydb').read_bytes()
    assert b'YENC0001' in raw and b'2026-12-21' not in raw, 'encrypted catalog should hide plaintext'
    bad = run('--database', 'sec', '--encrypt', 'password', '--key', 'wrong', '--execute', 'SELECT * FROM tx;', data=enc_dir)
    assert bad.returncode != 0, 'wrong password must fail'
    ok = execute('SELECT amt, d, dt, b, j FROM tx;', '--database', 'sec', '--encrypt', 'password', '--key', 'my-secret', '--format', 'json', data=enc_dir)
    row = json.loads(ok.stdout)[0]
    assert row['amt'] == 12.5 and row['d'] == '2026-12-21' and row['b'] == "X'ABCD'" and row['j'] == {'k': 1}, row
    # Rekey to hardcoded and verify
    rekey_res = run('--database', 'sec', '--encrypt', 'password', '--key', 'my-secret', '--rekey', 'hardcoded', data=enc_dir)
    assert rekey_res.returncode == 0, rekey_res.stderr
    ok2 = execute('SELECT COUNT(*) AS c FROM tx;', '--database', 'sec', '--encrypt', 'hardcoded', '--format', 'json', data=enc_dir)
    assert json.loads(ok2.stdout) == [{'c': 1}]

def test_errors_return_nonzero():
    result = run('--database', 'test', '--execute', 'SELECT id FROM t LIMIT 1.2;')
    assert result.returncode == 1
    result = run('--database', 'test', '--execute', 'SELECT id FROM t WHERE NOT id = 1;', '--format', 'json')
    assert result.returncode == 0 and json.loads(result.stdout) == []

checks = [test_json_types, test_repl_error_recovery, test_repl_incomplete_suffix,
          test_comments_and_eof, test_legacy_minidb_read_and_upgrade_to_yabhu,
          test_unicode_directory_and_table_alignment, test_alter_and_sql_features_cli,
          test_encryption_and_extended_types_cli, test_cross_process_lock, test_errors_return_nonzero]
failed = 0
for check in checks:
    try:
        check()
        print('[PASS]', check.__name__)
    except Exception as error:
        failed += 1
        print('[FAIL]', check.__name__, str(error))
(HERE / 'results').mkdir(exist_ok=True)
(HERE / 'results/cli-results.json').write_text(
    json.dumps(dict(data=str(DATA), failed=failed, checks=len(checks), calls=RESULTS), ensure_ascii=False, indent=2), encoding='utf-8')
print(f'{len(checks) - failed}/{len(checks)} CLI groups passed')
sys.exit(bool(failed))
