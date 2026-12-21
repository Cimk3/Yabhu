#include "test.hpp"
#include "yabhu/yabhu.hpp"

#include <filesystem>
#include <iostream>

namespace testfw {
std::vector<Case>& cases() { static std::vector<Case> all; return all; }
void register_case(const std::string& name, std::function<void()> fn) { cases().push_back({name, std::move(fn)}); }
void expect(bool condition, const char* expression, const char* file, int line) {
    if (!condition) throw yabhu::DbError(std::string(file) + ":" + std::to_string(line) + " expectation failed: " + expression);
}
}

TEST_CASE(value_and_btree) {
    using namespace yabhu;
    EXPECT(Value::integer_value(42).to_string() == "42");
    EXPECT(Value::null().to_string() == "NULL");
    EXPECT(Value::string_value("a'b").to_string() == "a'b");
    BPlusTree tree(4);
    for (int i = 50; i >= 1; --i) tree.insert(Value::integer_value(i).key(), i);
    for (int i = 1; i <= 50; ++i) EXPECT(tree.find(Value::integer_value(i).key()).size() == 1);
    EXPECT(tree.entries().size() == 50);
    for (int i = 1; i <= 50; i += 2) tree.remove(Value::integer_value(i).key(), i);
    EXPECT(tree.find(Value::integer_value(1).key()).empty());
    EXPECT(tree.find(Value::integer_value(2).key()).size() == 1);
}

TEST_CASE(table_heap_rid_positions) {
    using namespace yabhu;
    Table t;
    t.name = "items";
    Column c; c.name = "id"; c.type = DataType::Int;
    t.columns.push_back(c);
    TableHeap heap(t);
    const auto r1 = heap.insert({Value::integer_value(10)});
    const auto r2 = heap.insert({Value::integer_value(20)});
    EXPECT(t.rid_positions.at(r1) == 0 && t.rid_positions.at(r2) == 1);
    EXPECT(heap.remove(r1));
    EXPECT(t.rid_positions.size() == 1 && t.rid_positions.at(r2) == 0);
    EXPECT(heap.get(r2).has_value() && heap.get(r2)->values[0].integer == 20);
}

TEST_CASE(page_storage_and_buffer_pool) {
    using namespace yabhu;
    const auto dir = std::filesystem::temp_directory_path() / "yabhu_page_storage_test";
    std::filesystem::remove_all(dir); std::filesystem::create_directories(dir);
    DiskManager disk;
    std::vector<std::uint8_t> payload(20000);
    for (std::size_t i = 0; i < payload.size(); ++i) payload[i] = static_cast<std::uint8_t>(i % 251);
    disk.write_paged_atomic(dir / "data.ydb", payload);
    EXPECT(disk.read_paged(dir / "data.ydb") == payload);
    std::vector<std::uint8_t> page(PAGE_SIZE, 7);
    disk.write_page(dir / "raw.pages", 0, page);
    disk.write_page(dir / "raw.pages", 1, page);
    BufferPool pool(disk, dir / "raw.pages", 1);
    pool.pin(0); pool.write(0, std::vector<std::uint8_t>(PAGE_SIZE, 9)); pool.unpin(0);
    EXPECT(pool.read(1)[0] == 7); EXPECT(pool.read(0)[0] == 9); pool.flush();
    std::filesystem::remove_all(dir);
}

TEST_CASE(sql_script_splitting) {
    auto statements = yabhu::split_sql_statements("INSERT INTO t VALUES ('a;b'); -- x;\nSELECT 1;");
    EXPECT(statements.size() == 2);
}

int main() {
    testfw::run_engine_tests();
    int failed = 0;
    for (const auto& test : testfw::cases()) {
        try { test.fn(); std::cout << "[PASS] " << test.name << "\n"; }
        catch (const std::exception& error) { ++failed; std::cerr << "[FAIL] " << test.name << ": " << error.what() << "\n"; }
    }
    std::cout << testfw::cases().size() - failed << "/" << testfw::cases().size() << " tests passed\n";
    return failed ? 1 : 0;
}
