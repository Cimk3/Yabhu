#pragma once
#include "widgets.hpp"

namespace yabhu_gui {

class FilterDialog final : public FormDialog {
public:
    FilterDialog(std::vector<yabhu::Column> columns, const std::vector<yabhu::TableFilter>& filters, QWidget* parent)
        : FormDialog(parent), columns_(std::move(columns)) {
        setObjectName("filterDialog");
        setWindowTitle(QStringLiteral("筛选数据"));
        set_header(QStringLiteral("筛选数据"), QStringLiteral("组合多条过滤条件（所有条件需同时满足，即逻辑 AND）；支持「包含 / 不包含」模糊匹配。"));
        resize(800, 470);

        auto* layout = new QVBoxLayout(body_);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(10);

        auto* bar = new QHBoxLayout;
        bar->setSpacing(8);
        auto* title = new QLabel(QStringLiteral("筛选条件列表"), body_);
        title->setProperty("sectionTitle", true);
        bar->addWidget(title);
        bar->addStretch();

        auto* add = new QPushButton(QStringLiteral("添加条件"), body_);
        add->setObjectName("addFilter");
        add->setIcon(ThemeManager::instance().icon(IconKind::Plus, 15));
        add->setIconSize(QSize(15, 15));
        auto* remove = new QPushButton(QStringLiteral("移除条件"), body_);
        remove->setIcon(ThemeManager::instance().icon(IconKind::Trash, 15));
        remove->setIconSize(QSize(15, 15));
        bar->addWidget(add);
        bar->addWidget(remove);
        layout->addLayout(bar);

        ThemeManager::instance().subscribe(this, [add, remove](ThemeMode) {
            add->setIcon(ThemeManager::instance().icon(IconKind::Plus, 15));
            remove->setIcon(ThemeManager::instance().icon(IconKind::Trash, 15));
        });

        grid_ = new QTableWidget(0, 3, body_);
        grid_->setObjectName("filterGrid");
        grid_->setHorizontalHeaderLabels({QStringLiteral("字段"), QStringLiteral("条件"), QStringLiteral("比较值")});
        grid_->horizontalHeader()->setStretchLastSection(true);
        grid_->horizontalHeader()->setMinimumHeight(34);
        grid_->horizontalHeader()->setHighlightSections(false);
        grid_->setColumnWidth(0, 175);
        grid_->setColumnWidth(1, 160);
        grid_->setAlternatingRowColors(true);
        grid_->setSelectionBehavior(QAbstractItemView::SelectRows);
        layout->addWidget(grid_, 1);

        connect(add, &QPushButton::clicked, this, [this] { add_filter({}); });
        connect(remove, &QPushButton::clicked, this, [this] {
            const int r = grid_->currentRow();
            if (r < 0) return;
            grid_->removeRow(r);
            rows_.erase(rows_.begin() + r);
        });

        for (const auto& filter : filters) add_filter(filter);
        if (filters.empty()) add_filter({});

        buttons_->button(QDialogButtonBox::Save)->setText(QStringLiteral("应用筛选"));
        connect(buttons_, &QDialogButtonBox::accepted, this, [this] {
            try {
                std::vector<yabhu::TableFilter> out;
                for (const auto& row : rows_) {
                    yabhu::TableFilter f;
                    f.column = columns_.at(row.column->currentIndex()).name;
                    f.op = static_cast<yabhu::FilterOp>(row.op->currentIndex());
                    if (f.op != yabhu::FilterOp::IsNull && f.op != yabhu::FilterOp::IsNotNull) {
                        f.value = row.value->value();
                    }
                    out.push_back(f);
                }
                if (on_apply) on_apply(std::move(out));
                accept();
            } catch (const std::exception& e) {
                show_error(q(e.what()));
            }
        });
    }

    std::function<void(std::vector<yabhu::TableFilter>)> on_apply;

private:
    struct FilterRow { QComboBox* column; QComboBox* op; ValueInput* value; };
    std::vector<yabhu::Column> columns_;
    QTableWidget* grid_;
    std::vector<FilterRow> rows_;

    static bool is_contains_op(int op_idx) {
        return op_idx == static_cast<int>(yabhu::FilterOp::Contains) ||
               op_idx == static_cast<int>(yabhu::FilterOp::NotContains);
    }
    static bool needs_value(int op_idx) {
        return op_idx != static_cast<int>(yabhu::FilterOp::IsNull) &&
               op_idx != static_cast<int>(yabhu::FilterOp::IsNotNull);
    }

    void rebuild_value_input(std::size_t idx, const std::optional<yabhu::Value>& initial = std::nullopt) {
        auto& row = rows_[idx];
        const int op_idx = row.op->currentIndex();
        row.value = new ValueInput(columns_[row.column->currentIndex()], initial, grid_, true, is_contains_op(op_idx));
        grid_->setCellWidget(static_cast<int>(idx), 2, row.value);
        row.value->setEnabled(needs_value(op_idx));
    }

    void add_filter(const yabhu::TableFilter& filter) {
        if (columns_.empty()) return;
        const int r = grid_->rowCount();
        grid_->insertRow(r);

        auto* column = new QComboBox;
        for (const auto& c : columns_) column->addItem(q(c.name));
        column->setCurrentIndex(std::max(0, column->findText(q(filter.column))));

        auto* op = new QComboBox;
        op->addItems({
            QStringLiteral("等于 ="), QStringLiteral("不等于 ≠"),
            QStringLiteral("小于 <"), QStringLiteral("小于等于 ≤"),
            QStringLiteral("大于 >"), QStringLiteral("大于等于 ≥"),
            QStringLiteral("为空 NULL"), QStringLiteral("不为空"),
            QStringLiteral("包含（模糊）"), QStringLiteral("不包含")
        });
        op->setCurrentIndex(static_cast<int>(filter.op));

        const std::optional<yabhu::Value> initial = filter.value.is_null ? std::nullopt : std::optional<yabhu::Value>(filter.value);
        auto* input = new ValueInput(columns_[column->currentIndex()], initial, grid_, true, is_contains_op(op->currentIndex()));
        grid_->setCellWidget(r, 0, column);
        grid_->setCellWidget(r, 1, op);
        grid_->setCellWidget(r, 2, input);
        grid_->setRowHeight(r, 58);
        rows_.push_back({column, op, input});

        connect(column, &QComboBox::currentIndexChanged, this, [this, column] {
            for (std::size_t i = 0; i < rows_.size(); ++i) if (rows_[i].column == column) {
                rebuild_value_input(i);
                break;
            }
        });
        connect(op, &QComboBox::currentIndexChanged, this, [this, op] {
            for (std::size_t i = 0; i < rows_.size(); ++i) if (rows_[i].op == op) {
                rebuild_value_input(i);
                break;
            }
        });
        input->setEnabled(needs_value(op->currentIndex()));
        grid_->selectRow(r);
    }
};

class DataPage final : public QWidget {
public:
    explicit DataPage(TableMeta meta, QWidget* parent) : QWidget(parent), meta_(std::move(meta)) {
        setObjectName("dataPage");
        setProperty("tableName", q(meta_.name));

        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(16, 14, 16, 12);
        layout->setSpacing(10);

        // Top action toolbar card
        auto* action_card = new QFrame(this);
        action_card->setProperty("card", true);
        auto* bar = new QHBoxLayout(action_card);
        bar->setContentsMargins(12, 8, 12, 8);
        bar->setSpacing(8);

        auto button = [&](QString text, QString id, std::function<void()> fn) {
            auto* b = new QPushButton(text, action_card);
            b->setObjectName(id);
            b->setIconSize(QSize(15, 15));
            connect(b, &QPushButton::clicked, this, fn);
            bar->addWidget(b);
            return b;
        };

        add_ = button(QStringLiteral("新增记录"), "addRecord", [this] { if (on_add) on_add(); });
        set_button_variant(add_, "primary");

        edit_ = button(QStringLiteral("编辑记录"), "editRecord", [this] { if (on_edit) on_edit(); });
        remove_ = button(QStringLiteral("删除记录"), "deleteRecords", [this] { if (on_delete) on_delete(); });
        set_button_variant(remove_, "danger");

        auto* sep = new QFrame(action_card);
        sep->setFrameShape(QFrame::VLine);
        sep->setFixedWidth(1);
        sep->setFixedHeight(22);
        sep_ = sep;
        bar->addWidget(sep);

        design_ = button(QStringLiteral("修改结构"), "alterTable", [this] { if (on_alter) on_alter(); });
        refresh_ = button(QStringLiteral("刷新"), "refreshData", [this] { if (on_refresh) on_refresh(); });
        bar->addStretch();

        filter_ = button(QStringLiteral("筛选…"), "filterData", [this] {
            auto* dialog = new FilterDialog(meta_.columns, query.filters, this);
            dialog->on_apply = [this](auto filters) {
                query.filters = std::move(filters);
                query.offset = 0;
                if (on_refresh) on_refresh();
            };
            dialog->open();
        });
        clear_filter_ = button(QStringLiteral("清除筛选"), "clearFilters", [this] {
            query.filters.clear();
            query.offset = 0;
            if (on_refresh) on_refresh();
        });
        import_ = button(QStringLiteral("导入 CSV"), "importCsv", [this] { if (on_import) on_import(); });
        export_page_ = button(QStringLiteral("导出本页"), "exportData", [this] {
            if (result_) export_csv(*result_, this, q(meta_.name) + "_page.csv");
        });
        export_all_ = button(QStringLiteral("导出整表"), "exportAllData", [this] { if (on_export_all) on_export_all(); });
        layout->addWidget(action_card);

        // Secondary sort & filter status bar
        auto* sortbar = new QHBoxLayout;
        sortbar->setContentsMargins(2, 0, 2, 0);
        sortbar->setSpacing(8);

        table_badge_ = new QLabel(q(meta_.name), this);
        table_badge_->setProperty("badge", "accent");
        sortbar->addWidget(table_badge_);

        auto* sort_lbl = new QLabel(QStringLiteral("排序字段"), this);
        sort_lbl->setProperty("muted", true);
        sortbar->addSpacing(6);
        sortbar->addWidget(sort_lbl);

        sort_ = new QComboBox(this);
        sort_->setObjectName("sortColumn");
        sort_->setMinimumWidth(130);
        populate_sort_columns();
        sortbar->addWidget(sort_);

        direction_ = new QComboBox(this);
        direction_->addItems({QStringLiteral("升序"), QStringLiteral("降序")});
        direction_->setObjectName("sortDirection");
        direction_->setMinimumWidth(84);
        sortbar->addWidget(direction_);

        sortbar->addStretch();

        filter_summary_ = new QLabel(QStringLiteral("未筛选"), this);
        filter_summary_->setProperty("badge", "neutral");
        sortbar->addWidget(filter_summary_);
        layout->addLayout(sortbar);

        auto sort_changed = [this] {
            query.order_column = utf8(sort_->currentData().toString());
            query.descending = direction_->currentIndex() == 1;
            query.offset = 0;
            if (on_refresh) on_refresh();
        };
        connect(sort_, &QComboBox::currentIndexChanged, this, sort_changed);
        connect(direction_, &QComboBox::currentIndexChanged, this, sort_changed);

        // Main table view
        table_ = new QTableView(this);
        table_->setObjectName("dataTable");
        table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table_->setSelectionBehavior(QAbstractItemView::SelectRows);
        table_->setSelectionMode(QAbstractItemView::ExtendedSelection);
        table_->horizontalHeader()->setStretchLastSection(true);
        style_data_table(table_);
        layout->addWidget(table_, 1);

        connect(table_, &QTableView::doubleClicked, this, [this] { if (!stale_ && on_edit) on_edit(); });

        // Pagination footer bar
        auto* footer_card = new QFrame(this);
        footer_card->setProperty("subtleCard", true);
        auto* footer = new QHBoxLayout(footer_card);
        footer->setContentsMargins(12, 7, 12, 7);
        footer->setSpacing(8);

        prev_ = new QPushButton(QStringLiteral("上一页"), footer_card);
        prev_->setObjectName("previousPage");
        prev_->setIconSize(QSize(14, 14));
        next_ = new QPushButton(QStringLiteral("下一页"), footer_card);
        next_->setObjectName("nextPage");
        next_->setIconSize(QSize(14, 14));

        summary_ = new QLabel(QStringLiteral("正在加载…"), footer_card);
        summary_->setObjectName("pageSummary");
        summary_->setProperty("muted", true);

        size_ = new QComboBox(footer_card);
        size_->addItems({"50", "100", "200"});
        size_->setObjectName("pageSize");
        size_->setMinimumWidth(72);

        auto* size_lbl = new QLabel(QStringLiteral("每页行数"), footer_card);
        size_lbl->setProperty("muted", true);

        footer->addWidget(prev_);
        footer->addWidget(next_);
        footer->addSpacing(6);
        footer->addWidget(summary_);
        footer->addStretch();
        footer->addWidget(size_lbl);
        footer->addWidget(size_);
        layout->addWidget(footer_card);

        connect(prev_, &QPushButton::clicked, this, [this] {
            query.offset = query.offset > query.limit ? query.offset - query.limit : 0;
            if (on_refresh) on_refresh();
        });
        connect(next_, &QPushButton::clicked, this, [this] {
            query.offset += query.limit;
            if (on_refresh) on_refresh();
        });
        connect(size_, &QComboBox::currentIndexChanged, this, [this] {
            query.limit = size_->currentText().toUInt();
            query.offset = 0;
            if (on_refresh) on_refresh();
        });

        apply_theme_icons();
        ThemeManager::instance().subscribe(this, [this](ThemeMode) {
            apply_theme_icons();
            if (table_ && table_->viewport()) table_->viewport()->update();
        });

        mark_stale();
    }

    yabhu::TableQuery query;
    const TableMeta& meta() const { return meta_; }
    const yabhu::TablePage& page() const { return page_; }
    bool stale() const { return stale_; }

    void sync_schema(const TableMeta& latest) {
        meta_.name = latest.name;
        meta_.columns = latest.columns;
        meta_.indexes = latest.indexes;
        setProperty("tableName", q(meta_.name));
        table_badge_->setText(q(meta_.name));
        auto has_column = [&](const std::string& name) {
            for (const auto& c : meta_.columns)
                if (q(c.name).compare(q(name), Qt::CaseInsensitive) == 0) return true;
            return false;
        };
        if (!query.order_column.empty() && !has_column(query.order_column)) query.order_column.clear();
        query.filters.erase(std::remove_if(query.filters.begin(), query.filters.end(),
            [&](const yabhu::TableFilter& f) { return !has_column(f.column); }), query.filters.end());
        populate_sort_columns();
    }

    void mark_stale() {
        stale_ = true;
        add_->setEnabled(false);
        edit_->setEnabled(false);
        remove_->setEnabled(false);
        summary_->setText(QStringLiteral("数据待刷新"));
    }

    void show_error(const QString& error) {
        mark_stale();
        summary_->setText(error);
    }

    void set_page(yabhu::TablePage page) {
        page_ = std::move(page);
        meta_.columns = page_.columns;
        populate_sort_columns();
        query.offset = page_.offset;
        stale_ = false;

        auto result = std::make_shared<yabhu::QueryResult>();
        for (const auto& c : page_.columns) result->columns.push_back(c.name);
        for (const auto& row : page_.rows) result->rows.push_back(row.values);
        result_ = result;

        auto* old = table_->model();
        table_->setModel(new ResultModel(result, table_));
        if (old) old->deleteLater();
        connect(table_->selectionModel(), &QItemSelectionModel::selectionChanged, this, [this] { selection_changed(); });

        table_->resizeColumnsToContents();
        for (int c = 0; c < static_cast<int>(page_.columns.size()); ++c) {
            const int w = std::clamp(table_->columnWidth(c) + 24, 96, 320);
            table_->setColumnWidth(c, w);
        }

        prev_->setEnabled(query.offset > 0);
        next_->setEnabled(query.offset + page_.rows.size() < page_.total_rows);
        summary_->setText(QStringLiteral("共 %1 行 · 第 %2 页 · 本页 %3 行")
                              .arg(page_.total_rows)
                              .arg(query.offset / query.limit + 1)
                              .arg(page_.rows.size()));

        if (query.filters.empty()) {
            filter_summary_->setText(QStringLiteral("未筛选"));
            filter_summary_->setProperty("badge", "neutral");
        } else {
            filter_summary_->setText(QStringLiteral("已启用 %1 个筛选条件（同时满足）").arg(query.filters.size()));
            filter_summary_->setProperty("badge", "accent");
        }
        polish_widget(filter_summary_);

        add_->setEnabled(true);
        selection_changed();
    }

    std::vector<yabhu::Row> selected_rows() const {
        std::vector<yabhu::Row> rows;
        if (stale_ || !table_->selectionModel()) return rows;
        for (const auto& index : table_->selectionModel()->selectedRows()) rows.push_back(page_.rows.at(index.row()));
        return rows;
    }

    std::function<void()> on_refresh, on_add, on_edit, on_delete, on_alter, on_import, on_export_all;

private:
    TableMeta meta_;
    yabhu::TablePage page_;
    std::shared_ptr<const yabhu::QueryResult> result_;
    bool stale_{true};
    QTableView* table_;
    QPushButton *add_, *edit_, *remove_, *design_, *refresh_, *filter_, *clear_filter_, *import_, *export_page_, *export_all_, *prev_, *next_;
    QLabel *table_badge_, *summary_, *filter_summary_;
    QComboBox *sort_, *direction_, *size_;
    QFrame* sep_{nullptr};

    void populate_sort_columns() {
        QSignalBlocker blocker(sort_);
        sort_->clear();
        sort_->addItem(QStringLiteral("默认顺序"), "");
        for (const auto& c : meta_.columns) sort_->addItem(q(c.name), q(c.name));
        const int idx = query.order_column.empty() ? 0 : sort_->findData(q(query.order_column));
        sort_->setCurrentIndex(idx < 0 ? 0 : idx);
        if (idx < 0) query.order_column.clear();
    }

    void selection_changed() {
        const auto count = selected_rows().size();
        edit_->setEnabled(!stale_ && count == 1);
        remove_->setEnabled(!stale_ && count > 0);
    }

    void apply_theme_icons() {
        auto& tm = ThemeManager::instance();
        const auto& pal = tm.palette();
        add_->setIcon(tm.icon_colored(IconKind::Plus, "#FFFFFF", 15));
        edit_->setIcon(tm.icon(IconKind::Edit, 15));
        remove_->setIcon(tm.icon_colored(IconKind::Trash, pal.danger, 15));
        design_->setIcon(tm.icon(IconKind::Info, 15));
        refresh_->setIcon(tm.icon(IconKind::Refresh, 15));
        filter_->setIcon(tm.icon(IconKind::Filter, 15));
        clear_filter_->setIcon(tm.icon(IconKind::FilterClear, 15));
        import_->setIcon(tm.icon(IconKind::Upload, 15));
        export_page_->setIcon(tm.icon(IconKind::Download, 15));
        export_all_->setIcon(tm.icon(IconKind::Download, 15));
        prev_->setIcon(tm.icon(IconKind::ChevronLeft, 14));
        next_->setIcon(tm.icon(IconKind::ChevronRight, 14));
        if (sep_) sep_->setStyleSheet("background-color: " + pal.border + "; border: none;");
    }
};

} // namespace yabhu_gui
