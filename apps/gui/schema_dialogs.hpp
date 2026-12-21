#pragma once
#include "widgets.hpp"

namespace yabhu_gui {

class NameDialog final : public FormDialog {
public:
    NameDialog(QString title, QString prompt, QString confirmation, QWidget* parent, QString initial_text = {})
        : FormDialog(parent), confirmation_(std::move(confirmation)) {
        setObjectName("nameDialog");
        setWindowTitle(title);
        set_header(title, prompt);
        resize(480, 240);

        auto* layout = new QVBoxLayout(body_);
        layout->setContentsMargins(0, 4, 0, 0);
        layout->setSpacing(8);

        auto* label = new QLabel(confirmation_.isEmpty() ? QStringLiteral("对象名称") : QStringLiteral("输入名称以确认"), body_);
        label->setProperty("sectionTitle", true);
        name_ = new QLineEdit(initial_text, body_);
        name_->setObjectName("objectNameInput");
        name_->setMinimumHeight(34);
        name_->setPlaceholderText(confirmation_.isEmpty() ? QStringLiteral("例如：school（字母、数字和下划线）") : confirmation_);

        layout->addWidget(label);
        layout->addWidget(name_);
        layout->addStretch();

        if (!confirmation_.isEmpty()) {
            auto* btn = buttons_->button(QDialogButtonBox::Save);
            btn->setText(QStringLiteral("确认删除"));
            set_button_variant(btn, "danger");
        }

        connect(buttons_, &QDialogButtonBox::accepted, this, [this] {
            const auto value = name_->text().trimmed();
            if (!confirmation_.isEmpty() && value != confirmation_) {
                show_error(QStringLiteral("请输入完全一致的名称以确认删除。"));
                return;
            }
            if (confirmation_.isEmpty() && !identifier(value)) {
                show_error(QStringLiteral("名称只能使用英文字母、数字和下划线，且不能以数字开头。"));
                return;
            }
            if (on_save) on_save(value);
        });
    }

    std::function<void(QString)> on_save;

private:
    QLineEdit* name_;
    QString confirmation_;
};

class EncryptionDialog final : public FormDialog {
public:
    EncryptionDialog(yabhu::EncryptionMode current_mode, bool has_selected_db, QWidget* parent)
        : FormDialog(parent), has_db_(has_selected_db) {
        setObjectName("encryptionDialog");
        setWindowTitle(QStringLiteral("存储加密设置"));
        set_header(QStringLiteral("存储加密设置"),
                   QStringLiteral("选择数据存储方式：明文、硬编码内置密钥（AES-256-GCM）或口令加密（PBKDF2-HMAC-SHA256 + AES-256-GCM）。"));
        resize(560, 380);

        auto* layout = new QVBoxLayout(body_);
        layout->setContentsMargins(0, 4, 0, 0);
        layout->setSpacing(12);

        auto* form = new QFormLayout;
        form->setSpacing(10);

        mode_ = new QComboBox(body_);
        mode_->setObjectName("encryptionMode");
        mode_->addItem(QStringLiteral("明文（不加密，兼容历史数据）"), static_cast<int>(yabhu::EncryptionMode::Plain));
        mode_->addItem(QStringLiteral("硬编码内置密钥（AES-256-GCM）"), static_cast<int>(yabhu::EncryptionMode::Hardcoded));
        mode_->addItem(QStringLiteral("自定义口令（PBKDF2-SHA256 + AES-256-GCM）"), static_cast<int>(yabhu::EncryptionMode::Password));
        mode_->setCurrentIndex(static_cast<int>(current_mode));
        form->addRow(QStringLiteral("加密模式"), mode_);

        auto* pw_row = new QHBoxLayout;
        password_ = new QLineEdit(body_);
        password_->setObjectName("encryptionPassword");
        password_->setEchoMode(QLineEdit::Password);
        password_->setPlaceholderText(QStringLiteral("输入加密/解锁口令"));
        show_pw_ = new QCheckBox(QStringLiteral("显示"), body_);
        connect(show_pw_, &QCheckBox::toggled, this, [this](bool checked) {
            password_->setEchoMode(checked ? QLineEdit::Normal : QLineEdit::Password);
        });
        pw_row->addWidget(password_, 1);
        pw_row->addWidget(show_pw_);
        form->addRow(QStringLiteral("口令"), pw_row);

        rekey_ = new QCheckBox(QStringLiteral("立即按新方式重写当前数据库（明文 ↔ 加密转换或修改口令）"), body_);
        rekey_->setObjectName("rekeyCurrentDb");
        rekey_->setEnabled(has_db_);
        rekey_->setChecked(has_db_);
        form->addRow(QStringLiteral("转换数据"), rekey_);

        layout->addLayout(form);

        auto* tip = new QLabel(
            QStringLiteral("说明：\n"
                           "• 若仅需解锁已有加密目录，请取消勾选「转换数据」，选好模式/口令后保存即可解锁。\n"
                           "• 若勾选「转换数据」，当前选中数据库的 catalog.ydb 与 wal.log 会立即以新模式重写。"), body_);
        tip->setProperty("muted", true);
        tip->setWordWrap(true);
        layout->addWidget(tip);
        layout->addStretch();

        auto update_pw = [this] {
            const bool need_pw = mode_->currentData().toInt() == static_cast<int>(yabhu::EncryptionMode::Password);
            password_->setEnabled(need_pw);
            show_pw_->setEnabled(need_pw);
            if (!need_pw) password_->clear();
        };
        connect(mode_, &QComboBox::currentIndexChanged, this, update_pw);
        update_pw();

        buttons_->button(QDialogButtonBox::Save)->setText(QStringLiteral("应用设置"));
        connect(buttons_, &QDialogButtonBox::accepted, this, [this] {
            const auto selected = static_cast<yabhu::EncryptionMode>(mode_->currentData().toInt());
            yabhu::EncryptionConfig cfg;
            cfg.mode = selected;
            if (selected == yabhu::EncryptionMode::Password) {
                if (password_->text().isEmpty()) {
                    show_error(QStringLiteral("口令加密模式必须输入非空口令。"));
                    return;
                }
                cfg.password = utf8(password_->text());
            }
            show_error({});
            if (on_apply) on_apply(cfg, has_db_ && rekey_->isChecked());
        });
    }

    std::function<void(yabhu::EncryptionConfig, bool)> on_apply;

private:
    bool has_db_{false};
    QComboBox* mode_;
    QLineEdit* password_;
    QCheckBox* show_pw_;
    QCheckBox* rekey_;
};

class TableSchemaDialog final : public FormDialog {
public:
    TableSchemaDialog(std::vector<TableMeta> tables, std::optional<TableMeta> existing, QWidget* parent)
        : FormDialog(parent), tables_(std::move(tables)), edit_mode_(existing.has_value()) {
        setObjectName(edit_mode_ ? "alterTableDialog" : "createTableDialog");
        setWindowTitle(edit_mode_ ? QStringLiteral("设计表（修改结构） · ") + q(existing->name) : QStringLiteral("新建数据表"));
        set_header(
            edit_mode_ ? QStringLiteral("设计表 · ") + q(existing->name) : QStringLiteral("新建数据表"),
            edit_mode_ ? QStringLiteral("可视化修改表名，新增、删除、重命名或调整字段类型、长度/精度、默认值、自增与约束；保存时原子校验并提交。")
                       : QStringLiteral("定义表名称、字段类型（支持 10 种类型）、默认值、自增及主键、非空、唯一与外键约束。"));
        resize(1280, 620);

        auto* layout = new QVBoxLayout(body_);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(12);

        auto* name_card = new QFrame(body_);
        name_card->setProperty("subtleCard", true);
        auto* name_row = new QHBoxLayout(name_card);
        name_row->setContentsMargins(14, 10, 14, 10);
        name_row->setSpacing(12);
        auto* name_lbl = new QLabel(QStringLiteral("表名"), name_card);
        name_lbl->setProperty("sectionTitle", true);
        name_ = new QLineEdit(edit_mode_ ? q(existing->name) : QString(), name_card);
        name_->setObjectName("tableName");
        name_->setPlaceholderText(QStringLiteral("例如：students、orders"));
        name_->setMinimumHeight(32);
        name_row->addWidget(name_lbl);
        name_row->addWidget(name_, 1);
        layout->addWidget(name_card);

        auto* bar = new QHBoxLayout;
        bar->setSpacing(8);
        auto* fields_lbl = new QLabel(QStringLiteral("字段定义"), body_);
        fields_lbl->setProperty("sectionTitle", true);
        bar->addWidget(fields_lbl);
        bar->addStretch();

        auto button = [&](QString label, QString id, IconKind icon, std::function<void()> fn) {
            auto* b = new QPushButton(label, body_);
            b->setObjectName(id);
            b->setIcon(ThemeManager::instance().icon(icon, 15));
            b->setIconSize(QSize(15, 15));
            connect(b, &QPushButton::clicked, this, fn);
            bar->addWidget(b);
            return b;
        };
        auto* add_btn = button(QStringLiteral("添加字段"), "addField", IconKind::Plus, [this] {
            yabhu::ColumnSpec spec;
            spec.column.name = "field_" + std::to_string(fields_.size() + 1);
            spec.column.type = yabhu::DataType::VarChar;
            add_field(spec);
        });
        auto* rem_btn = button(QStringLiteral("移除字段"), "removeField", IconKind::Trash, [this] {
            auto s = specs();
            const int r = grid_->currentRow();
            if (r >= 0 && r < static_cast<int>(s.size())) { s.erase(s.begin() + r); rebuild(s); }
        });
        auto* up_btn = button(QStringLiteral("上移"), "fieldUp", IconKind::ArrowUp, [this] { move(-1); });
        auto* down_btn = button(QStringLiteral("下移"), "fieldDown", IconKind::ArrowDown, [this] { move(1); });
        layout->addLayout(bar);

        ThemeManager::instance().subscribe(this, [add_btn, rem_btn, up_btn, down_btn](ThemeMode) {
            add_btn->setIcon(ThemeManager::instance().icon(IconKind::Plus, 15));
            rem_btn->setIcon(ThemeManager::instance().icon(IconKind::Trash, 15));
            up_btn->setIcon(ThemeManager::instance().icon(IconKind::ArrowUp, 15));
            down_btn->setIcon(ThemeManager::instance().icon(IconKind::ArrowDown, 15));
        });

        grid_ = new QTableWidget(0, 11, body_);
        grid_->setObjectName("fieldGrid");
        grid_->setHorizontalHeaderLabels({
            QStringLiteral("字段名"), QStringLiteral("类型"), QStringLiteral("长度/精度"), QStringLiteral("小数位"),
            QStringLiteral("默认值"), QStringLiteral("自增"),
            QStringLiteral("主键"), QStringLiteral("非空"), QStringLiteral("唯一"),
            QStringLiteral("引用表"), QStringLiteral("引用字段")
        });
        grid_->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
        grid_->horizontalHeader()->setMinimumSectionSize(46);
        grid_->horizontalHeader()->setStretchLastSection(true);
        grid_->horizontalHeader()->setMinimumHeight(36);
        grid_->horizontalHeader()->setHighlightSections(false);
        grid_->verticalHeader()->setDefaultSectionSize(46);
        grid_->setAlternatingRowColors(true);
        grid_->setSelectionBehavior(QAbstractItemView::SelectRows);

        const int widths[] = {132, 114, 92, 66, 122, 48, 48, 48, 48, 128, 136};
        for (int c = 0; c < 11; ++c) grid_->setColumnWidth(c, widths[c]);
        layout->addWidget(grid_, 1);

        auto* tip = new QLabel(QStringLiteral("提示：VARCHAR 按字节计长；DECIMAL 精度 1..18；DATE 格式 YYYY-MM-DD；DATETIME 格式 YYYY-MM-DD HH:MM:SS；BLOB 用 X'...' 十六进制。"), body_);
        tip->setProperty("muted", true);
        tip->setWordWrap(true);
        layout->addWidget(tip);

        if (edit_mode_) {
            for (const auto& c : existing->columns) add_field({c.name, c});
            buttons_->button(QDialogButtonBox::Save)->setText(QStringLiteral("保存结构"));
        } else {
            yabhu::ColumnSpec id;
            id.column.name = "id";
            id.column.primary_key = id.column.not_null = id.column.unique = true;
            add_field(id);
            buttons_->button(QDialogButtonBox::Save)->setText(QStringLiteral("创建表"));
        }

        connect(buttons_, &QDialogButtonBox::accepted, this, [this] {
            const auto name = name_->text().trimmed();
            if (!identifier(name)) { show_error(QStringLiteral("表名无效，请使用英文字母、数字和下划线。")); return; }
            try {
                auto list = specs();
                QSet<QString> names;
                int primary = 0, auto_inc = 0;
                if (list.empty()) { show_error(QStringLiteral("请至少定义一个字段。")); return; }
                for (const auto& s : list) {
                    const auto& c = s.column;
                    const auto n = q(c.name);
                    if (!identifier(n) || names.contains(n.toLower())) { show_error(QStringLiteral("字段名无效或重复：") + n); return; }
                    names.insert(n.toLower());
                    primary += c.primary_key;
                    auto_inc += c.auto_increment;
                    if (c.type == yabhu::DataType::Decimal && c.decimal_scale > c.decimal_precision) {
                        show_error(QStringLiteral("字段 %1 的 DECIMAL 小数位不能大于总精度。").arg(n)); return;
                    }
                    if (!c.references_table.empty() && c.references_column.empty()) { show_error(QStringLiteral("请选择有效的外键引用字段。")); return; }
                }
                if (primary > 1) { show_error(QStringLiteral("只允许一个单列主键。")); return; }
                if (auto_inc > 1) { show_error(QStringLiteral("每张表只允许一个自增字段。")); return; }
                show_error({});
                if (edit_mode_) {
                    if (on_alter) on_alter(utf8(name), std::move(list));
                } else {
                    std::vector<yabhu::Column> cols;
                    for (auto& s : list) cols.push_back(std::move(s.column));
                    if (on_save) on_save(utf8(name), std::move(cols));
                }
            } catch (const std::exception& e) {
                show_error(q(e.what()));
            }
        });
    }

    std::function<void(std::string, std::vector<yabhu::Column>)> on_save;
    std::function<void(std::string, std::vector<yabhu::ColumnSpec>)> on_alter;

private:
    struct Field {
        std::string original_name;
        QLineEdit* name;
        QComboBox* type;
        QSpinBox* length;
        QSpinBox* scale;
        QLineEdit* default_edit;
        QCheckBox* auto_inc;
        QCheckBox* primary;
        QCheckBox* required;
        QCheckBox* unique;
        QComboBox* ref_table;
        QComboBox* ref_column;
    };

    QLineEdit* name_;
    QTableWidget* grid_;
    std::vector<Field> fields_;
    std::vector<TableMeta> tables_;
    bool edit_mode_{false};

    static std::optional<yabhu::Value> parse_default(const QString& raw, const yabhu::Column& c) {
        const QString trimmed = raw.trimmed();
        if (trimmed.isEmpty()) return std::nullopt;
        if (trimmed.compare("NULL", Qt::CaseInsensitive) == 0) return yabhu::Value::null(c.type);
        if (c.type == yabhu::DataType::VarChar) {
            const auto text = utf8(raw);
            if (text.size() > c.varchar_length)
                throw std::runtime_error(utf8(QStringLiteral("字段 %1 的默认值超出长度限制。").arg(q(c.name))));
            return yabhu::Value::string_value(text);
        }
        if (c.type == yabhu::DataType::Text) return yabhu::Value::text_value(utf8(raw));
        if (c.type == yabhu::DataType::Json) return yabhu::Value::json_value(utf8(raw));
        if (c.type == yabhu::DataType::Date) return yabhu::Value::parse_date(utf8(trimmed));
        if (c.type == yabhu::DataType::DateTime) return yabhu::Value::parse_datetime(utf8(trimmed));
        if (c.type == yabhu::DataType::Blob) return yabhu::Value::parse_blob_hex(utf8(trimmed));
        if (c.type == yabhu::DataType::Decimal) return yabhu::Value::parse_decimal(utf8(trimmed), c.decimal_precision, c.decimal_scale);
        if (c.type == yabhu::DataType::Boolean) {
            const auto up = trimmed.toUpper();
            if (up == "TRUE" || up == "1") return yabhu::Value::boolean_value(true);
            if (up == "FALSE" || up == "0") return yabhu::Value::boolean_value(false);
            throw std::runtime_error(utf8(QStringLiteral("字段 %1 的布尔默认值需为 TRUE 或 FALSE。").arg(q(c.name))));
        }
        if (c.type == yabhu::DataType::Int) {
            bool ok = false;
            const auto v = trimmed.toLongLong(&ok);
            if (!ok) throw std::runtime_error(utf8(QStringLiteral("字段 %1 的整数默认值无效。").arg(q(c.name))));
            return yabhu::Value::integer_value(v);
        }
        bool ok = false;
        const auto v = trimmed.toDouble(&ok);
        if (!ok || !std::isfinite(v)) throw std::runtime_error(utf8(QStringLiteral("字段 %1 的数值默认值无效。").arg(q(c.name))));
        return yabhu::Value::double_value(v);
    }

    std::vector<yabhu::ColumnSpec> specs() const {
        std::vector<yabhu::ColumnSpec> result;
        for (const auto& f : fields_) {
            yabhu::ColumnSpec spec;
            spec.original_name = f.original_name;
            auto& c = spec.column;
            c.name = utf8(f.name->text().trimmed());
            c.type = static_cast<yabhu::DataType>(f.type->currentIndex() + 1);
            if (c.type == yabhu::DataType::Decimal) {
                c.decimal_precision = static_cast<std::uint8_t>(std::clamp(f.length->value(), 1, 18));
                c.decimal_scale = static_cast<std::uint8_t>(std::clamp(f.scale->value(), 0, static_cast<int>(c.decimal_precision)));
            } else {
                c.varchar_length = f.length->value();
            }
            c.auto_increment = (c.type == yabhu::DataType::Int) && f.auto_inc->isChecked();
            c.primary_key = f.primary->isChecked();
            c.not_null = c.primary_key || f.required->isChecked();
            c.unique = c.primary_key || f.unique->isChecked();
            if (!c.auto_increment) c.default_value = parse_default(f.default_edit->text(), c);
            c.references_table = utf8(f.ref_table->currentData().toString());
            c.references_column = utf8(f.ref_column->currentData().toString());
            result.push_back(std::move(spec));
        }
        return result;
    }

    void update_row_state(std::size_t row) {
        auto& f = fields_.at(row);
        const int type_id = f.type->currentIndex() + 1;
        const bool is_int = (type_id == static_cast<int>(yabhu::DataType::Int));
        const bool is_varchar = (type_id == static_cast<int>(yabhu::DataType::VarChar));
        const bool is_decimal = (type_id == static_cast<int>(yabhu::DataType::Decimal));

        if (is_decimal) {
            f.length->setRange(1, 18);
            if (f.length->value() > 18 || f.length->value() == 255) f.length->setValue(18);
            f.length->setEnabled(true);
            f.scale->setRange(0, 18);
            f.scale->setEnabled(true);
        } else {
            f.length->setRange(1, 2147483647);
            if (is_varchar && f.length->value() <= 18) f.length->setValue(255);
            f.length->setEnabled(is_varchar);
            f.scale->setEnabled(false);
        }

        f.auto_inc->setEnabled(is_int);
        if (!is_int && f.auto_inc->isChecked()) f.auto_inc->setChecked(false);
        f.default_edit->setEnabled(!f.auto_inc->isChecked());
        if (f.auto_inc->isChecked()) f.default_edit->clear();

        const auto previous = f.ref_column->currentData().toString();
        f.ref_column->clear();
        f.ref_column->addItem(QStringLiteral("请选择"), "");
        for (const auto& t : tables_) if (q(t.name) == f.ref_table->currentData().toString()) {
            for (const auto& c : t.columns) {
                bool unique = c.unique || c.primary_key;
                for (const auto& index : t.indexes) {
                    unique = unique || (index.unique && q(index.column).compare(q(c.name), Qt::CaseInsensitive) == 0);
                }
                if (unique && static_cast<int>(c.type) == type_id) {
                    f.ref_column->addItem(q(c.name), q(c.name));
                }
            }
        }
        const int i = f.ref_column->findData(previous);
        f.ref_column->setCurrentIndex(i < 0 ? 0 : i);
        f.ref_column->setEnabled(!f.ref_table->currentData().toString().isEmpty());
    }

    void add_field(const yabhu::ColumnSpec& spec) {
        const auto& c = spec.column;
        const int r = grid_->rowCount();
        grid_->insertRow(r);
        grid_->setRowHeight(r, 46);
        Field f;
        f.original_name = spec.original_name;
        f.name = new QLineEdit(q(c.name));
        f.type = new QComboBox;
        f.type->addItems({"BIGINT", "DOUBLE", "VARCHAR", "BOOLEAN", "TEXT", "DECIMAL", "DATE", "DATETIME", "BLOB", "JSON"});
        f.type->setCurrentIndex(static_cast<int>(c.type) - 1);
        f.length = new QSpinBox;
        f.length->setRange(1, 2147483647);
        f.length->setValue(c.type == yabhu::DataType::Decimal ? static_cast<int>(c.decimal_precision) : static_cast<int>(c.varchar_length));
        f.scale = new QSpinBox;
        f.scale->setRange(0, 18);
        f.scale->setValue(static_cast<int>(c.decimal_scale));
        f.default_edit = new QLineEdit;
        f.default_edit->setPlaceholderText(QStringLiteral("无"));
        if (c.default_value) f.default_edit->setText(q(c.default_value->to_string()));
        f.auto_inc = new QCheckBox;
        f.auto_inc->setChecked(c.auto_increment);
        f.primary = new QCheckBox;
        f.primary->setChecked(c.primary_key);
        f.required = new QCheckBox;
        f.required->setChecked(c.not_null);
        f.unique = new QCheckBox;
        f.unique->setChecked(c.unique);
        f.ref_table = new QComboBox;
        f.ref_table->addItem(QStringLiteral("无"), "");
        for (const auto& t : tables_) f.ref_table->addItem(q(t.name), q(t.name));
        f.ref_table->setCurrentIndex(std::max(0, f.ref_table->findData(q(c.references_table))));
        f.ref_column = new QComboBox;

        const QList<QWidget*> widgets = {
            f.name, f.type, f.length, f.scale, f.default_edit, f.auto_inc,
            f.primary, f.required, f.unique, f.ref_table, f.ref_column
        };
        for (int col = 0; col < widgets.size(); ++col) grid_->setCellWidget(r, col, widgets[col]);

        fields_.push_back(f);
        update_row_state(r);
        f.ref_column->setCurrentIndex(std::max(0, f.ref_column->findData(q(c.references_column))));

        auto set_primary = [this, r](bool checked) {
            auto& field = fields_.at(r);
            if (checked) { field.required->setChecked(true); field.unique->setChecked(true); }
            field.required->setEnabled(!checked);
            field.unique->setEnabled(!checked);
        };
        set_primary(c.primary_key);
        connect(f.primary, &QCheckBox::toggled, this, set_primary);
        connect(f.auto_inc, &QCheckBox::toggled, this, [this, r] { update_row_state(r); });
        connect(f.type, &QComboBox::currentIndexChanged, this, [this, r] { update_row_state(r); });
        connect(f.ref_table, &QComboBox::currentIndexChanged, this, [this, r] { update_row_state(r); });
        grid_->selectRow(r);
    }

    void rebuild(const std::vector<yabhu::ColumnSpec>& list) {
        fields_.clear();
        grid_->setRowCount(0);
        for (const auto& s : list) add_field(s);
    }

    void move(int delta) {
        const int r = grid_->currentRow(), target = r + delta;
        if (r < 0 || target < 0 || target >= grid_->rowCount()) return;
        try {
            auto list = specs();
            std::swap(list[r], list[target]);
            rebuild(list);
            grid_->selectRow(target);
        } catch (const std::exception& e) {
            show_error(q(e.what()));
        }
    }
};

class IndexDialog final : public FormDialog {
public:
    IndexDialog(TableMeta table, QWidget* parent)
        : FormDialog(parent), table_(std::move(table)) {
        setObjectName("indexDialog");
        setWindowTitle(QStringLiteral("索引管理 · ") + q(table_.name));
        set_header(QStringLiteral("索引管理 · ") + q(table_.name),
                   QStringLiteral("查看表上已有的 B+ 树索引，或为字段新建普通/唯一索引。"));
        resize(720, 520);

        auto* layout = new QVBoxLayout(body_);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(12);

        auto* top_bar = new QHBoxLayout;
        auto* list_lbl = new QLabel(QStringLiteral("已有索引"), body_);
        list_lbl->setProperty("sectionTitle", true);
        auto* drop = new QPushButton(QStringLiteral("删除选中索引"), body_);
        drop->setObjectName("dropIndex");
        drop->setIcon(ThemeManager::instance().icon_colored(IconKind::Trash, ThemeManager::instance().palette().danger, 15));
        drop->setIconSize(QSize(15, 15));
        set_button_variant(drop, "danger");
        top_bar->addWidget(list_lbl);
        top_bar->addStretch();
        top_bar->addWidget(drop);
        layout->addLayout(top_bar);

        grid_ = new QTableWidget(0, 4, body_);
        grid_->setObjectName("indexGrid");
        grid_->setHorizontalHeaderLabels({QStringLiteral("索引名"), QStringLiteral("字段"), QStringLiteral("唯一"), QStringLiteral("来源")});
        grid_->setEditTriggers(QAbstractItemView::NoEditTriggers);
        grid_->setSelectionBehavior(QAbstractItemView::SelectRows);
        grid_->setSelectionMode(QAbstractItemView::SingleSelection);
        grid_->horizontalHeader()->setStretchLastSection(true);
        grid_->horizontalHeader()->setMinimumHeight(34);
        grid_->verticalHeader()->setDefaultSectionSize(34);
        grid_->setAlternatingRowColors(true);
        layout->addWidget(grid_, 1);

        auto* card = new QFrame(body_);
        card->setProperty("subtleCard", true);
        auto* card_layout = new QVBoxLayout(card);
        card_layout->setContentsMargins(16, 12, 16, 12);
        card_layout->setSpacing(10);

        auto* new_lbl = new QLabel(QStringLiteral("新建索引"), card);
        new_lbl->setProperty("sectionTitle", true);
        card_layout->addWidget(new_lbl);

        auto* form = new QFormLayout;
        form->setSpacing(10);
        name_ = new QLineEdit(card);
        name_->setObjectName("indexName");
        name_->setPlaceholderText(QStringLiteral("例如：idx_students_name"));
        column_ = new QComboBox(card);
        column_->setObjectName("indexColumn");
        for (const auto& c : table_.columns) column_->addItem(q(c.name));
        unique_ = new QCheckBox(QStringLiteral("唯一索引（不允许重复的非 NULL 值）"), card);
        unique_->setObjectName("indexUnique");
        form->addRow(QStringLiteral("索引名"), name_);
        form->addRow(QStringLiteral("目标字段"), column_);
        form->addRow(QStringLiteral("约束选项"), unique_);
        card_layout->addLayout(form);
        layout->addWidget(card);

        buttons_->button(QDialogButtonBox::Save)->setText(QStringLiteral("创建索引"));
        buttons_->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("关闭"));

        ThemeManager::instance().subscribe(this, [drop](ThemeMode) {
            drop->setIcon(ThemeManager::instance().icon_colored(IconKind::Trash, ThemeManager::instance().palette().danger, 15));
        });

        connect(buttons_, &QDialogButtonBox::accepted, this, [this] {
            const auto name = name_->text().trimmed();
            if (!identifier(name)) { show_error(QStringLiteral("请输入有效索引名。")); return; }
            if (on_create) on_create(utf8(name), utf8(column_->currentText()), unique_->isChecked());
        });

        connect(drop, &QPushButton::clicked, this, [this] {
            const int r = grid_->currentRow();
            if (r < 0) return;
            const auto index = table_.indexes.at(r);
            if (index.constraint_owned) { show_error(QStringLiteral("主键或唯一约束的自动索引不能直接删除。")); return; }
            if (QMessageBox::question(this, QStringLiteral("删除索引"), QStringLiteral("确认删除索引 %1？").arg(q(index.name)), QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes && on_drop) {
                on_drop(index.name);
            }
        });

        set_indexes(table_.indexes);
    }

    void set_indexes(std::vector<yabhu::IndexInfo> indexes) {
        table_.indexes = std::move(indexes);
        grid_->setRowCount(static_cast<int>(table_.indexes.size()));
        for (int r = 0; r < grid_->rowCount(); ++r) {
            const auto& i = table_.indexes[r];
            const QStringList values = {
                q(i.name),
                q(i.column),
                i.unique ? QStringLiteral("是") : QStringLiteral("否"),
                i.constraint_owned ? QStringLiteral("约束自动创建") : QStringLiteral("用户创建")
            };
            for (int c = 0; c < values.size(); ++c) grid_->setItem(r, c, new QTableWidgetItem(values[c]));
        }
    }

    std::function<void(std::string, std::string, bool)> on_create;
    std::function<void(std::string)> on_drop;

private:
    TableMeta table_;
    QTableWidget* grid_;
    QLineEdit* name_;
    QComboBox* column_;
    QCheckBox* unique_;
};

class ImportCsvDialog final : public FormDialog {
public:
    ImportCsvDialog(const std::string& table_name, std::vector<yabhu::Column> columns, QWidget* parent)
        : FormDialog(parent), columns_(std::move(columns)) {
        setObjectName("importCsvDialog");
        setWindowTitle(QStringLiteral("导入 CSV · ") + q(table_name));
        set_header(QStringLiteral("导入 CSV · ") + q(table_name),
                   QStringLiteral("选择 UTF-8 CSV 文件批量原子导入到当前表；任意行校验失败将整体回滚。"));
        resize(620, 320);

        auto* layout = new QVBoxLayout(body_);
        layout->setContentsMargins(0, 4, 0, 0);
        layout->setSpacing(12);

        auto* file_row = new QHBoxLayout;
        file_row->setSpacing(8);
        path_ = new QLineEdit(body_);
        path_->setObjectName("csvFilePath");
        path_->setPlaceholderText(QStringLiteral("选择本地 .csv 文件路径…"));
        auto* browse = new QPushButton(QStringLiteral("浏览…"), body_);
        browse->setObjectName("browseCsv");
        connect(browse, &QPushButton::clicked, this, [this] {
            const auto p = QFileDialog::getOpenFileName(this, QStringLiteral("选择 CSV 文件"), QDir::homePath(), "CSV (*.csv);;All (*.*)");
            if (!p.isEmpty()) path_->setText(p);
        });
        file_row->addWidget(path_, 1);
        file_row->addWidget(browse);
        layout->addLayout(file_row);

        has_header_ = new QCheckBox(QStringLiteral("首行为字段表头（按列名自动匹配目标表字段）"), body_);
        has_header_->setObjectName("csvHasHeader");
        has_header_->setChecked(true);
        layout->addWidget(has_header_);

        auto* tip = new QLabel(QStringLiteral("说明：空单元格（数值/布尔/日期列）或文本 NULL 将按 NULL 处理；自增列留空/NULL 会自动递增生成。"), body_);
        tip->setProperty("muted", true);
        tip->setWordWrap(true);
        layout->addWidget(tip);
        layout->addStretch();

        buttons_->button(QDialogButtonBox::Save)->setText(QStringLiteral("开始导入"));
        connect(buttons_, &QDialogButtonBox::accepted, this, [this] {
            const auto file_path = path_->text().trimmed();
            if (file_path.isEmpty()) { show_error(QStringLiteral("请选择要导入的 CSV 文件。")); return; }
            QFile file(file_path);
            if (!file.open(QIODevice::ReadOnly)) {
                show_error(QStringLiteral("无法打开文件：") + file.errorString());
                return;
            }
            const QString content = QString::fromUtf8(file.readAll());
            try {
                const auto parsed = parse_csv_text(content);
                auto rows = parse_csv_for_columns(parsed, columns_, has_header_->isChecked());
                if (rows.empty()) { show_error(QStringLiteral("CSV 中没有可导入的数据行。")); return; }
                show_error({});
                if (on_import) on_import(std::move(rows));
            } catch (const std::exception& e) {
                show_error(q(e.what()));
            }
        });
    }

    std::function<void(std::vector<std::vector<yabhu::Value>>)> on_import;

private:
    std::vector<yabhu::Column> columns_;
    QLineEdit* path_;
    QCheckBox* has_header_;
};

} // namespace yabhu_gui
