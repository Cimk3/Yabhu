#include "schema_dialogs.hpp"
#include "data_page.hpp"
#include <atomic>
#include <thread>

namespace yabhu_gui {

class SqlHighlighter final : public QSyntaxHighlighter {
public:
    explicit SqlHighlighter(QTextDocument* doc) : QSyntaxHighlighter(doc) {
        ThemeManager::instance().subscribe(this, [this](ThemeMode) { rehighlight(); });
    }

    void highlightBlock(const QString& text) override {
        const auto& pal = ThemeManager::instance().palette();

        QTextCharFormat keyword;
        keyword.setForeground(QColor(pal.sql_keyword));
        keyword.setFontWeight(QFont::Bold);
        static const QRegularExpression kw_re(
            "\\b(SELECT|FROM|WHERE|CREATE|DROP|ALTER|TRUNCATE|TABLE|DATABASE|INDEX|INDEXES|COLUMN|"
            "ADD|MODIFY|CHANGE|RENAME|TO|IF|EXISTS|DEFAULT|AUTO_INCREMENT|AUTOINCREMENT|"
            "INSERT|INTO|VALUES|UPDATE|SET|DELETE|DESCRIBE|DESC|"
            "BEGIN|TRANSACTION|COMMIT|ROLLBACK|JOIN|LEFT|RIGHT|INNER|OUTER|CROSS|ON|"
            "GROUP|BY|HAVING|ORDER|ASC|DESC|LIMIT|OFFSET|AS|AND|OR|NOT|NULL|IS|"
            "PRIMARY|KEY|UNIQUE|FOREIGN|REFERENCES|TRUE|FALSE|SHOW|USE|TABLES|DATABASES|"
            "DISTINCT|IN|BETWEEN|LIKE)\\b",
            QRegularExpression::CaseInsensitiveOption);
        auto matches = kw_re.globalMatch(text);
        while (matches.hasNext()) {
            const auto m = matches.next();
            setFormat(m.capturedStart(), m.capturedLength(), keyword);
        }

        QTextCharFormat func;
        func.setForeground(QColor(pal.sql_function));
        func.setFontWeight(QFont::DemiBold);
        static const QRegularExpression fn_re("\\b(COUNT|SUM|AVG|MIN|MAX|BIGINT|INT|INTEGER|SMALLINT|TINYINT|DOUBLE|REAL|FLOAT|DECIMAL|NUMERIC|VARCHAR|CHAR|TEXT|BOOLEAN|BOOL|DATE|DATETIME|TIMESTAMP|BLOB|BINARY|VARBINARY|JSON)\\b", QRegularExpression::CaseInsensitiveOption);
        matches = fn_re.globalMatch(text);
        while (matches.hasNext()) {
            const auto m = matches.next();
            setFormat(m.capturedStart(), m.capturedLength(), func);
        }

        QTextCharFormat num;
        num.setForeground(QColor(pal.sql_number));
        static const QRegularExpression num_re("\\b\\d+(\\.\\d+)?\\b");
        matches = num_re.globalMatch(text);
        while (matches.hasNext()) {
            const auto m = matches.next();
            setFormat(m.capturedStart(), m.capturedLength(), num);
        }

        QTextCharFormat literal;
        literal.setForeground(QColor(pal.sql_string));
        static const QRegularExpression str_re("'([^']|'')*'");
        matches = str_re.globalMatch(text);
        while (matches.hasNext()) {
            const auto m = matches.next();
            setFormat(m.capturedStart(), m.capturedLength(), literal);
        }

        const int comment = text.indexOf("--");
        if (comment >= 0) {
            QTextCharFormat style;
            style.setForeground(QColor(pal.sql_comment));
            style.setFontItalic(true);
            setFormat(comment, text.size() - comment, style);
        }
    }
};

class SqlEditor final : public QPlainTextEdit {
public:
    explicit SqlEditor(QWidget* parent = nullptr) : QPlainTextEdit(parent) {
        setFont(monospace_font(10));
        setTabStopDistance(fontMetrics().horizontalAdvance(' ') * 4);
        gutter_ = new Gutter(this);

        connect(this, &QPlainTextEdit::blockCountChanged, this, [this](int) { update_gutter_width(); });
        connect(this, &QPlainTextEdit::updateRequest, this, [this](const QRect& rect, int dy) {
            if (dy) gutter_->scroll(0, dy);
            else gutter_->update(0, rect.y(), gutter_->width(), rect.height());
            if (rect.contains(viewport()->rect())) update_gutter_width();
        });
        connect(this, &QPlainTextEdit::cursorPositionChanged, this, [this] { highlight_current_line(); });

        ThemeManager::instance().subscribe(this, [this](ThemeMode) {
            highlight_current_line();
            gutter_->update();
        });

        update_gutter_width();
        highlight_current_line();
    }

protected:
    void resizeEvent(QResizeEvent* event) override {
        QPlainTextEdit::resizeEvent(event);
        const QRect cr = contentsRect();
        gutter_->setGeometry(QRect(cr.left(), cr.top(), gutter_width(), cr.height()));
    }

private:
    class Gutter final : public QWidget {
    public:
        explicit Gutter(SqlEditor* editor) : QWidget(editor), editor_(editor) {}
        QSize sizeHint() const override { return {editor_->gutter_width(), 0}; }
    protected:
        void paintEvent(QPaintEvent* event) override { editor_->paint_gutter(event); }
    private:
        SqlEditor* editor_;
    };

    Gutter* gutter_{nullptr};

    int gutter_width() const {
        int digits = 2;
        int max_block = std::max(1, blockCount());
        while (max_block >= 100) { max_block /= 10; ++digits; }
        return 18 + fontMetrics().horizontalAdvance(QLatin1Char('9')) * digits;
    }

    void update_gutter_width() {
        setViewportMargins(gutter_width(), 0, 0, 0);
    }

    void highlight_current_line() {
        QList<QTextEdit::ExtraSelection> selections;
        if (!isReadOnly()) {
            QTextEdit::ExtraSelection sel;
            sel.format.setBackground(QColor(ThemeManager::instance().palette().sql_current_line));
            sel.format.setProperty(QTextFormat::FullWidthSelection, true);
            sel.cursor = textCursor();
            sel.cursor.clearSelection();
            selections.append(sel);
        }
        setExtraSelections(selections);
    }

    void paint_gutter(QPaintEvent* event) {
        const auto& pal = ThemeManager::instance().palette();
        QPainter painter(gutter_);
        painter.fillRect(event->rect(), QColor(pal.gutter_bg));
        painter.setPen(QColor(pal.divider));
        painter.drawLine(gutter_->width() - 1, event->rect().top(), gutter_->width() - 1, event->rect().bottom());

        QTextBlock block = firstVisibleBlock();
        int number = block.blockNumber();
        int top = qRound(blockBoundingGeometry(block).translated(contentOffset()).top());
        int bottom = top + qRound(blockBoundingRect(block).height());
        const int cur_block = textCursor().blockNumber();

        painter.setFont(font());
        while (block.isValid() && top <= event->rect().bottom()) {
            if (block.isVisible() && bottom >= event->rect().top()) {
                painter.setPen(QColor(number == cur_block ? pal.accent : pal.gutter_text));
                painter.drawText(0, top, gutter_->width() - 8, fontMetrics().height(), Qt::AlignRight | Qt::AlignVCenter, QString::number(number + 1));
            }
            block = block.next();
            top = bottom;
            bottom = top + qRound(blockBoundingRect(block).height());
            ++number;
        }
    }
};

struct TaskOutput {
    Catalog catalog;
    std::vector<yabhu::QueryResult> results;
    std::optional<yabhu::TablePage> page;
    std::optional<yabhu::QueryResult> export_data;
    std::optional<std::pair<std::string, std::string>> renamed_table;
    QString message;
};

class MainWindow final : public QMainWindow {
public:
    explicit MainWindow(QString root, yabhu::EncryptionConfig encryption = {})
        : pending_encryption_(std::move(encryption)) {
        setObjectName("mainWindow");
        setWindowTitle(QStringLiteral("Yabhu · 数据库工作台"));
        resize(1360, 860);
        setMinimumSize(980, 620);
        build_ui();
        apply_theme_visuals();
        ThemeManager::instance().subscribe(this, [this](ThemeMode) { apply_theme_visuals(); });
        open_engine(root);
    }

    ~MainWindow() override {
        cancel_ = true;
        if (worker_.joinable()) worker_.join();
    }

protected:
    void showEvent(QShowEvent* event) override {
        QMainWindow::showEvent(event);
        apply_windows_titlebar_theme(this, ThemeManager::instance().mode());
    }

    void closeEvent(QCloseEvent* event) override {
        if (running_) {
            closing_ = true;
            cancel_ = true;
            event->ignore();
            status_->setText(QStringLiteral("正在完成当前操作，随后关闭…"));
        } else {
            QMainWindow::closeEvent(event);
        }
    }

private:
    std::unique_ptr<yabhu::Engine> engine_;
    std::unique_ptr<yabhu::Session> session_;
    yabhu::EncryptionConfig pending_encryption_;
    Catalog catalog_;
    std::thread worker_;
    std::atomic_bool cancel_{false};
    bool running_{false}, closing_{false};

    QToolBar* toolbar_{nullptr};
    QAction *choose_dir_{nullptr}, *new_db_{nullptr}, *new_table_{nullptr}, *refresh_{nullptr}, *encrypt_act_{nullptr};
    QAction *begin_{nullptr}, *commit_{nullptr}, *rollback_{nullptr};
    QAction *show_sql_{nullptr}, *stop_{nullptr}, *toggle_theme_{nullptr}, *tx_badge_action_{nullptr};
    QAction *menu_theme_action_{nullptr}, *menu_log_action_{nullptr};
    QComboBox* databases_{nullptr};
    QLabel *tx_badge_{nullptr}, *brand_icon_{nullptr};

    QLineEdit* tree_search_{nullptr};
    QLabel* sidebar_count_{nullptr};
    QTreeWidget* tree_{nullptr};

    QTabWidget *workspace_{nullptr}, *sql_results_{nullptr};
    QWidget *home_{nullptr}, *sql_workbench_{nullptr};
    QLabel *home_root_label_{nullptr}, *stat_db_{nullptr}, *stat_tables_{nullptr}, *stat_tx_{nullptr}, *stat_enc_{nullptr};
    QPushButton *home_card_db_{nullptr}, *home_card_table_{nullptr}, *home_card_sql_{nullptr};
    QPushButton *execute_sql_btn_{nullptr}, *open_sql_btn_{nullptr}, *save_sql_btn_{nullptr}, *clear_sql_btn_{nullptr};
    QPlainTextEdit *editor_{nullptr}, *messages_{nullptr};
    QWidget *log_panel_{nullptr};
    QPushButton *log_clear_btn_{nullptr}, *log_toggle_btn_{nullptr};
    QLabel *log_icon_lbl_{nullptr};
    QLabel *status_{nullptr}, *status_dot_{nullptr}, *status_root_{nullptr};
    bool log_collapsed_{false};

    void build_ui() {
        // ==================== Menu Bar ====================
        auto* file_menu = menuBar()->addMenu(QStringLiteral("文件"));
        auto* open_dir_act = file_menu->addAction(QStringLiteral("打开数据目录…"));
        connect(open_dir_act, &QAction::triggered, this, [this] { pick_directory(); });
        auto* new_db_act = file_menu->addAction(QStringLiteral("新建数据库…"));
        connect(new_db_act, &QAction::triggered, this, [this] { create_database(); });
        auto* enc_menu_act = file_menu->addAction(QStringLiteral("存储加密设置…"));
        connect(enc_menu_act, &QAction::triggered, this, [this] { configure_encryption(); });
        file_menu->addSeparator();
        auto* open_sql_act = file_menu->addAction(QStringLiteral("打开 SQL 文件…"));
        connect(open_sql_act, &QAction::triggered, this, [this] { open_sql_file(); });
        auto* save_sql_act = file_menu->addAction(QStringLiteral("保存 SQL 文件…"));
        connect(save_sql_act, &QAction::triggered, this, [this] { save_sql_file(); });
        file_menu->addSeparator();
        auto* quit = file_menu->addAction(QStringLiteral("退出"));
        quit->setShortcut(QKeySequence::Quit);
        connect(quit, &QAction::triggered, this, &QMainWindow::close);

        auto* view_menu = menuBar()->addMenu(QStringLiteral("视图"));
        menu_theme_action_ = view_menu->addAction(QStringLiteral("切换深色 / 浅色模式"));
        menu_theme_action_->setShortcut(QKeySequence("Ctrl+Shift+T"));
        connect(menu_theme_action_, &QAction::triggered, this, [] { ThemeManager::instance().toggle(); });
        menu_log_action_ = view_menu->addAction(QStringLiteral("展开 / 收起操作日志"));
        connect(menu_log_action_, &QAction::triggered, this, [this] { toggle_log_panel(); });

        auto* help_menu = menuBar()->addMenu(QStringLiteral("帮助"));
        auto* about = help_menu->addAction(QStringLiteral("关于 Yabhu"));
        connect(about, &QAction::triggered, this, [this] {
            QMessageBox::about(this, QStringLiteral("关于 Yabhu"),
                QStringLiteral("Yabhu 1.1.0 关系数据库工作台\n\n"
                               "支持 10 种字段类型（BIGINT/DOUBLE/DECIMAL/VARCHAR/TEXT/BOOLEAN/DATE/DATETIME/BLOB/JSON）、\n"
                               "可视化修改表结构、CSV 导入导出，以及明文 / 硬编码密钥 / 口令 AES-256-GCM 存储加密。"));
        });

        // ==================== Top Modern Toolbar ====================
        toolbar_ = addToolBar(QStringLiteral("数据库操作"));
        toolbar_->setMovable(false);
        toolbar_->setFloatable(false);
        toolbar_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        toolbar_->setIconSize(QSize(16, 16));

        // Brand badge
        auto* brand = new QWidget(this);
        auto* brand_lay = new QHBoxLayout(brand);
        brand_lay->setContentsMargins(4, 0, 10, 0);
        brand_lay->setSpacing(8);
        brand_icon_ = new QLabel(brand);
        brand_icon_->setFixedSize(24, 24);
        auto* brand_text = new QLabel("Yabhu", brand);
        QFont bf = brand_text->font();
        bf.setPointSize(11);
        bf.setWeight(QFont::Bold);
        brand_text->setFont(bf);
        brand_lay->addWidget(brand_icon_);
        brand_lay->addWidget(brand_text);
        toolbar_->addWidget(brand);
        toolbar_->addSeparator();

        auto add_act = [&](QString text, QString id, std::function<void()> fn) {
            auto* a = toolbar_->addAction(text);
            a->setObjectName(id);
            connect(a, &QAction::triggered, this, fn);
            return a;
        };

        choose_dir_ = add_act(QStringLiteral("数据目录"), "chooseDirectory", [this] { pick_directory(); });
        new_db_ = add_act(QStringLiteral("新建数据库"), "newDatabase", [this] { create_database(); });

        databases_ = new QComboBox(this);
        databases_->setObjectName("databaseSelector");
        databases_->setMinimumWidth(142);
        databases_->setMaximumWidth(200);
        databases_->setToolTip(QStringLiteral("当前选中的数据库"));
        toolbar_->addWidget(databases_);
        connect(databases_, &QComboBox::currentTextChanged, this, [this](const QString& value) {
            if (!running_ && !value.isEmpty()) use_database(utf8(value));
        });

        new_table_ = add_act(QStringLiteral("新建表"), "newTable", [this] { create_table(); });
        refresh_ = add_act(QStringLiteral("刷新"), "refreshCatalog", [this] { run_task(QStringLiteral("刷新对象"), [](TaskOutput&) {}, {}, true); });
        encrypt_act_ = add_act(QStringLiteral("加密设置"), "encryptionSettings", [this] { configure_encryption(); });
        toolbar_->addSeparator();

        begin_ = add_act(QStringLiteral("开始事务"), "beginTransaction", [this] { transaction("BEGIN"); });
        commit_ = add_act(QStringLiteral("提交"), "commitTransaction", [this] { transaction("COMMIT"); });
        rollback_ = add_act(QStringLiteral("回滚"), "rollbackTransaction", [this] { transaction("ROLLBACK"); });

        tx_badge_ = new QLabel(QStringLiteral("事务进行中"), this);
        tx_badge_->setProperty("badge", "warning");
        tx_badge_action_ = toolbar_->addWidget(tx_badge_);
        tx_badge_action_->setVisible(false);
        toolbar_->addSeparator();

        show_sql_ = add_act(QStringLiteral("SQL"), "showSql", [this] { workspace_->setCurrentWidget(sql_workbench_); });
        show_sql_->setToolTip(QStringLiteral("切换到 SQL 工作台"));
        stop_ = add_act(QStringLiteral("停止"), "stopScript", [this] {
            cancel_ = true;
            log(QStringLiteral("已请求停止；当前语句完成后停止后续语句。"));
        });
        stop_->setToolTip(QStringLiteral("停止当前正在执行的 SQL 脚本"));

        auto* spacer = new QWidget(this);
        spacer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        toolbar_->addWidget(spacer);

        toggle_theme_ = add_act(QStringLiteral("深色模式"), "toggleTheme", [] { ThemeManager::instance().toggle(); });
        toggle_theme_->setToolTip(QStringLiteral("切换深色 / 浅色外观（Ctrl+Shift+T）"));

        // ==================== Main Split Layout ====================
        auto* outer = new QSplitter(Qt::Horizontal, this);
        outer->setChildrenCollapsible(false);

        // Left Sidebar Panel
        auto* sidebar = new QWidget(outer);
        sidebar->setObjectName("sidebarPanel");
        sidebar->setMinimumWidth(250);
        sidebar->setMaximumWidth(420);
        auto* side_lay = new QVBoxLayout(sidebar);
        side_lay->setContentsMargins(0, 0, 0, 0);
        side_lay->setSpacing(0);

        auto* side_header = new QWidget(sidebar);
        side_header->setObjectName("sidebarHeader");
        auto* sh_lay = new QVBoxLayout(side_header);
        sh_lay->setContentsMargins(14, 12, 14, 10);
        sh_lay->setSpacing(8);

        auto* title_row = new QHBoxLayout;
        auto* side_title = new QLabel(QStringLiteral("对象浏览器"), side_header);
        QFont stf = side_title->font();
        stf.setWeight(QFont::DemiBold);
        side_title->setFont(stf);
        sidebar_count_ = new QLabel(QStringLiteral("0 表"), side_header);
        sidebar_count_->setProperty("badge", "neutral");
        title_row->addWidget(side_title);
        title_row->addStretch();
        title_row->addWidget(sidebar_count_);
        sh_lay->addLayout(title_row);

        tree_search_ = new QLineEdit(side_header);
        tree_search_->setObjectName("treeSearch");
        tree_search_->setPlaceholderText(QStringLiteral("筛选表或字段…"));
        tree_search_->setClearButtonEnabled(true);
        connect(tree_search_, &QLineEdit::textChanged, this, [this](const QString& qstr) { filter_tree(qstr); });
        sh_lay->addWidget(tree_search_);
        side_lay->addWidget(side_header);

        tree_ = new QTreeWidget(sidebar);
        tree_->setObjectName("objectTree");
        tree_->setHeaderHidden(true);
        tree_->setIndentation(18);
        tree_->setAnimated(true);
        tree_->setIconSize(QSize(16, 16));
        tree_->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(tree_, &QTreeWidget::customContextMenuRequested, this, [this](QPoint point) { context_menu(point); });
        connect(tree_, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* item, int) {
            const auto kind = item->data(0, Qt::UserRole).toString();
            if (kind == "table") open_table(utf8(item->data(0, Qt::UserRole + 1).toString()));
            else if (kind == "database") use_database(utf8(item->data(0, Qt::UserRole + 1).toString()));
        });
        side_lay->addWidget(tree_, 1);

        // Right Workspace + Log Splitter
        auto* right = new QSplitter(Qt::Vertical, outer);
        right->setChildrenCollapsible(false);

        workspace_ = new QTabWidget(right);
        workspace_->setObjectName("workspace");
        workspace_->setTabsClosable(true);
        workspace_->setDocumentMode(true);
        workspace_->setIconSize(QSize(15, 15));

        build_home_tab();
        build_sql_tab();

        for (int i = 0; i < 2; ++i) {
            workspace_->tabBar()->setTabButton(i, QTabBar::RightSide, nullptr);
            workspace_->tabBar()->setTabButton(i, QTabBar::LeftSide, nullptr);
        }
        workspace_->setCurrentWidget(home_);

        connect(workspace_, &QTabWidget::tabCloseRequested, this, [this](int index) {
            if (index < 2 || running_) return;
            auto* w = workspace_->widget(index);
            workspace_->removeTab(index);
            w->deleteLater();
        });
        connect(workspace_, &QTabWidget::currentChanged, this, [this] {
            auto* page = dynamic_cast<DataPage*>(workspace_->currentWidget());
            if (page && page->stale() && !running_) refresh_page(page);
        });

        // Bottom Operation Log Panel
        log_panel_ = new QWidget(right);
        log_panel_->setObjectName("logPanel");
        auto* log_lay = new QVBoxLayout(log_panel_);
        log_lay->setContentsMargins(0, 0, 0, 0);
        log_lay->setSpacing(0);

        auto* log_header = new QWidget(log_panel_);
        log_header->setObjectName("logHeader");
        log_header->setFixedHeight(32);
        auto* lh_lay = new QHBoxLayout(log_header);
        lh_lay->setContentsMargins(12, 0, 8, 0);
        lh_lay->setSpacing(6);

        log_icon_lbl_ = new QLabel(log_header);
        log_icon_lbl_->setFixedSize(16, 16);
        auto* log_title = new QLabel(QStringLiteral("操作日志"), log_header);
        log_title->setProperty("sectionTitle", true);
        lh_lay->addWidget(log_icon_lbl_);
        lh_lay->addWidget(log_title);
        lh_lay->addStretch();

        log_clear_btn_ = new QPushButton(QStringLiteral("清空"), log_header);
        set_button_variant(log_clear_btn_, "ghost");
        log_clear_btn_->setIconSize(QSize(13, 13));
        connect(log_clear_btn_, &QPushButton::clicked, this, [this] { messages_->clear(); });

        log_toggle_btn_ = new QPushButton(QStringLiteral("收起"), log_header);
        set_button_variant(log_toggle_btn_, "ghost");
        connect(log_toggle_btn_, &QPushButton::clicked, this, [this] { toggle_log_panel(); });

        lh_lay->addWidget(log_clear_btn_);
        lh_lay->addWidget(log_toggle_btn_);
        log_lay->addWidget(log_header);

        messages_ = new QPlainTextEdit(log_panel_);
        messages_->setObjectName("operationMessages");
        messages_->setReadOnly(true);
        messages_->setMaximumBlockCount(1000);
        messages_->setFont(monospace_font(9));
        messages_->setPlaceholderText(QStringLiteral("操作执行结果与提示将显示在这里…"));
        log_lay->addWidget(messages_, 1);
        log_panel_->setMinimumHeight(32);
        log_panel_->setMaximumHeight(260);

        outer->setStretchFactor(0, 0);
        outer->setStretchFactor(1, 1);
        outer->setSizes({270, 1090});
        right->setStretchFactor(0, 1);
        right->setStretchFactor(1, 0);
        right->setSizes({640, 140});
        setCentralWidget(outer);

        // ==================== Modern Status Bar ====================
        status_dot_ = new QLabel(this);
        status_dot_->setFixedSize(8, 8);
        status_ = new QLabel(this);
        status_->setObjectName("operationStatus");
        status_root_ = new QLabel(this);
        status_root_->setProperty("subtle", true);

        statusBar()->setSizeGripEnabled(false);
        statusBar()->addWidget(status_dot_);
        statusBar()->addWidget(status_, 1);
        statusBar()->addPermanentWidget(status_root_);

        set_busy(false);
    }

    void build_home_tab() {
        home_ = new QWidget(workspace_);
        auto* outer_lay = new QVBoxLayout(home_);
        outer_lay->setContentsMargins(0, 0, 0, 0);

        auto* scroll = new QScrollArea(home_);
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);

        auto* container = new QWidget(scroll);
        auto* center_row = new QHBoxLayout(container);
        center_row->setContentsMargins(32, 28, 32, 28);
        center_row->addStretch(1);

        auto* content = new QWidget(container);
        content->setMaximumWidth(860);
        content->setMinimumWidth(560);
        auto* lay = new QVBoxLayout(content);
        lay->setContentsMargins(0, 0, 0, 0);
        lay->setSpacing(20);

        // Hero header
        auto* hero = new QFrame(content);
        hero->setProperty("card", true);
        auto* hero_lay = new QVBoxLayout(hero);
        hero_lay->setContentsMargins(26, 22, 26, 22);
        hero_lay->setSpacing(8);

        auto* title_row = new QHBoxLayout;
        title_row->setSpacing(12);
        auto* hero_logo = new QLabel(hero);
        hero_logo->setPixmap(draw_icon(IconKind::Brand, Qt::white, 36).pixmap(36, 36));
        hero_logo->setFixedSize(36, 36);
        title_row->addWidget(hero_logo);

        auto* title_col = new QVBoxLayout;
        title_col->setSpacing(2);
        auto* title = new QLabel(QStringLiteral("欢迎使用 Yabhu 工作台"), hero);
        QFont tf = title->font();
        tf.setPointSize(17);
        tf.setWeight(QFont::Bold);
        title->setFont(tf);
        auto* subtitle = new QLabel(QStringLiteral("轻量、直观的关系数据库可视化管理与 SQL 查询环境"), hero);
        subtitle->setProperty("muted", true);
        title_col->addWidget(title);
        title_col->addWidget(subtitle);
        title_row->addLayout(title_col, 1);
        hero_lay->addLayout(title_row);

        home_root_label_ = new QLabel(QStringLiteral("数据目录：正在加载…"), hero);
        home_root_label_->setProperty("subtle", true);
        home_root_label_->setWordWrap(true);
        hero_lay->addWidget(home_root_label_);
        lay->addWidget(hero);

        // Live overview stat cards
        auto* stats_row = new QHBoxLayout;
        stats_row->setSpacing(14);
        auto make_stat = [&](const QString& label_text, QLabel*& value_out) {
            auto* card = new QFrame(content);
            card->setProperty("card", true);
            auto* cl = new QVBoxLayout(card);
            cl->setContentsMargins(18, 14, 18, 14);
            cl->setSpacing(4);
            auto* lbl = new QLabel(label_text, card);
            lbl->setProperty("muted", true);
            value_out = new QLabel("—", card);
            QFont vf = value_out->font();
            vf.setPointSize(14);
            vf.setWeight(QFont::Bold);
            value_out->setFont(vf);
            cl->addWidget(lbl);
            cl->addWidget(value_out);
            stats_row->addWidget(card, 1);
        };
        make_stat(QStringLiteral("当前数据库"), stat_db_);
        make_stat(QStringLiteral("数据表数量"), stat_tables_);
        make_stat(QStringLiteral("事务状态"), stat_tx_);
        make_stat(QStringLiteral("存储加密"), stat_enc_);
        lay->addLayout(stats_row);

        // Quick action cards
        auto* quick_lbl = new QLabel(QStringLiteral("快速开始"), content);
        quick_lbl->setProperty("sectionTitle", true);
        lay->addWidget(quick_lbl);

        auto* actions_row = new QHBoxLayout;
        actions_row->setSpacing(14);
        auto make_action_card = [&](const QString& heading, const QString& desc, std::function<void()> on_click) {
            auto* btn = new QPushButton(heading + "\n" + desc, content);
            set_button_variant(btn, "card");
            btn->setMinimumHeight(82);
            btn->setIconSize(QSize(24, 24));
            btn->setCursor(Qt::PointingHandCursor);
            connect(btn, &QPushButton::clicked, this, on_click);
            actions_row->addWidget(btn, 1);
            return btn;
        };
        home_card_db_ = make_action_card(QStringLiteral("新建数据库"), QStringLiteral("创建隔离的数据空间并自动切换"), [this] { create_database(); });
        home_card_table_ = make_action_card(QStringLiteral("新建数据表"), QStringLiteral("可视化定义字段、自增、默认值与外键"), [this] { create_table(); });
        home_card_sql_ = make_action_card(QStringLiteral("打开 SQL 工作台"), QStringLiteral("编写语法高亮 SQL、打开脚本并导出结果"), [this] { workspace_->setCurrentWidget(sql_workbench_); });
        lay->addLayout(actions_row);

        // Usage workflow guide card
        auto* guide = new QFrame(content);
        guide->setProperty("subtleCard", true);
        auto* gl = new QVBoxLayout(guide);
        gl->setContentsMargins(20, 16, 20, 16);
        gl->setSpacing(8);
        auto* gtitle = new QLabel(QStringLiteral("常用操作指引"), guide);
        gtitle->setProperty("sectionTitle", true);
        gl->addWidget(gtitle);

        const QStringList steps = {
            QStringLiteral("1. 新建或从顶部下拉框选择数据库，左侧对象浏览器会实时展示所有表、字段、外键与索引。"),
            QStringLiteral("2. 点击「新建表」或右键已有表选择「设计表（修改结构）」，即可可视化增删改字段、调整默认值与自增列。"),
            QStringLiteral("3. 双击左侧表名进入数据页，支持记录增删改、模糊/多条件筛选、排序、分页、Ctrl+C 复制与 CSV 导入/整表导出。"),
            QStringLiteral("4. 右键数据表可快速修改结构、管理 B+ 树索引、重命名、清空数据或生成 SELECT 查询语句。")
        };
        for (const auto& s : steps) {
            auto* lbl = new QLabel(s, guide);
            lbl->setProperty("muted", true);
            lbl->setWordWrap(true);
            gl->addWidget(lbl);
        }
        lay->addWidget(guide);
        lay->addStretch(1);

        center_row->addWidget(content, 8);
        center_row->addStretch(1);
        scroll->setWidget(container);
        outer_lay->addWidget(scroll);

        workspace_->addTab(home_, QStringLiteral("开始"));
    }

    void build_sql_tab() {
        sql_workbench_ = new QWidget(workspace_);
        auto* sql_layout = new QVBoxLayout(sql_workbench_);
        sql_layout->setContentsMargins(16, 14, 16, 12);
        sql_layout->setSpacing(10);

        auto* bar_card = new QFrame(sql_workbench_);
        bar_card->setProperty("card", true);
        auto* sql_bar = new QHBoxLayout(bar_card);
        sql_bar->setContentsMargins(12, 8, 12, 8);
        sql_bar->setSpacing(8);

        execute_sql_btn_ = new QPushButton(QStringLiteral("执行 SQL（F5）"), bar_card);
        execute_sql_btn_->setObjectName("executeSql");
        set_button_variant(execute_sql_btn_, "primary");
        execute_sql_btn_->setIconSize(QSize(14, 14));
        sql_bar->addWidget(execute_sql_btn_);

        open_sql_btn_ = new QPushButton(QStringLiteral("打开文件"), bar_card);
        open_sql_btn_->setObjectName("openSqlFile");
        open_sql_btn_->setIconSize(QSize(14, 14));
        connect(open_sql_btn_, &QPushButton::clicked, this, [this] { open_sql_file(); });
        sql_bar->addWidget(open_sql_btn_);

        save_sql_btn_ = new QPushButton(QStringLiteral("保存文件"), bar_card);
        save_sql_btn_->setObjectName("saveSqlFile");
        save_sql_btn_->setIconSize(QSize(14, 14));
        connect(save_sql_btn_, &QPushButton::clicked, this, [this] { save_sql_file(); });
        sql_bar->addWidget(save_sql_btn_);

        clear_sql_btn_ = new QPushButton(QStringLiteral("清空"), bar_card);
        clear_sql_btn_->setIconSize(QSize(14, 14));
        connect(clear_sql_btn_, &QPushButton::clicked, this, [this] { editor_->clear(); });
        sql_bar->addWidget(clear_sql_btn_);

        auto* hint = new QLabel(QStringLiteral("选中部分文本时仅执行选区；结果表支持 Ctrl+C 复制与 CSV 导出。"), bar_card);
        hint->setProperty("muted", true);
        sql_bar->addWidget(hint);
        sql_bar->addStretch();
        sql_layout->addWidget(bar_card);

        auto* splitter = new QSplitter(Qt::Vertical, sql_workbench_);
        splitter->setChildrenCollapsible(false);

        editor_ = new SqlEditor(splitter);
        editor_->setObjectName("sqlEditor");
        editor_->setPlaceholderText(QStringLiteral("-- 在此输入 SQL 查询或 DDL/DML 脚本，按 F5 执行\n-- 支持 ALTER TABLE、LIKE、IN、BETWEEN、DISTINCT、TRUNCATE 等"));
        new SqlHighlighter(editor_->document());

        sql_results_ = new QTabWidget(splitter);
        sql_results_->setObjectName("sqlResults");
        sql_results_->setTabsClosable(true);
        connect(sql_results_, &QTabWidget::tabCloseRequested, this, [this](int index) {
            auto* w = sql_results_->widget(index);
            sql_results_->removeTab(index);
            w->deleteLater();
        });

        splitter->setStretchFactor(0, 3);
        splitter->setStretchFactor(1, 4);
        sql_layout->addWidget(splitter, 1);

        connect(execute_sql_btn_, &QPushButton::clicked, this, [this] { execute_sql(); });
        auto* shortcut = new QShortcut(QKeySequence("F5"), this);
        connect(shortcut, &QShortcut::activated, this, [this] { execute_sql(); });

        workspace_->addTab(sql_workbench_, QStringLiteral("SQL 工作台"));
    }

    void open_sql_file() {
        const auto path = QFileDialog::getOpenFileName(this, QStringLiteral("打开 SQL 文件"), QDir::homePath(), "SQL (*.sql);;All (*.*)");
        if (path.isEmpty()) return;
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            QMessageBox::warning(this, QStringLiteral("打开失败"), file.errorString());
            return;
        }
        editor_->setPlainText(QString::fromUtf8(file.readAll()));
        workspace_->setCurrentWidget(sql_workbench_);
        log(QStringLiteral("已打开 SQL 文件：") + path);
    }

    void save_sql_file() {
        const auto path = QFileDialog::getSaveFileName(this, QStringLiteral("保存 SQL 文件"), QDir::homePath() + "/query.sql", "SQL (*.sql)");
        if (path.isEmpty()) return;
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            QMessageBox::warning(this, QStringLiteral("保存失败"), file.errorString());
            return;
        }
        const auto bytes = editor_->toPlainText().toUtf8();
        if (file.write(bytes) != bytes.size()) {
            QMessageBox::warning(this, QStringLiteral("保存失败"), QStringLiteral("写入不完整。"));
            return;
        }
        log(QStringLiteral("已保存 SQL 文件：") + path);
    }

    void toggle_log_panel() {
        log_collapsed_ = !log_collapsed_;
        messages_->setVisible(!log_collapsed_);
        log_toggle_btn_->setText(log_collapsed_ ? QStringLiteral("展开") : QStringLiteral("收起"));
        log_panel_->setMaximumHeight(log_collapsed_ ? 32 : 260);
    }

    void filter_tree(const QString& query) {
        const QString qstr = query.trimmed().toLower();
        for (int i = 0; i < tree_->topLevelItemCount(); ++i) {
            auto* db_item = tree_->topLevelItem(i);
            bool any_table_visible = false;
            for (int j = 0; j < db_item->childCount(); ++j) {
                auto* tbl_item = db_item->child(j);
                bool match = qstr.isEmpty() || tbl_item->text(0).toLower().contains(qstr);
                if (!match) {
                    for (int k = 0; k < tbl_item->childCount(); ++k) {
                        if (tbl_item->child(k)->text(0).toLower().contains(qstr)) { match = true; break; }
                    }
                }
                tbl_item->setHidden(!match);
                any_table_visible = any_table_visible || match;
            }
            const bool db_match = qstr.isEmpty() || db_item->text(0).toLower().contains(qstr) || any_table_visible;
            db_item->setHidden(!db_match);
        }
    }

    void update_status_indicator() {
        const auto& pal = ThemeManager::instance().palette();
        QString dot_color = pal.success;
        if (running_) dot_color = pal.accent;
        else if (catalog_.transaction) dot_color = pal.warning;
        else if (catalog_.current.empty()) dot_color = pal.text_muted;
        status_dot_->setStyleSheet(QString("background-color: %1; border-radius: 4px;").arg(dot_color));
    }

    void apply_theme_visuals() {
        auto& tm = ThemeManager::instance();
        const auto& pal = tm.palette();

        brand_icon_->setPixmap(draw_icon(IconKind::Brand, Qt::white, 24).pixmap(24, 24));
        choose_dir_->setIcon(tm.icon(IconKind::Folder, 16));
        new_db_->setIcon(tm.icon(IconKind::DatabasePlus, 16));
        new_table_->setIcon(tm.icon_colored(IconKind::TablePlus, pal.accent, 16));
        refresh_->setIcon(tm.icon(IconKind::Refresh, 16));
        encrypt_act_->setIcon(tm.icon_colored(IconKind::Key, pal.warning, 16));
        begin_->setIcon(tm.icon(IconKind::Play, 15));
        commit_->setIcon(tm.icon_colored(IconKind::Check, pal.success, 16));
        rollback_->setIcon(tm.icon_colored(IconKind::Undo, pal.warning, 16));
        show_sql_->setIcon(tm.icon(IconKind::Terminal, 16));
        stop_->setIcon(tm.icon_colored(IconKind::Stop, pal.danger, 14));

        if (tm.is_dark()) {
            toggle_theme_->setIcon(tm.icon_colored(IconKind::Sun, pal.warning, 16));
            toggle_theme_->setText(QStringLiteral("浅色模式"));
            menu_theme_action_->setText(QStringLiteral("切换到浅色模式"));
        } else {
            toggle_theme_->setIcon(tm.icon_colored(IconKind::Moon, pal.accent, 16));
            toggle_theme_->setText(QStringLiteral("深色模式"));
            menu_theme_action_->setText(QStringLiteral("切换到深色模式"));
        }

        workspace_->setTabIcon(0, tm.icon_colored(IconKind::Sparkles, pal.accent, 15));
        workspace_->setTabIcon(1, tm.icon(IconKind::Terminal, 15));
        for (int i = 2; i < workspace_->count(); ++i) {
            workspace_->setTabIcon(i, tm.icon_colored(IconKind::Table, pal.accent, 15));
        }

        home_card_db_->setIcon(tm.icon_colored(IconKind::DatabasePlus, pal.accent, 24));
        home_card_table_->setIcon(tm.icon_colored(IconKind::TablePlus, pal.success, 24));
        home_card_sql_->setIcon(tm.icon_colored(IconKind::Terminal, pal.sql_function, 24));

        execute_sql_btn_->setIcon(tm.icon_colored(IconKind::Play, "#FFFFFF", 14));
        open_sql_btn_->setIcon(tm.icon(IconKind::Folder, 14));
        save_sql_btn_->setIcon(tm.icon(IconKind::Save, 14));
        clear_sql_btn_->setIcon(tm.icon(IconKind::ClearLog, 14));

        log_icon_lbl_->setPixmap(tm.icon(IconKind::PanelBottom, 15).pixmap(15, 15));
        log_clear_btn_->setIcon(tm.icon(IconKind::ClearLog, 13));

        refresh_tree_icons();
        update_status_indicator();
    }

    void refresh_tree_icons() {
        auto& tm = ThemeManager::instance();
        const auto& pal = tm.palette();
        const QIcon db_active = tm.icon_colored(IconKind::Database, pal.accent, 16);
        const QIcon db_idle = tm.icon(IconKind::Database, 16);
        const QIcon tbl_icon = tm.icon_colored(IconKind::Table, pal.accent, 15);
        const QIcon pk_icon = tm.icon_colored(IconKind::Key, pal.warning, 14);
        const QIcon col_icon = tm.icon(IconKind::Column, 14);
        const QIcon idx_icon = tm.icon_colored(IconKind::Index, pal.sql_function, 14);

        for (int i = 0; i < tree_->topLevelItemCount(); ++i) {
            auto* db_item = tree_->topLevelItem(i);
            const bool active = db_item->data(0, Qt::UserRole + 1).toString() == q(catalog_.current);
            db_item->setIcon(0, active ? db_active : db_idle);
            QFont f = db_item->font(0);
            f.setWeight(active ? QFont::Bold : QFont::Normal);
            db_item->setFont(0, f);

            for (int j = 0; j < db_item->childCount(); ++j) {
                auto* tbl = db_item->child(j);
                tbl->setIcon(0, tbl_icon);
                for (int k = 0; k < tbl->childCount(); ++k) {
                    auto* child = tbl->child(k);
                    const QString subkind = child->data(0, Qt::UserRole + 2).toString();
                    if (subkind == "pk") child->setIcon(0, pk_icon);
                    else if (subkind == "index") child->setIcon(0, idx_icon);
                    else child->setIcon(0, col_icon);
                }
            }
        }
    }

    void pick_directory() {
        const auto path = QFileDialog::getExistingDirectory(this, QStringLiteral("选择数据目录"), catalog_.root);
        if (!path.isEmpty()) open_engine(path);
    }

    Catalog collect_catalog() {
        Catalog catalog;
        if (!engine_ || !session_) return catalog;
        catalog.root = q(engine_->data_root().u8string());
        catalog.databases = engine_->list_databases();
        catalog.current = session_->current_database();
        catalog.transaction = session_->in_transaction();
        catalog.encryption_mode = engine_->encryption().mode;
        if (!catalog.current.empty()) {
            for (const auto& table : session_->tables()) {
                catalog.tables.push_back({table, session_->describe(table), session_->indexes(table)});
            }
        }
        return catalog;
    }

    void set_busy(bool busy) {
        running_ = busy;
        setProperty("busy", busy);
        for (auto* a : toolbar_->actions()) {
            if (a != toggle_theme_ && a != tx_badge_action_) a->setEnabled(!busy);
        }
        stop_->setEnabled(busy);
        databases_->setEnabled(!busy);
        workspace_->setEnabled(!busy);
        tree_->setEnabled(!busy);
        for (auto* dialog : findChildren<QDialog*>()) {
            if (auto* form = dynamic_cast<FormDialog*>(dialog)) form->set_busy(busy);
        }
        if (!busy) {
            new_table_->setEnabled(!catalog_.current.empty());
            begin_->setEnabled(!catalog_.current.empty() && !catalog_.transaction);
            commit_->setEnabled(catalog_.transaction);
            rollback_->setEnabled(catalog_.transaction);
        }
        update_status_indicator();
    }

    bool run_task(QString label, std::function<void(TaskOutput&)> operation,
                  std::function<void(const TaskOutput&, const QString&)> done = {}, bool reload = false) {
        if (running_ || closing_) return false;
        if (worker_.joinable()) worker_.join();
        set_busy(true);
        cancel_ = false;
        status_->setText(label + QStringLiteral("…"));
        QPointer<MainWindow> self(this);
        worker_ = std::thread([this, self, label, operation = std::move(operation), done = std::move(done), reload]() mutable {
            TaskOutput output;
            QString error;
            try { operation(output); } catch (const std::exception& e) { error = friendly_error(q(e.what())); }
            try { output.catalog = collect_catalog(); } catch (const std::exception& e) { error += "\n" + friendly_error(q(e.what())); }
            QMetaObject::invokeMethod(this, [self, output = std::move(output), error, label, done = std::move(done), reload]() mutable {
                if (!self) return;
                if (self->worker_.joinable()) self->worker_.join();
                self->apply_catalog(output.catalog, output.renamed_table);
                self->set_busy(false);
                for (auto& result : output.results) {
                    if (result.message.find("committed to WAL") != std::string::npos) {
                        self->log(QStringLiteral("已提交，但快照暂未更新，请检查磁盘空间和目录权限。\n") + q(result.message));
                    }
                }
                self->log(error.isEmpty() ? (output.message.isEmpty() ? label + QStringLiteral("完成") : output.message) : error);
                self->status_->setText(self->catalog_.current.empty()
                                           ? QStringLiteral("未选择数据库")
                                           : QStringLiteral("当前库：") + q(self->catalog_.current) +
                                                 (self->catalog_.transaction ? QStringLiteral(" · 事务进行中") : QStringLiteral(" · 就绪")));
                self->update_status_indicator();
                const bool changed = reload && (error.isEmpty() || !output.results.empty());
                if (changed) {
                    for (int i = 2; i < self->workspace_->count(); ++i) {
                        if (auto* page = dynamic_cast<DataPage*>(self->workspace_->widget(i))) page->mark_stale();
                    }
                }
                if (done) done(output, error);
                if (self->closing_) { self->close(); return; }
                if (changed && !self->running_) {
                    if (auto* page = dynamic_cast<DataPage*>(self->workspace_->currentWidget())) self->refresh_page(page);
                }
            }, Qt::QueuedConnection);
        });
        return true;
    }

    void apply_catalog(const Catalog& catalog, const std::optional<std::pair<std::string, std::string>>& renamed = std::nullopt) {
        const bool switched = catalog_.root != catalog.root || catalog_.current != catalog.current;
        catalog_ = catalog;
        for (int i = workspace_->count() - 1; i >= 2; --i) {
            if (auto* page = dynamic_cast<DataPage*>(workspace_->widget(i))) {
                std::string target_name = page->meta().name;
                if (!switched && renamed && renamed->first == target_name) {
                    target_name = renamed->second;
                    workspace_->setTabText(i, q(target_name));
                }
                const TableMeta* latest = nullptr;
                for (const auto& t : catalog_.tables) if (t.name == target_name) { latest = &t; break; }
                if (switched || !latest) {
                    workspace_->removeTab(i);
                    page->deleteLater();
                } else {
                    page->sync_schema(*latest);
                }
            }
        }
        {
            QSignalBlocker blocker(databases_);
            databases_->clear();
            for (const auto& database : catalog_.databases) databases_->addItem(q(database));
            databases_->setCurrentIndex(databases_->findText(q(catalog_.current)));
        }

        tx_badge_action_->setVisible(catalog_.transaction);
        sidebar_count_->setText(QStringLiteral("%1 表").arg(catalog_.tables.size()));
        home_root_label_->setText(QStringLiteral("数据目录：%1").arg(catalog_.root.isEmpty() ? QStringLiteral("未打开") : catalog_.root));
        status_root_->setText(catalog_.root.isEmpty() ? QString() : QStringLiteral("目录：%1").arg(catalog_.root));
        stat_db_->setText(catalog_.current.empty() ? QStringLiteral("未选择") : q(catalog_.current));
        stat_tables_->setText(QString::number(catalog_.tables.size()));
        stat_tx_->setText(catalog_.transaction ? QStringLiteral("事务进行中") : QStringLiteral("自动提交"));
        stat_enc_->setText(encryption_mode_label(catalog_.encryption_mode));

        tree_->clear();
        for (const auto& database : catalog_.databases) {
            auto* db = new QTreeWidgetItem(tree_, {q(database)});
            db->setData(0, Qt::UserRole, "database");
            db->setData(0, Qt::UserRole + 1, q(database));
            if (database != catalog_.current) continue;
            for (const auto& table : catalog_.tables) {
                auto* node = new QTreeWidgetItem(db, {q(table.name)});
                node->setData(0, Qt::UserRole, "table");
                node->setData(0, Qt::UserRole + 1, q(table.name));
                for (const auto& c : table.columns) {
                    QString text = q(c.name) + " · " + column_type_display(c);
                    if (c.primary_key) text += QStringLiteral(" · 主键");
                    if (c.auto_increment) text += QStringLiteral(" · 自增");
                    if (!c.references_table.empty())
                        text += QStringLiteral(" · 外键→") + q(c.references_table + "." + c.references_column);
                    auto* col = new QTreeWidgetItem(node, {text});
                    col->setData(0, Qt::UserRole + 2, c.primary_key ? "pk" : "col");
                }
                for (const auto& index : table.indexes) {
                    auto* idx = new QTreeWidgetItem(node, {QStringLiteral("索引：") + q(index.name)});
                    idx->setData(0, Qt::UserRole + 2, "index");
                }
            }
            db->setExpanded(true);
        }
        refresh_tree_icons();
        if (!tree_search_->text().isEmpty()) filter_tree(tree_search_->text());
    }

    std::optional<TableMeta> table_meta(const std::string& name) const {
        for (const auto& t : catalog_.tables) if (t.name == name) return t;
        return std::nullopt;
    }

    void require_context(const std::string& database) {
        if (!session_ || session_->current_database() != database) {
            throw yabhu::DbError("Database selection changed; reopen the form");
        }
    }

    void open_engine(const QString& path) {
        const auto enc = pending_encryption_;
        run_task(QStringLiteral("打开数据目录"), [this, path, enc](TaskOutput&) {
            if (session_ && session_->in_transaction()) throw yabhu::DbError("Commit or rollback the transaction before changing directory");
            if (engine_ && std::filesystem::weakly_canonical(std::filesystem::u8path(utf8(path))) == engine_->data_root()) return;
            auto engine = std::make_unique<yabhu::Engine>(std::filesystem::u8path(utf8(path)), enc);
            auto session = std::make_unique<yabhu::Session>(*engine);
            const auto databases = engine->list_databases();
            if (!databases.empty()) {
                try { session->execute("USE " + databases.front()); }
                catch (const std::exception&) {
                    // Encrypted database cannot be auto-opened until user sets key/mode; keep engine open.
                    session_.reset();
                    engine_ = std::move(engine);
                    session_ = std::move(session);
                    throw;
                }
            }
            session_.reset();
            engine_ = std::move(engine);
            session_ = std::move(session);
        });
    }

    void configure_encryption() {
        if (running_ || !engine_) return;
        const bool has_db = !catalog_.current.empty();
        auto* dialog = new EncryptionDialog(catalog_.encryption_mode, has_db, this);
        QPointer<EncryptionDialog> guard(dialog);
        const auto current_db = catalog_.current;
        dialog->on_apply = [this, guard, current_db](yabhu::EncryptionConfig cfg, bool rekey) {
            guard->set_busy(true);
            pending_encryption_ = cfg;
            run_task(rekey ? QStringLiteral("转换数据库加密") : QStringLiteral("更新加密配置"),
                     [this, cfg, rekey, current_db](TaskOutput& out) {
                if (rekey) {
                    require_context(current_db);
                    out.results.push_back(session_->rekey(cfg));
                    out.message = QStringLiteral("已按「%1」重写当前数据库。").arg(encryption_mode_label(cfg.mode));
                } else {
                    engine_->set_encryption(cfg);
                    if (session_->current_database().empty()) {
                        const auto dbs = engine_->list_databases();
                        if (!dbs.empty()) session_->execute("USE " + dbs.front());
                    }
                    out.message = QStringLiteral("已切换加密模式为「%1」。").arg(encryption_mode_label(cfg.mode));
                }
            }, [this, guard](const TaskOutput&, const QString& error) { finish_form(guard, error); }, true);
        };
        dialog->open();
    }

    void use_database(std::string name, std::function<void()> after = {}) {
        if (name == catalog_.current) { if (after) after(); return; }
        run_task(QStringLiteral("选择数据库"), [this, name](TaskOutput&) {
            if (!session_) throw yabhu::DbError("No data directory open");
            session_->execute("USE " + name);
        }, [after](const TaskOutput&, const QString& error) { if (error.isEmpty() && after) after(); });
    }

    template<class Dialog>
    void finish_form(QPointer<Dialog> dialog, const QString& error, bool close = true) {
        if (!dialog) return;
        dialog->set_busy(false);
        if (!error.isEmpty()) dialog->show_error(error);
        else if (close) dialog->accept();
        else dialog->show_error({});
    }

    void create_database() {
        if (running_ || catalog_.root.isEmpty()) { log(QStringLiteral("请先打开可用的数据目录。")); return; }
        auto* dialog = new NameDialog(QStringLiteral("新建数据库"), QStringLiteral("填写数据库名称，例如 school。"), {}, this);
        QPointer<NameDialog> guard(dialog);
        dialog->on_save = [this, guard](const QString& value) {
            guard->set_busy(true);
            const auto name = utf8(value);
            run_task(QStringLiteral("新建数据库"), [this, name](TaskOutput&) {
                if (session_->in_transaction()) throw yabhu::DbError("CREATE DATABASE is not allowed inside a transaction");
                engine_->create_database(name);
                session_->execute("USE " + name);
            }, [this, guard](const TaskOutput&, const QString& error) { finish_form(guard, error); });
        };
        dialog->open();
    }

    void create_table() {
        if (running_ || catalog_.current.empty()) { log(QStringLiteral("请先选择数据库，再新建表。")); return; }
        auto* dialog = new TableSchemaDialog(catalog_.tables, std::nullopt, this);
        QPointer<TableSchemaDialog> guard(dialog);
        const auto database = catalog_.current;
        dialog->on_save = [this, guard, database](std::string name, std::vector<yabhu::Column> columns) {
            guard->set_busy(true);
            run_task(QStringLiteral("新建表"), [this, database, name, columns](TaskOutput& out) {
                require_context(database);
                out.results.push_back(session_->create_table(name, columns));
            }, [this, guard, name](const TaskOutput&, const QString& error) {
                finish_form(guard, error);
                if (error.isEmpty()) open_table(name);
            }, true);
        };
        dialog->open();
    }

    void alter_table(const std::string& name) {
        if (running_) return;
        const auto meta = table_meta(name);
        if (!meta) return;
        auto* dialog = new TableSchemaDialog(catalog_.tables, *meta, this);
        QPointer<TableSchemaDialog> guard(dialog);
        const auto database = catalog_.current;
        dialog->on_alter = [this, guard, database, name](std::string new_name, std::vector<yabhu::ColumnSpec> specs) {
            guard->set_busy(true);
            run_task(QStringLiteral("修改表结构"), [this, database, name, new_name, specs](TaskOutput& out) {
                require_context(database);
                out.results.push_back(session_->alter_table(name, new_name, specs));
                if (new_name != name) out.renamed_table = std::make_pair(name, new_name);
            }, [this, guard](const TaskOutput&, const QString& error) {
                finish_form(guard, error);
            }, true);
        };
        dialog->open();
    }

    void rename_table(const std::string& old_name) {
        if (running_) return;
        auto* dialog = new NameDialog(QStringLiteral("重命名表"),
                                      QStringLiteral("为数据表 %1 输入新的名称。").arg(q(old_name)),
                                      {}, this, q(old_name));
        QPointer<NameDialog> guard(dialog);
        const auto database = catalog_.current;
        dialog->on_save = [this, guard, database, old_name](const QString& value) {
            const auto new_name = utf8(value);
            if (new_name == old_name) { guard->accept(); return; }
            guard->set_busy(true);
            run_task(QStringLiteral("重命名表"), [this, database, old_name, new_name](TaskOutput& out) {
                require_context(database);
                out.results.push_back(session_->rename_table(old_name, new_name));
                out.renamed_table = std::make_pair(old_name, new_name);
            }, [this, guard](const TaskOutput&, const QString& error) { finish_form(guard, error); }, true);
        };
        dialog->open();
    }

    void truncate_table(const std::string& name) {
        if (running_) return;
        if (QMessageBox::question(this, QStringLiteral("清空表数据"),
                                  QStringLiteral("确认清空表 %1 中的所有记录并重置自增计数？此操作仅在事务内可回滚。").arg(q(name)),
                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
        const auto database = catalog_.current;
        run_task(QStringLiteral("清空表数据"), [this, database, name](TaskOutput& out) {
            require_context(database);
            out.results.push_back(session_->truncate_table(name));
        }, {}, true);
    }

    void open_table(const std::string& name) {
        if (running_) return;
        const auto meta = table_meta(name);
        if (!meta) return;
        for (int i = 2; i < workspace_->count(); ++i) {
            if (auto* page = dynamic_cast<DataPage*>(workspace_->widget(i)); page && page->meta().name == name) {
                workspace_->setCurrentIndex(i);
                if (page->stale() && !running_) refresh_page(page);
                return;
            }
        }
        auto* page = new DataPage(*meta, workspace_);
        QPointer<DataPage> guard(page);
        page->on_refresh = [this, guard] { if (guard) refresh_page(guard); };
        page->on_add = [this, guard] { if (guard) edit_record(guard, false); };
        page->on_edit = [this, guard] { if (guard) edit_record(guard, true); };
        page->on_delete = [this, guard] { if (guard) delete_records(guard); };
        page->on_alter = [this, guard] { if (guard) alter_table(guard->meta().name); };
        page->on_import = [this, guard] { if (guard) import_csv_into_table(guard); };
        page->on_export_all = [this, guard] { if (guard) export_full_table_csv(guard); };
        const int index = workspace_->addTab(page, ThemeManager::instance().icon_colored(IconKind::Table, ThemeManager::instance().palette().accent, 15), q(name));
        workspace_->setCurrentIndex(index);
    }

    void import_csv_into_table(DataPage* page) {
        if (running_ || !page) return;
        const auto name = page->meta().name, database = catalog_.current;
        auto* dialog = new ImportCsvDialog(name, page->meta().columns, this);
        QPointer<ImportCsvDialog> guard(dialog);
        dialog->on_import = [this, guard, name, database](std::vector<std::vector<yabhu::Value>> rows) {
            guard->set_busy(true);
            run_task(QStringLiteral("导入 CSV"), [this, name, database, rows = std::move(rows)](TaskOutput& out) {
                require_context(database);
                out.results.push_back(session_->insert_rows(name, rows));
                out.message = QStringLiteral("已成功导入 %1 条记录到表 %2。").arg(rows.size()).arg(q(name));
            }, [this, guard](const TaskOutput&, const QString& error) { finish_form(guard, error); }, true);
        };
        dialog->open();
    }

    void export_full_table_csv(DataPage* page) {
        if (running_ || !page) return;
        const auto name = page->meta().name, database = catalog_.current;
        const auto path = QFileDialog::getSaveFileName(this, QStringLiteral("导出整表 CSV"), QDir::homePath() + "/" + q(name) + ".csv", "CSV (*.csv)");
        if (path.isEmpty()) return;
        run_task(QStringLiteral("导出整表 CSV"), [this, name, database](TaskOutput& out) {
            require_context(database);
            out.export_data = session_->export_table(name);
        }, [this, path, name](const TaskOutput& out, const QString& error) {
            if (!error.isEmpty() || !out.export_data) return;
            QString write_err;
            if (!write_csv_to_path(*out.export_data, path, &write_err)) {
                QMessageBox::warning(this, QStringLiteral("导出失败"), write_err);
            } else {
                log(QStringLiteral("已导出表 %1 共 %2 行到：%3").arg(q(name)).arg(out.export_data->rows.size()).arg(path));
            }
        });
    }

    void refresh_page(DataPage* page) {
        if (running_ || !page) return;
        const auto name = page->meta().name, database = catalog_.current;
        const auto query = page->query;
        QPointer<DataPage> guard(page);
        page->mark_stale();
        run_task(QStringLiteral("加载表数据"), [this, name, database, query](TaskOutput& out) {
            require_context(database);
            out.page = session_->browse_table(name, query);
        }, [guard](const TaskOutput& out, const QString& error) {
            if (!guard) return;
            if (!error.isEmpty()) guard->show_error(error);
            else if (out.page) guard->set_page(*out.page);
        });
    }

    void edit_record(DataPage* page, bool edit) {
        if (running_ || page->stale()) return;
        const auto selected = page->selected_rows();
        if (edit && selected.size() != 1) return;
        const auto row = edit ? std::optional<yabhu::Row>(selected.front()) : std::nullopt;
        const auto database = catalog_.current, name = page->meta().name;
        auto* dialog = new RecordDialog(name, page->page().columns, row, this);
        QPointer<RecordDialog> guard(dialog);
        dialog->on_save = [this, guard, row, database, name](std::vector<yabhu::Value> values) {
            guard->set_busy(true);
            run_task(QStringLiteral("保存记录"), [this, database, name, row, values](TaskOutput& out) {
                require_context(database);
                out.results.push_back(row ? session_->update_row(name, *row, values) : session_->insert_row(name, values));
            }, [this, guard](const TaskOutput&, const QString& error) { finish_form(guard, error); }, true);
        };
        dialog->open();
    }

    void delete_records(DataPage* page) {
        if (running_) return;
        const auto rows = page->selected_rows();
        if (rows.empty()) return;
        const auto name = page->meta().name, database = catalog_.current;
        if (QMessageBox::question(this, QStringLiteral("删除记录"),
                                  QStringLiteral("确认从表 %1 删除选中的 %2 条记录？").arg(q(name)).arg(rows.size()),
                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
        run_task(QStringLiteral("删除记录"), [this, name, database, rows](TaskOutput& out) {
            require_context(database);
            out.results.push_back(session_->delete_rows(name, rows));
        }, {}, true);
    }

    void manage_indexes(const std::string& name) {
        const auto meta = table_meta(name);
        if (!meta || running_) return;
        auto* dialog = new IndexDialog(*meta, this);
        QPointer<IndexDialog> guard(dialog);
        const auto database = catalog_.current;
        auto perform = [this, guard, database, name](const std::string& sql) {
            guard->set_busy(true);
            run_task(QStringLiteral("更新索引"), [this, sql, database](TaskOutput& out) {
                require_context(database);
                out.results.push_back(session_->execute(sql));
            }, [this, guard, name](const TaskOutput&, const QString& error) {
                finish_form(guard, error, false);
                if (guard) if (auto table = table_meta(name)) guard->set_indexes(table->indexes);
            }, true);
        };
        dialog->on_create = [perform, name](const std::string& index, const std::string& column, bool unique) {
            perform("CREATE " + std::string(unique ? "UNIQUE " : "") + "INDEX " + index + " ON " + name + "(" + column + ")");
        };
        dialog->on_drop = [perform, name](const std::string& index) { perform("DROP INDEX " + index + " ON " + name); };
        dialog->open();
    }

    void delete_object(const std::string& name, bool database) {
        if (running_) return;
        auto* dialog = new NameDialog(database ? QStringLiteral("删除数据库") : QStringLiteral("删除表"),
                                      QStringLiteral("此操作会永久删除对象及数据。请输入名称 %1 以确认。").arg(q(name)),
                                      q(name), this);
        QPointer<NameDialog> guard(dialog);
        const auto current = catalog_.current;
        dialog->on_save = [this, guard, name, database, current](QString) {
            guard->set_busy(true);
            run_task(database ? QStringLiteral("删除数据库") : QStringLiteral("删除表"), [this, database, name, current](TaskOutput& out) {
                if (!database) { require_context(current); out.results.push_back(session_->execute("DROP TABLE " + name)); return; }
                if (session_->in_transaction()) throw yabhu::DbError("DROP DATABASE is not allowed inside a transaction");
                const auto previous = session_->current_database();
                const bool selected = previous == name;
                if (selected) session_->clear_database();
                try { engine_->drop_database(name); }
                catch (...) { if (selected) session_->execute("USE " + previous); throw; }
                if (selected) {
                    const auto databases = engine_->list_databases();
                    if (!databases.empty()) session_->execute("USE " + databases.front());
                }
            }, [this, guard](const TaskOutput&, const QString& error) { finish_form(guard, error); }, true);
        };
        dialog->open();
    }

    void context_menu(QPoint point) {
        if (running_) return;
        auto* item = tree_->itemAt(point);
        if (!item) return;
        while (item && item->data(0, Qt::UserRole).toString().isEmpty()) item = item->parent();
        if (!item) return;
        const auto kind = item->data(0, Qt::UserRole).toString();
        const auto name = item->data(0, Qt::UserRole + 1).toString();
        QMenu menu(this);
        auto& tm = ThemeManager::instance();
        const auto& pal = tm.palette();
        if (kind == "database") {
            menu.addAction(tm.icon_colored(IconKind::Database, pal.accent, 15), QStringLiteral("选择数据库"), this, [this, name] { use_database(utf8(name)); });
            menu.addAction(tm.icon(IconKind::TablePlus, 15), QStringLiteral("新建表"), this, [this, name] { use_database(utf8(name), [this] { create_table(); }); });
            menu.addSeparator();
            menu.addAction(tm.icon_colored(IconKind::Trash, pal.danger, 15), QStringLiteral("删除数据库…"), this, [this, name] { delete_object(utf8(name), true); });
        } else if (kind == "table") {
            menu.addAction(tm.icon_colored(IconKind::Table, pal.accent, 15), QStringLiteral("打开数据"), this, [this, name] { open_table(utf8(name)); });
            menu.addAction(tm.icon(IconKind::Edit, 15), QStringLiteral("设计表（修改结构）"), this, [this, name] { alter_table(utf8(name)); });
            menu.addAction(tm.icon_colored(IconKind::Index, pal.sql_function, 15), QStringLiteral("索引管理"), this, [this, name] { manage_indexes(utf8(name)); });
            menu.addAction(tm.icon(IconKind::Terminal, 15), QStringLiteral("生成 SELECT 查询"), this, [this, name] {
                editor_->setPlainText(QString("SELECT * FROM %1 LIMIT 100;").arg(name));
                workspace_->setCurrentWidget(sql_workbench_);
            });
            menu.addSeparator();
            menu.addAction(tm.icon(IconKind::Edit, 15), QStringLiteral("重命名表…"), this, [this, name] { rename_table(utf8(name)); });
            menu.addAction(tm.icon_colored(IconKind::ClearLog, pal.warning, 15), QStringLiteral("清空表数据…"), this, [this, name] { truncate_table(utf8(name)); });
            menu.addAction(tm.icon_colored(IconKind::Trash, pal.danger, 15), QStringLiteral("删除表…"), this, [this, name] { delete_object(utf8(name), false); });
        }
        menu.exec(tree_->viewport()->mapToGlobal(point));
    }

    void transaction(const std::string& command) {
        if (catalog_.current.empty()) return;
        run_task(QStringLiteral("事务操作"), [this, command](TaskOutput& out) { out.results.push_back(session_->execute(command)); }, {}, true);
    }

    void execute_sql() {
        if (running_ || catalog_.root.isEmpty()) return;
        workspace_->setCurrentWidget(sql_workbench_);
        const auto text = editor_->textCursor().hasSelection()
                              ? editor_->textCursor().selectedText().replace(QChar::ParagraphSeparator, '\n')
                              : editor_->toPlainText();
        const auto statements = yabhu::split_sql_statements(utf8(text));
        if (statements.empty()) return;
        run_task(QStringLiteral("执行 SQL"), [this, statements](TaskOutput& out) {
            for (const auto& sql : statements) {
                if (cancel_) break;
                out.results.push_back(session_->execute(sql));
            }
        }, [this](const TaskOutput& out, const QString&) {
            for (const auto& result : out.results) add_result(result);
        }, true);
    }

    void add_result(yabhu::QueryResult result) {
        auto shared = std::make_shared<yabhu::QueryResult>(std::move(result));
        auto* widget = new QWidget(sql_results_);
        auto* layout = new QVBoxLayout(widget);
        layout->setContentsMargins(10, 10, 10, 10);
        layout->setSpacing(8);

        auto* bar = new QHBoxLayout;
        auto* metrics = new QLabel(QStringLiteral("%1 行 · 影响 %2 行 · %3 ms")
                                       .arg(shared->rows.size())
                                       .arg(shared->affected_rows)
                                       .arg(shared->elapsed_ms, 0, 'f', 2), widget);
        metrics->setProperty("badge", "accent");
        bar->addWidget(metrics);
        if (!shared->message.empty()) {
            auto* msg = new QLabel(q(shared->message), widget);
            msg->setProperty("muted", true);
            bar->addWidget(msg);
        }
        bar->addStretch();
        auto* save = new QPushButton(QStringLiteral("导出 CSV"), widget);
        save->setIcon(ThemeManager::instance().icon(IconKind::Download, 14));
        save->setIconSize(QSize(14, 14));
        bar->addWidget(save);
        connect(save, &QPushButton::clicked, widget, [shared, widget] { export_csv(*shared, widget); });
        layout->addLayout(bar);

        auto* table = new QTableView(widget);
        table->setModel(new ResultModel(shared, table));
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->setSelectionMode(QAbstractItemView::ExtendedSelection);
        table->horizontalHeader()->setStretchLastSection(true);
        style_data_table(table);
        table->resizeColumnsToContents();
        layout->addWidget(table, 1);

        ThemeManager::instance().subscribe(widget, [save, table](ThemeMode) {
            save->setIcon(ThemeManager::instance().icon(IconKind::Download, 14));
            if (table && table->viewport()) table->viewport()->update();
        });

        sql_results_->setCurrentIndex(sql_results_->addTab(
            widget, shared->columns.empty() ? QStringLiteral("操作结果") : QStringLiteral("查询结果")));
    }

    void log(const QString& message) {
        const QString ts = QTime::currentTime().toString("HH:mm:ss");
        messages_->appendPlainText(QString("[%1] %2").arg(ts, message));
    }
};

} // namespace yabhu_gui

using yabhu_gui::MainWindow;
int main(int argc, char** argv) {
    QApplication app(argc, argv);
    yabhu_gui::configure_application_font();

    QString data = QDir::current().absoluteFilePath("data");
    QString encrypt_mode = "plain";
    QString key;
    const auto args = QCoreApplication::arguments();
    for (int i = 1; i + 1 < args.size(); ++i) {
        if (args[i] == "--data") data = args[i + 1];
        else if (args[i] == "--encrypt") encrypt_mode = args[i + 1].toLower();
        else if (args[i] == "--key") key = args[i + 1];
        else if (args[i] == "--theme") {
            const auto mode = args[i + 1].toLower();
            if (mode == "dark") yabhu_gui::ThemeManager::instance().set_mode(yabhu_gui::ThemeMode::Dark, false);
            else if (mode == "light") yabhu_gui::ThemeManager::instance().set_mode(yabhu_gui::ThemeMode::Light, false);
        }
    }
    yabhu::EncryptionConfig enc;
    if (encrypt_mode == "hardcoded") enc = yabhu::EncryptionConfig::hardcoded();
    else if (encrypt_mode == "password" && !key.isEmpty()) enc = yabhu::EncryptionConfig::with_password(yabhu_gui::utf8(key));

    MainWindow window(data, enc);
    window.show();
    if (args.contains("--smoke-test")) QTimer::singleShot(500, &app, &QCoreApplication::quit);
    return QApplication::exec();
}
