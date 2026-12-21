#pragma once
#include "yabhu/yabhu.hpp"
#include "theme.hpp"
#include <QtWidgets>
#include <QDate>
#include <QDateTime>
#include <cmath>
#include <functional>
#include <memory>

namespace yabhu_gui {

inline void configure_application_font() {
#ifdef Q_OS_WIN
    QString family = QStringLiteral("Microsoft YaHei UI");
    if (QApplication::platformName() == "offscreen") {
        const auto path = QDir(qEnvironmentVariable("WINDIR", "C:/Windows")).filePath("Fonts/msyh.ttc");
        const int font = QFontDatabase::addApplicationFont(path);
        const auto families = QFontDatabase::applicationFontFamilies(font);
        if (!families.isEmpty()) family = families.front();
    }
    QFont app_font(family, 10);
    app_font.setHintingPreference(QFont::PreferNoHinting);
    QApplication::setFont(app_font);
#endif
    ThemeManager::instance().initialize();
}

inline QString q(const std::string& s) { return QString::fromUtf8(s.data(), static_cast<int>(s.size())); }
inline std::string utf8(const QString& s) { return s.toUtf8().toStdString(); }

inline QString type_name(yabhu::DataType type) {
    switch (type) {
        case yabhu::DataType::Int: return "BIGINT";
        case yabhu::DataType::Double: return "DOUBLE";
        case yabhu::DataType::VarChar: return "VARCHAR";
        case yabhu::DataType::Boolean: return "BOOLEAN";
        case yabhu::DataType::Text: return "TEXT";
        case yabhu::DataType::Decimal: return "DECIMAL";
        case yabhu::DataType::Date: return "DATE";
        case yabhu::DataType::DateTime: return "DATETIME";
        case yabhu::DataType::Blob: return "BLOB";
        case yabhu::DataType::Json: return "JSON";
    }
    return {};
}

inline QString column_type_display(const yabhu::Column& c) {
    if (c.type == yabhu::DataType::VarChar) return QString("VARCHAR(%1)").arg(c.varchar_length);
    if (c.type == yabhu::DataType::Decimal) return QString("DECIMAL(%1,%2)").arg(c.decimal_precision).arg(c.decimal_scale);
    return type_name(c.type);
}

inline QString encryption_mode_label(yabhu::EncryptionMode mode) {
    switch (mode) {
        case yabhu::EncryptionMode::Plain: return QStringLiteral("明文");
        case yabhu::EncryptionMode::Hardcoded: return QStringLiteral("内置密钥 AES-256-GCM");
        case yabhu::EncryptionMode::Password: return QStringLiteral("口令加密 AES-256-GCM");
    }
    return QStringLiteral("未知");
}

inline bool identifier(const QString& s) {
    return QRegularExpression("^[A-Za-z_][A-Za-z0-9_]*$").match(s).hasMatch();
}

inline QString friendly_error(const QString& detail) {
    QString explanation = QStringLiteral("操作未完成，请检查输入后重试。");
    if (detail.contains("Decryption failed") || detail.contains("password-encrypted") || detail.contains("hardcoded key"))
        explanation = QStringLiteral("数据库已加密，请点击顶部「加密设置」选择正确的加密方式或输入正确口令。");
    else if (detail.contains("UNIQUE")) explanation = QStringLiteral("唯一值重复，请修改主键或唯一字段。");
    else if (detail.contains("FOREIGN KEY") || detail.contains("Referenced") || detail.contains("Table does not exist")) explanation = QStringLiteral("表或外键引用不符合要求，请检查引用关系。");
    else if (detail.contains("NOT NULL")) explanation = QStringLiteral("必填字段不能设为 NULL。");
    else if (detail.contains("Record changed") || detail.contains("Record schema")) explanation = QStringLiteral("记录或表结构已变化，请关闭表单、刷新数据后重试。");
    else if (detail.contains("already exists") || detail.contains("Duplicate column")) explanation = QStringLiteral("名称已存在，请使用其他名称。");
    else if (detail.contains("VARCHAR")) explanation = QStringLiteral("文本超出字段允许的 UTF-8 字节长度。");
    else if (detail.contains("DECIMAL")) explanation = QStringLiteral("定点数格式不正确或超出精度/小数位范围。");
    else if (detail.contains("DATE") || detail.contains("DATETIME")) explanation = QStringLiteral("日期或时间格式无效（请使用 YYYY-MM-DD 或 YYYY-MM-DD HH:MM:SS）。");
    else if (detail.contains("JSON")) explanation = QStringLiteral("JSON 格式不合法，请检查语法。");
    else if (detail.contains("BLOB")) explanation = QStringLiteral("BLOB 十六进制格式无效（需要偶数个 0-9/A-F 字符）。");
    else if (detail.contains("Cannot convert")) explanation = QStringLiteral("已有数据无法转换为目标字段类型，请检查数据或目标类型。");
    else if (detail.contains("AUTO_INCREMENT")) explanation = QStringLiteral("自增列配置不符合要求（仅支持单个 BIGINT 字段且不可同时设默认值）。");
    else if (detail.contains("transaction") || detail.contains("Transaction")) explanation = QStringLiteral("请检查事务状态，必要时先提交或回滚。");
    else if (detail.contains("already in use")) explanation = QStringLiteral("数据目录被其他 Yabhu 实例占用，请先关闭另一个程序。");
    return explanation + "\n" + QStringLiteral("详细信息：") + detail;
}

inline void polish_widget(QWidget* w) {
    if (!w) return;
    w->style()->unpolish(w);
    w->style()->polish(w);
    w->update();
}

inline void set_button_variant(QPushButton* btn, const char* variant) {
    if (!btn) return;
    btn->setProperty("variant", variant);
    polish_widget(btn);
}

struct TableMeta {
    std::string name;
    std::vector<yabhu::Column> columns;
    std::vector<yabhu::IndexInfo> indexes;
};

struct Catalog {
    QString root;
    std::vector<std::string> databases;
    std::string current;
    bool transaction{false};
    yabhu::EncryptionMode encryption_mode{yabhu::EncryptionMode::Plain};
    std::vector<TableMeta> tables;
};

class FormDialog : public QDialog {
public:
    explicit FormDialog(QWidget* parent) : QDialog(parent) {
        setAttribute(Qt::WA_DeleteOnClose);
        setModal(true);
        resize(660, 460);

        layout_ = new QVBoxLayout(this);
        layout_->setContentsMargins(22, 20, 22, 18);
        layout_->setSpacing(14);

        header_widget_ = new QWidget(this);
        auto* header_layout = new QVBoxLayout(header_widget_);
        header_layout->setContentsMargins(0, 0, 0, 2);
        header_layout->setSpacing(3);
        header_title_ = new QLabel(header_widget_);
        header_title_->setProperty("dialogTitle", true);
        header_subtitle_ = new QLabel(header_widget_);
        header_subtitle_->setProperty("dialogSubtitle", true);
        header_subtitle_->setWordWrap(true);
        header_layout->addWidget(header_title_);
        header_layout->addWidget(header_subtitle_);
        header_widget_->setVisible(false);
        layout_->addWidget(header_widget_);

        body_ = new QWidget(this);
        layout_->addWidget(body_, 1);

        error_ = new QLabel(this);
        error_->setWordWrap(true);
        error_->setTextFormat(Qt::PlainText);
        error_->setTextInteractionFlags(Qt::TextSelectableByMouse);
        error_->setObjectName("formError");
        error_->setVisible(false);
        layout_->addWidget(error_);

        auto* divider = new QFrame(this);
        divider->setFrameShape(QFrame::HLine);
        divider->setFixedHeight(1);
        divider->setStyleSheet("background-color: " + ThemeManager::instance().palette().divider + "; border: none;");
        layout_->addWidget(divider);

        buttons_ = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
        auto* save_btn = buttons_->button(QDialogButtonBox::Save);
        save_btn->setText(QStringLiteral("保存"));
        save_btn->setObjectName("saveForm");
        set_button_variant(save_btn, "primary");
        save_btn->setMinimumWidth(88);

        auto* cancel_btn = buttons_->button(QDialogButtonBox::Cancel);
        cancel_btn->setText(QStringLiteral("取消"));
        cancel_btn->setMinimumWidth(80);

        connect(buttons_, &QDialogButtonBox::rejected, this, &QDialog::reject);
        layout_->addWidget(buttons_);

        ThemeManager::instance().subscribe(this, [this, divider](ThemeMode mode) {
            divider->setStyleSheet("background-color: " + ThemeManager::instance().palette().divider + "; border: none;");
            apply_windows_titlebar_theme(this, mode);
        });
    }

    void set_header(const QString& title, const QString& subtitle = {}) {
        header_title_->setText(title);
        header_subtitle_->setText(subtitle);
        header_subtitle_->setVisible(!subtitle.isEmpty());
        header_widget_->setVisible(true);
    }

    void set_busy(bool busy) {
        busy_ = busy;
        body_->setEnabled(!busy);
        buttons_->setEnabled(!busy);
    }

    void show_error(const QString& message) {
        error_->setText(message);
        error_->setVisible(!message.isEmpty());
    }

    void reject() override { if (!busy_) QDialog::reject(); }

protected:
    QWidget* body_;
    QVBoxLayout* layout_;
    QLabel* error_;
    QDialogButtonBox* buttons_;
    bool busy_{false};

    void showEvent(QShowEvent* event) override {
        QDialog::showEvent(event);
        apply_windows_titlebar_theme(this, ThemeManager::instance().mode());
    }

    void closeEvent(QCloseEvent* event) override {
        if (busy_) event->ignore();
        else QDialog::closeEvent(event);
    }

private:
    QWidget* header_widget_{nullptr};
    QLabel* header_title_{nullptr};
    QLabel* header_subtitle_{nullptr};
};

class ValueInput final : public QWidget {
public:
    ValueInput(yabhu::Column column, const std::optional<yabhu::Value>& initial, QWidget* parent,
               bool filter = false, bool force_text = false)
        : QWidget(parent), column_(std::move(column)), force_text_(force_text) {
        auto* layout = new QHBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(8);

        const bool editing_existing = initial.has_value();
        const std::optional<yabhu::Value> effective_initial =
            editing_existing ? initial : (!filter && column_.default_value ? column_.default_value : std::nullopt);

        if (force_text_) {
            line_ = new QLineEdit(this);
            line_->setPlaceholderText(QStringLiteral("输入包含关键词…"));
            layout->addWidget(line_, 1);
        } else if (column_.type == yabhu::DataType::Boolean) {
            boolean_ = new QComboBox(this);
            boolean_->addItems({"TRUE", "FALSE"});
            layout->addWidget(boolean_, 1);
        } else if (column_.type == yabhu::DataType::VarChar ||
                   column_.type == yabhu::DataType::Text ||
                   column_.type == yabhu::DataType::Json) {
            text_ = new QPlainTextEdit(this);
            text_->setMaximumHeight(filter ? 44 : (column_.type == yabhu::DataType::VarChar ? 68 : 96));
            text_->setMinimumHeight(filter ? 32 : 44);
            text_->setTabChangesFocus(true);
            if (column_.type == yabhu::DataType::VarChar)
                text_->setPlaceholderText(QStringLiteral("文本内容（最多 %1 字节）").arg(column_.varchar_length));
            else if (column_.type == yabhu::DataType::Text)
                text_->setPlaceholderText(QStringLiteral("长文本内容"));
            else
                text_->setPlaceholderText(QStringLiteral("JSON 文档，例如 {\"key\": \"value\"}"));
            layout->addWidget(text_, 1);
        } else {
            line_ = new QLineEdit(this);
            if (column_.type == yabhu::DataType::Int)
                line_->setPlaceholderText(column_.auto_increment && !editing_existing ? QStringLiteral("留空或勾选自动生成") : QStringLiteral("输入整数，例如 100"));
            else if (column_.type == yabhu::DataType::Double)
                line_->setPlaceholderText(QStringLiteral("输入浮点数，例如 85.5"));
            else if (column_.type == yabhu::DataType::Decimal)
                line_->setPlaceholderText(QStringLiteral("精确小数 DECIMAL(%1,%2)，例如 99.95").arg(column_.decimal_precision).arg(column_.decimal_scale));
            else if (column_.type == yabhu::DataType::Date)
                line_->setPlaceholderText(QStringLiteral("YYYY-MM-DD，例如 2026-12-21"));
            else if (column_.type == yabhu::DataType::DateTime)
                line_->setPlaceholderText(QStringLiteral("YYYY-MM-DD HH:MM:SS"));
            else if (column_.type == yabhu::DataType::Blob)
                line_->setPlaceholderText(QStringLiteral("十六进制，例如 X'48656C6C6F' 或 48656C6C6F"));
            layout->addWidget(line_, 1);

            if (!filter && column_.type == yabhu::DataType::Date) {
                helper_btn_ = new QPushButton(QStringLiteral("今天"), this);
                connect(helper_btn_, &QPushButton::clicked, this, [this] {
                    if (null_->isChecked()) null_->setChecked(false);
                    line_->setText(QDate::currentDate().toString("yyyy-MM-dd"));
                });
                layout->addWidget(helper_btn_);
            } else if (!filter && column_.type == yabhu::DataType::DateTime) {
                helper_btn_ = new QPushButton(QStringLiteral("此刻"), this);
                connect(helper_btn_, &QPushButton::clicked, this, [this] {
                    if (null_->isChecked()) null_->setChecked(false);
                    line_->setText(QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss"));
                });
                layout->addWidget(helper_btn_);
            } else if (!filter && column_.type == yabhu::DataType::Blob) {
                helper_btn_ = new QPushButton(QStringLiteral("选文件"), this);
                connect(helper_btn_, &QPushButton::clicked, this, [this] {
                    const auto path = QFileDialog::getOpenFileName(this, QStringLiteral("选择二进制文件"), QDir::homePath());
                    if (path.isEmpty()) return;
                    QFile f(path);
                    if (!f.open(QIODevice::ReadOnly)) return;
                    if (null_->isChecked()) null_->setChecked(false);
                    line_->setText("X'" + QString::fromLatin1(f.readAll().toHex().toUpper()) + "'");
                });
                layout->addWidget(helper_btn_);
            }
        }

        const bool auto_gen_mode = !filter && !editing_existing && column_.auto_increment;
        null_ = new QCheckBox(auto_gen_mode ? QStringLiteral("自动") : QStringLiteral("NULL"), this);
        null_->setObjectName("nullValue");
        null_->setEnabled(!filter && (auto_gen_mode || (!column_.not_null && !column_.primary_key)));
        null_->setVisible(!filter);
        layout->addWidget(null_);

        if (effective_initial && !effective_initial->is_null) {
            if (force_text_ && line_) line_->setText(q(effective_initial->to_string()));
            else if (text_) text_->setPlainText(q(effective_initial->text));
            else if (boolean_) boolean_->setCurrentIndex(effective_initial->boolean ? 0 : 1);
            else if (line_) {
                if (effective_initial->type == yabhu::DataType::Double)
                    line_->setText(QString::number(effective_initial->floating, 'g', 17));
                else
                    line_->setText(q(effective_initial->to_string()));
            }
        }

        connect(null_, &QCheckBox::toggled, this, [this](bool checked) {
            if (text_) text_->setEnabled(!checked);
            if (line_) line_->setEnabled(!checked);
            if (boolean_) boolean_->setEnabled(!checked);
        });
        null_->setChecked(null_->isEnabled() && (auto_gen_mode || !effective_initial || effective_initial->is_null));
    }

    yabhu::Value value() const {
        if (null_->isChecked()) return yabhu::Value::null(column_.type);
        if (force_text_ && line_) return yabhu::Value::string_value(utf8(line_->text()));
        if (text_) {
            const auto value = utf8(text_->toPlainText());
            if (column_.type == yabhu::DataType::VarChar) {
                if (value.size() > column_.varchar_length)
                    throw std::runtime_error(utf8(QStringLiteral("字段 %1 超出 %2 字节限制。").arg(q(column_.name)).arg(column_.varchar_length)));
                return yabhu::Value::string_value(value);
            }
            if (column_.type == yabhu::DataType::Json) return yabhu::Value::json_value(value);
            return yabhu::Value::text_value(value);
        }
        if (boolean_) return yabhu::Value::boolean_value(boolean_->currentIndex() == 0);
        const QString raw = line_->text().trimmed();
        if (column_.type == yabhu::DataType::Decimal)
            return yabhu::Value::parse_decimal(utf8(raw), column_.decimal_precision, column_.decimal_scale);
        if (column_.type == yabhu::DataType::Date)
            return yabhu::Value::parse_date(utf8(raw));
        if (column_.type == yabhu::DataType::DateTime)
            return yabhu::Value::parse_datetime(utf8(raw));
        if (column_.type == yabhu::DataType::Blob)
            return yabhu::Value::parse_blob_hex(utf8(raw));
        bool ok = false;
        if (column_.type == yabhu::DataType::Int) {
            const auto value = raw.toLongLong(&ok);
            if (ok) return yabhu::Value::integer_value(value);
        } else {
            const auto value = raw.toDouble(&ok);
            if (ok && std::isfinite(value)) return yabhu::Value::double_value(value);
        }
        throw std::runtime_error(utf8(QStringLiteral("字段 %1 需要有效的 %2 数值。").arg(q(column_.name), type_name(column_.type))));
    }

private:
    yabhu::Column column_;
    bool force_text_{false};
    QLineEdit* line_{nullptr};
    QPlainTextEdit* text_{nullptr};
    QComboBox* boolean_{nullptr};
    QPushButton* helper_btn_{nullptr};
    QCheckBox* null_;
};

class RecordDialog final : public FormDialog {
public:
    RecordDialog(const std::string& table, const std::vector<yabhu::Column>& columns, const std::optional<yabhu::Row>& row, QWidget* parent)
        : FormDialog(parent) {
        setObjectName("recordDialog");
        const QString action_title = row ? QStringLiteral("编辑记录") : QStringLiteral("新增记录");
        setWindowTitle(action_title + QStringLiteral(" · ") + q(table));
        set_header(action_title + QStringLiteral(" · ") + q(table),
                   row ? QStringLiteral("修改当前行各字段的值，带 * 标记为必填字段。")
                       : QStringLiteral("为数据表填写新记录，可空字段可勾选 NULL，自增字段可勾选「自动」。"));
        resize(720, 520);

        auto* layout = new QVBoxLayout(body_);
        layout->setContentsMargins(0, 0, 0, 0);

        auto* scroll = new QScrollArea(body_);
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);

        auto* fields = new QWidget(scroll);
        auto* form = new QFormLayout(fields);
        form->setContentsMargins(4, 4, 8, 4);
        form->setVerticalSpacing(12);
        form->setHorizontalSpacing(16);
        form->setLabelAlignment(Qt::AlignRight | Qt::AlignVCenter);

        for (std::size_t c = 0; c < columns.size(); ++c) {
            auto* input = new ValueInput(columns[c], row ? std::optional<yabhu::Value>(row->values[c]) : std::nullopt, fields);
            input->setObjectName("value_" + q(columns[c].name));
            inputs_.push_back(input);

            const bool required = (columns[c].not_null || columns[c].primary_key) && !(columns[c].auto_increment && !row);
            auto* label_box = new QWidget(fields);
            auto* llay = new QVBoxLayout(label_box);
            llay->setContentsMargins(0, 0, 0, 0);
            llay->setSpacing(1);

            auto* name_lbl = new QLabel(q(columns[c].name) + (required ? QStringLiteral(" *") : ""), label_box);
            QFont nf = name_lbl->font();
            nf.setWeight(QFont::DemiBold);
            name_lbl->setFont(nf);
            name_lbl->setAlignment(Qt::AlignRight);

            QString meta_text = column_type_display(columns[c]);
            if (columns[c].primary_key) meta_text += QStringLiteral(" · 主键");
            if (columns[c].auto_increment) meta_text += QStringLiteral(" · 自增");
            if (columns[c].default_value) meta_text += QStringLiteral(" · 默认 ") + q(columns[c].default_value->to_string());
            auto* type_lbl = new QLabel(meta_text, label_box);
            type_lbl->setProperty("subtle", true);
            QFont tf = type_lbl->font();
            tf.setPointSize(8);
            type_lbl->setFont(tf);
            type_lbl->setAlignment(Qt::AlignRight);

            llay->addWidget(name_lbl);
            llay->addWidget(type_lbl);
            form->addRow(label_box, input);
        }

        scroll->setWidget(fields);
        layout->addWidget(scroll);

        connect(buttons_, &QDialogButtonBox::accepted, this, [this] {
            try {
                std::vector<yabhu::Value> values;
                for (auto* input : inputs_) values.push_back(input->value());
                show_error({});
                if (on_save) on_save(values);
            } catch (const std::exception& e) {
                show_error(q(e.what()));
            }
        });
    }

    std::function<void(std::vector<yabhu::Value>)> on_save;

private:
    std::vector<ValueInput*> inputs_;
};

class ResultModel final : public QAbstractTableModel {
public:
    ResultModel(std::shared_ptr<const yabhu::QueryResult> result, QObject* parent)
        : QAbstractTableModel(parent), result_(std::move(result)) {}

    int rowCount(const QModelIndex& parent = {}) const override {
        return parent.isValid() ? 0 : static_cast<int>(result_->rows.size());
    }

    int columnCount(const QModelIndex& parent = {}) const override {
        return parent.isValid() ? 0 : static_cast<int>(result_->columns.size());
    }

    QVariant data(const QModelIndex& index, int role) const override {
        if (!index.isValid()) return {};
        const auto& v = result_->rows.at(index.row()).at(index.column());
        if (role == Qt::DisplayRole) return q(v.to_string());
        if (role == Qt::ForegroundRole) {
            const auto& pal = ThemeManager::instance().palette();
            if (v.is_null) return QColor(pal.text_muted);
            if (v.type == yabhu::DataType::Boolean) {
                return QColor(v.boolean ? pal.success : pal.text_secondary);
            }
        }
        if (role == Qt::FontRole) {
            if (v.is_null) {
                QFont f = QApplication::font();
                f.setItalic(true);
                return f;
            }
            if (v.type == yabhu::DataType::Boolean) {
                QFont f = QApplication::font();
                f.setWeight(QFont::DemiBold);
                return f;
            }
        }
        if (role == Qt::TextAlignmentRole) {
            return int(Qt::AlignLeft | Qt::AlignVCenter);
        }
        return {};
    }

    QVariant headerData(int section, Qt::Orientation orientation, int role) const override {
        if (role != Qt::DisplayRole) return {};
        return orientation == Qt::Horizontal ? QVariant(q(result_->columns.at(section))) : QVariant(section + 1);
    }

    std::shared_ptr<const yabhu::QueryResult> result() const { return result_; }

private:
    std::shared_ptr<const yabhu::QueryResult> result_;
};

inline void copy_table_selection(QTableView* table) {
    if (!table || !table->model() || !table->selectionModel()) return;
    const auto rows = table->selectionModel()->selectedRows();
    if (rows.isEmpty()) return;
    QList<int> row_indices;
    for (const auto& idx : rows) row_indices.append(idx.row());
    std::sort(row_indices.begin(), row_indices.end());
    QStringList lines;
    const int cols = table->model()->columnCount();
    for (int r : row_indices) {
        QStringList cells;
        for (int c = 0; c < cols; ++c) {
            cells.append(table->model()->data(table->model()->index(r, c), Qt::DisplayRole).toString());
        }
        lines.append(cells.join('\t'));
    }
    if (auto* cb = QGuiApplication::clipboard()) cb->setText(lines.join('\n'));
}

inline void install_copy_shortcut(QTableView* table) {
    if (!table) return;
    auto* copy = new QShortcut(QKeySequence::Copy, table);
    copy->setContext(Qt::WidgetWithChildrenShortcut);
    QObject::connect(copy, &QShortcut::activated, table, [table] { copy_table_selection(table); });
}

inline void style_data_table(QTableView* table) {
    if (!table) return;
    table->setAlternatingRowColors(true);
    table->setShowGrid(true);
    table->setWordWrap(false);
    table->verticalHeader()->setDefaultSectionSize(34);
    table->verticalHeader()->setMinimumSectionSize(30);
    table->horizontalHeader()->setHighlightSections(false);
    table->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    table->horizontalHeader()->setMinimumHeight(36);
    install_copy_shortcut(table);
}

inline bool write_csv_to_path(const yabhu::QueryResult& result, const QString& path, QString* error_out = nullptr) {
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (error_out) *error_out = file.errorString();
        return false;
    }
    file.write("\xEF\xBB\xBF", 3);
    QTextStream out(&file);
    out.setEncoding(QStringConverter::Utf8);
    auto cell = [](QString value) { value.replace('"', "\"\""); return '"' + value + '"'; };
    for (std::size_t c = 0; c < result.columns.size(); ++c) { if (c) out << ','; out << cell(q(result.columns[c])); }
    out << "\r\n";
    for (const auto& row : result.rows) {
        for (std::size_t c = 0; c < row.size(); ++c) { if (c) out << ','; out << cell(q(row[c].to_string())); }
        out << "\r\n";
    }
    out.flush();
    if (out.status() != QTextStream::Ok || file.error() != QFileDevice::NoError) {
        if (error_out) *error_out = QStringLiteral("写入不完整，请检查磁盘空间和目录权限。");
        return false;
    }
    return true;
}

inline void export_csv(const yabhu::QueryResult& result, QWidget* parent, const QString& suggested = "result.csv") {
    const auto path = QFileDialog::getSaveFileName(parent, QStringLiteral("导出 CSV"), QDir::homePath() + "/" + suggested, "CSV (*.csv)");
    if (path.isEmpty()) return;
    QString err;
    if (!write_csv_to_path(result, path, &err)) {
        QMessageBox::warning(parent, QStringLiteral("导出失败"), err);
    }
}

inline std::vector<std::vector<QString>> parse_csv_text(const QString& raw) {
    QString text = raw;
    if (text.startsWith(QChar(0xFEFF))) text.remove(0, 1);
    std::vector<std::vector<QString>> rows;
    std::vector<QString> current_row;
    QString cell;
    bool in_quotes = false;
    for (int i = 0; i < text.size(); ++i) {
        const QChar ch = text[i];
        if (in_quotes) {
            if (ch == '"') {
                if (i + 1 < text.size() && text[i + 1] == '"') { cell += '"'; ++i; }
                else in_quotes = false;
            } else {
                cell += ch;
            }
        } else {
            if (ch == '"' && cell.isEmpty()) {
                in_quotes = true;
            } else if (ch == ',') {
                current_row.push_back(cell);
                cell.clear();
            } else if (ch == '\r' || ch == '\n') {
                if (ch == '\r' && i + 1 < text.size() && text[i + 1] == '\n') ++i;
                current_row.push_back(cell);
                cell.clear();
                if (!(current_row.size() == 1 && current_row[0].isEmpty())) rows.push_back(std::move(current_row));
                current_row.clear();
            } else {
                cell += ch;
            }
        }
    }
    if (!cell.isEmpty() || !current_row.empty()) {
        current_row.push_back(cell);
        rows.push_back(std::move(current_row));
    }
    return rows;
}

inline std::vector<std::vector<yabhu::Value>> parse_csv_for_columns(
    const std::vector<std::vector<QString>>& csv_rows,
    const std::vector<yabhu::Column>& columns,
    bool has_header) {
    if (csv_rows.empty()) throw std::runtime_error(utf8(QStringLiteral("CSV 文件为空。")));
    std::vector<int> col_map;
    std::size_t start_row = 0;
    if (has_header) {
        start_row = 1;
        for (const auto& h : csv_rows[0]) {
            const auto name = h.trimmed().toLower();
            int matched = -1;
            for (std::size_t c = 0; c < columns.size(); ++c) {
                if (q(columns[c].name).toLower() == name) { matched = static_cast<int>(c); break; }
            }
            if (matched < 0) throw std::runtime_error(utf8(QStringLiteral("CSV 表头列「%1」在目标表中不存在。").arg(h.trimmed())));
            col_map.push_back(matched);
        }
    } else {
        if (csv_rows[0].size() != columns.size())
            throw std::runtime_error(utf8(QStringLiteral("CSV 列数（%1）与表字段数（%2）不一致。").arg(csv_rows[0].size()).arg(columns.size())));
        for (std::size_t c = 0; c < columns.size(); ++c) col_map.push_back(static_cast<int>(c));
    }

    std::vector<std::vector<yabhu::Value>> out;
    for (std::size_t r = start_row; r < csv_rows.size(); ++r) {
        const auto& src = csv_rows[r];
        if (src.size() != col_map.size())
            throw std::runtime_error(utf8(QStringLiteral("第 %1 行的列数不匹配。").arg(r + 1)));
        std::vector<yabhu::Value> values;
        values.reserve(columns.size());
        for (const auto& c : columns) {
            if (c.default_value) values.push_back(*c.default_value);
            else values.push_back(yabhu::Value::null(c.type));
        }
        for (std::size_t i = 0; i < src.size(); ++i) {
            const auto idx = static_cast<std::size_t>(col_map[i]);
            const auto& col = columns[idx];
            const QString raw_val = src[i];
            const QString trimmed = raw_val.trimmed();
            const bool text_like = col.type == yabhu::DataType::VarChar || col.type == yabhu::DataType::Text;
            if (trimmed.compare("NULL", Qt::CaseInsensitive) == 0 || (trimmed.isEmpty() && !text_like)) {
                values[idx] = yabhu::Value::null(col.type);
            } else if (col.type == yabhu::DataType::VarChar) {
                values[idx] = yabhu::Value::string_value(utf8(raw_val));
            } else if (col.type == yabhu::DataType::Text) {
                values[idx] = yabhu::Value::text_value(utf8(raw_val));
            } else if (col.type == yabhu::DataType::Json) {
                values[idx] = yabhu::Value::json_value(utf8(raw_val));
            } else if (col.type == yabhu::DataType::Decimal) {
                values[idx] = yabhu::Value::parse_decimal(utf8(trimmed), col.decimal_precision, col.decimal_scale);
            } else if (col.type == yabhu::DataType::Date) {
                values[idx] = yabhu::Value::parse_date(utf8(trimmed));
            } else if (col.type == yabhu::DataType::DateTime) {
                values[idx] = yabhu::Value::parse_datetime(utf8(trimmed));
            } else if (col.type == yabhu::DataType::Blob) {
                values[idx] = yabhu::Value::parse_blob_hex(utf8(trimmed));
            } else if (col.type == yabhu::DataType::Int) {
                bool ok = false;
                const auto v = trimmed.toLongLong(&ok);
                if (!ok) throw std::runtime_error(utf8(QStringLiteral("第 %1 行字段 %2 不是有效整数：%3").arg(r + 1).arg(q(col.name), raw_val)));
                values[idx] = yabhu::Value::integer_value(v);
            } else if (col.type == yabhu::DataType::Double) {
                bool ok = false;
                const auto v = trimmed.toDouble(&ok);
                if (!ok || !std::isfinite(v)) throw std::runtime_error(utf8(QStringLiteral("第 %1 行字段 %2 不是有效数值：%3").arg(r + 1).arg(q(col.name), raw_val)));
                values[idx] = yabhu::Value::double_value(v);
            } else if (col.type == yabhu::DataType::Boolean) {
                const auto up = trimmed.toUpper();
                if (up == "TRUE" || up == "1") values[idx] = yabhu::Value::boolean_value(true);
                else if (up == "FALSE" || up == "0") values[idx] = yabhu::Value::boolean_value(false);
                else throw std::runtime_error(utf8(QStringLiteral("第 %1 行字段 %2 不是有效布尔值：%3").arg(r + 1).arg(q(col.name), raw_val)));
            }
        }
        out.push_back(std::move(values));
    }
    return out;
}

} // namespace yabhu_gui
