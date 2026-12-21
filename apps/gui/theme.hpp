#pragma once
#include <QtWidgets>
#include <QSettings>
#include <QLibrary>
#include <cmath>
#include <functional>
#include <vector>

namespace yabhu_gui {

enum class ThemeMode { Light, Dark };

struct ThemePalette {
    ThemeMode mode{ThemeMode::Light};

    // Surfaces
    QString canvas;          // App outer background
    QString sidebar;         // Sidebar background
    QString surface;         // Card / table / editor background
    QString surface_alt;     // Alternate table row / subtle panel
    QString surface_hover;   // Subtle hover background
    QString surface_active;  // Active / selected subtle background
    QString header_bg;       // Header bar / table header background
    QString input_bg;        // Input field background
    QString input_disabled;  // Disabled input background

    // Borders
    QString border;          // Primary subtle border
    QString border_strong;   // Stronger border (inputs, buttons)
    QString divider;         // Hairline separator

    // Text
    QString text_primary;
    QString text_secondary;
    QString text_muted;
    QString text_on_accent;

    // Accent & Semantic
    QString accent;
    QString accent_hover;
    QString accent_pressed;
    QString accent_soft;
    QString accent_border;

    QString danger;
    QString danger_hover;
    QString danger_soft;
    QString danger_border;

    QString success;
    QString success_soft;

    QString warning;
    QString warning_soft;
    QString warning_border;

    // SQL Syntax
    QString sql_keyword;
    QString sql_function;
    QString sql_string;
    QString sql_number;
    QString sql_comment;
    QString sql_current_line;
    QString gutter_bg;
    QString gutter_text;

    // Scrollbar
    QString scroll_handle;
    QString scroll_hover;
};

inline ThemePalette light_palette() {
    ThemePalette p;
    p.mode = ThemeMode::Light;

    p.canvas = "#F4F6FA";
    p.sidebar = "#F8FAFC";
    p.surface = "#FFFFFF";
    p.surface_alt = "#F8FAFC";
    p.surface_hover = "#F1F5F9";
    p.surface_active = "#E2E8F0";
    p.header_bg = "#F8FAFC";
    p.input_bg = "#FFFFFF";
    p.input_disabled = "#F1F5F9";

    p.border = "#E2E8F0";
    p.border_strong = "#CBD5E1";
    p.divider = "#E5E9F0";

    p.text_primary = "#0F172A";
    p.text_secondary = "#475569";
    p.text_muted = "#94A3B8";
    p.text_on_accent = "#FFFFFF";

    p.accent = "#2563EB";
    p.accent_hover = "#1D4ED8";
    p.accent_pressed = "#1E40AF";
    p.accent_soft = "#EFF6FF";
    p.accent_border = "#BFDBFE";

    p.danger = "#DC2626";
    p.danger_hover = "#B91C1C";
    p.danger_soft = "#FEF2F2";
    p.danger_border = "#FECACA";

    p.success = "#059669";
    p.success_soft = "#ECFDF5";

    p.warning = "#D97706";
    p.warning_soft = "#FFFBEB";
    p.warning_border = "#FDE68A";

    p.sql_keyword = "#1D4ED8";
    p.sql_function = "#7C3AED";
    p.sql_string = "#B45309";
    p.sql_number = "#0F766E";
    p.sql_comment = "#64748B";
    p.sql_current_line = "#F1F5F9";
    p.gutter_bg = "#F8FAFC";
    p.gutter_text = "#94A3B8";

    p.scroll_handle = "#CBD5E1";
    p.scroll_hover = "#94A3B8";
    return p;
}

inline ThemePalette dark_palette() {
    ThemePalette p;
    p.mode = ThemeMode::Dark;

    p.canvas = "#0B0F19";
    p.sidebar = "#101624";
    p.surface = "#151C2C";
    p.surface_alt = "#192234";
    p.surface_hover = "#1E293E";
    p.surface_active = "#26334D";
    p.header_bg = "#131A29";
    p.input_bg = "#0F1522";
    p.input_disabled = "#182032";

    p.border = "#232E44";
    p.border_strong = "#33415C";
    p.divider = "#1E273B";

    p.text_primary = "#F1F5F9";
    p.text_secondary = "#94A3B8";
    p.text_muted = "#64748B";
    p.text_on_accent = "#FFFFFF";

    p.accent = "#3B82F6";
    p.accent_hover = "#60A5FA";
    p.accent_pressed = "#2563EB";
    p.accent_soft = "#172554";
    p.accent_border = "#1E40AF";

    p.danger = "#EF4444";
    p.danger_hover = "#F87171";
    p.danger_soft = "#2B1519";
    p.danger_border = "#7F1D1D";

    p.success = "#10B981";
    p.success_soft = "#0D2821";

    p.warning = "#F59E0B";
    p.warning_soft = "#2A200E";
    p.warning_border = "#78350F";

    p.sql_keyword = "#60A5FA";
    p.sql_function = "#C084FC";
    p.sql_string = "#FBBF24";
    p.sql_number = "#34D399";
    p.sql_comment = "#64748B";
    p.sql_current_line = "#1B2438";
    p.gutter_bg = "#111827";
    p.gutter_text = "#475569";

    p.scroll_handle = "#334155";
    p.scroll_hover = "#475569";
    return p;
}

inline void apply_windows_titlebar_theme(QWidget* window, ThemeMode mode) {
#ifdef Q_OS_WIN
    if (!window || QApplication::platformName() == "offscreen") return;
    using DwmSetWindowAttributeFn = long(__stdcall*)(void*, unsigned long, const void*, unsigned long);
    static auto fn = reinterpret_cast<DwmSetWindowAttributeFn>(QLibrary::resolve("dwmapi", "DwmSetWindowAttribute"));
    if (!fn) return;
    const int dark = (mode == ThemeMode::Dark) ? 1 : 0;
    void* hwnd = reinterpret_cast<void*>(window->winId());
    if (!hwnd) return;
    // 20 = DWMWA_USE_IMMERSIVE_DARK_MODE (Win10 2004+ / Win11), 19 = older Win10
    if (fn(hwnd, 20, &dark, sizeof(dark)) != 0) {
        fn(hwnd, 19, &dark, sizeof(dark));
    }
#else
    Q_UNUSED(window);
    Q_UNUSED(mode);
#endif
}

enum class IconKind {
    Brand,
    Folder,
    Database,
    DatabasePlus,
    Table,
    TablePlus,
    Column,
    Key,
    Index,
    Refresh,
    Play,
    Check,
    Undo,
    Terminal,
    Stop,
    Plus,
    Edit,
    Trash,
    Filter,
    FilterClear,
    Download,
    ChevronLeft,
    ChevronRight,
    ArrowUp,
    ArrowDown,
    Sun,
    Moon,
    Search,
    PanelBottom,
    ClearLog,
    Info,
    Sparkles,
    Upload,
    Save,
    Copy
};

inline QIcon draw_icon(IconKind kind, const QColor& color, int size = 18) {
    constexpr qreal dpr = 2.0;
    QPixmap pm(static_cast<int>(size * dpr), static_cast<int>(size * dpr));
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);

    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.scale(size / 20.0, size / 20.0);

    QPen pen(color, 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);

    switch (kind) {
        case IconKind::Brand: {
            QLinearGradient g(2, 2, 18, 18);
            g.setColorAt(0.0, QColor("#3B82F6"));
            g.setColorAt(1.0, QColor("#6366F1"));
            p.setPen(Qt::NoPen);
            p.setBrush(g);
            p.drawRoundedRect(QRectF(1.5, 1.5, 17, 17), 5, 5);
            QPen wpen(Qt::white, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
            p.setPen(wpen);
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(QRectF(5.5, 4.8, 9.0, 3.2));
            p.drawLine(QPointF(5.5, 6.4), QPointF(5.5, 13.6));
            p.drawLine(QPointF(14.5, 6.4), QPointF(14.5, 13.6));
            p.drawArc(QRectF(5.5, 8.6, 9.0, 3.2), 180 * 16, 180 * 16);
            p.drawArc(QRectF(5.5, 12.0, 9.0, 3.2), 180 * 16, 180 * 16);
            break;
        }
        case IconKind::Folder: {
            QPainterPath path;
            path.moveTo(2.5, 6.0);
            path.lineTo(2.5, 15.5);
            path.quadTo(2.5, 16.8, 3.8, 16.8);
            path.lineTo(16.2, 16.8);
            path.quadTo(17.5, 16.8, 17.5, 15.5);
            path.lineTo(17.5, 7.6);
            path.quadTo(17.5, 6.3, 16.2, 6.3);
            path.lineTo(10.2, 6.3);
            path.lineTo(8.5, 4.2);
            path.lineTo(3.8, 4.2);
            path.quadTo(2.5, 4.2, 2.5, 6.0);
            p.drawPath(path);
            break;
        }
        case IconKind::Database: {
            p.drawEllipse(QRectF(4.0, 3.2, 12.0, 4.0));
            p.drawLine(QPointF(4.0, 5.2), QPointF(4.0, 14.8));
            p.drawLine(QPointF(16.0, 5.2), QPointF(16.0, 14.8));
            p.drawArc(QRectF(4.0, 8.0, 12.0, 4.0), 180 * 16, 180 * 16);
            p.drawArc(QRectF(4.0, 12.8, 12.0, 4.0), 180 * 16, 180 * 16);
            break;
        }
        case IconKind::DatabasePlus: {
            p.drawEllipse(QRectF(3.2, 3.2, 10.6, 3.6));
            p.drawLine(QPointF(3.2, 5.0), QPointF(3.2, 14.2));
            p.drawLine(QPointF(13.8, 5.0), QPointF(13.8, 9.6));
            p.drawArc(QRectF(3.2, 7.8, 10.6, 3.6), 180 * 16, 130 * 16);
            p.drawArc(QRectF(3.2, 12.4, 10.6, 3.6), 180 * 16, 120 * 16);
            p.drawLine(QPointF(15.2, 12.0), QPointF(15.2, 17.2));
            p.drawLine(QPointF(12.6, 14.6), QPointF(17.8, 14.6));
            break;
        }
        case IconKind::Table: {
            p.drawRoundedRect(QRectF(3.0, 3.5, 14.0, 13.0), 2.2, 2.2);
            p.drawLine(QPointF(3.0, 7.8), QPointF(17.0, 7.8));
            p.drawLine(QPointF(3.0, 12.2), QPointF(17.0, 12.2));
            p.drawLine(QPointF(8.2, 7.8), QPointF(8.2, 16.5));
            break;
        }
        case IconKind::TablePlus: {
            p.drawRoundedRect(QRectF(2.8, 3.2, 12.4, 11.4), 2.0, 2.0);
            p.drawLine(QPointF(2.8, 7.2), QPointF(15.2, 7.2));
            p.drawLine(QPointF(7.6, 7.2), QPointF(7.6, 14.6));
            p.drawLine(QPointF(15.5, 12.2), QPointF(15.5, 17.4));
            p.drawLine(QPointF(12.9, 14.8), QPointF(18.1, 14.8));
            break;
        }
        case IconKind::Column: {
            p.drawRoundedRect(QRectF(4.0, 4.0, 12.0, 12.0), 2.0, 2.0);
            p.drawLine(QPointF(8.2, 4.0), QPointF(8.2, 16.0));
            break;
        }
        case IconKind::Key: {
            p.drawEllipse(QRectF(3.5, 6.2, 5.8, 5.8));
            p.drawLine(QPointF(9.3, 9.1), QPointF(16.8, 9.1));
            p.drawLine(QPointF(14.0, 9.1), QPointF(14.0, 12.0));
            p.drawLine(QPointF(16.5, 9.1), QPointF(16.5, 11.5));
            break;
        }
        case IconKind::Index: {
            QPainterPath path;
            path.moveTo(11.5, 2.8);
            path.lineTo(5.2, 10.8);
            path.lineTo(10.0, 10.8);
            path.lineTo(8.5, 17.2);
            path.lineTo(14.8, 9.2);
            path.lineTo(10.0, 9.2);
            path.closeSubpath();
            p.drawPath(path);
            break;
        }
        case IconKind::Refresh: {
            p.drawArc(QRectF(3.8, 3.8, 12.4, 12.4), 40 * 16, 290 * 16);
            p.drawLine(QPointF(14.8, 4.0), QPointF(15.5, 7.4));
            p.drawLine(QPointF(12.0, 7.2), QPointF(15.5, 7.4));
            break;
        }
        case IconKind::Play: {
            QPainterPath path;
            path.moveTo(6.2, 4.2);
            path.lineTo(15.8, 10.0);
            path.lineTo(6.2, 15.8);
            path.closeSubpath();
            p.setBrush(color);
            p.drawPath(path);
            break;
        }
        case IconKind::Check: {
            p.drawLine(QPointF(4.2, 10.4), QPointF(8.2, 14.4));
            p.drawLine(QPointF(8.2, 14.4), QPointF(16.0, 5.8));
            break;
        }
        case IconKind::Undo: {
            p.drawLine(QPointF(7.2, 5.0), QPointF(3.8, 8.2));
            p.drawLine(QPointF(3.8, 8.2), QPointF(7.2, 11.4));
            QPainterPath path;
            path.moveTo(4.2, 8.2);
            path.lineTo(12.2, 8.2);
            path.cubicTo(16.2, 8.2, 16.5, 15.0, 12.2, 15.0);
            path.lineTo(6.5, 15.0);
            p.drawPath(path);
            break;
        }
        case IconKind::Terminal: {
            p.drawRoundedRect(QRectF(2.8, 3.6, 14.4, 12.8), 2.4, 2.4);
            p.drawLine(QPointF(6.0, 8.0), QPointF(8.8, 10.4));
            p.drawLine(QPointF(8.8, 10.4), QPointF(6.0, 12.8));
            p.drawLine(QPointF(10.5, 12.8), QPointF(14.0, 12.8));
            break;
        }
        case IconKind::Stop: {
            p.setBrush(color);
            p.drawRoundedRect(QRectF(5.2, 5.2, 9.6, 9.6), 2.0, 2.0);
            break;
        }
        case IconKind::Plus: {
            p.drawLine(QPointF(10.0, 4.2), QPointF(10.0, 15.8));
            p.drawLine(QPointF(4.2, 10.0), QPointF(15.8, 10.0));
            break;
        }
        case IconKind::Edit: {
            p.drawLine(QPointF(12.8, 4.2), QPointF(15.8, 7.2));
            QPainterPath path;
            path.moveTo(4.2, 15.8);
            path.lineTo(5.2, 11.8);
            path.lineTo(13.6, 3.4);
            path.lineTo(16.6, 6.4);
            path.lineTo(8.2, 14.8);
            path.closeSubpath();
            p.drawPath(path);
            break;
        }
        case IconKind::Trash: {
            p.drawLine(QPointF(3.8, 5.8), QPointF(16.2, 5.8));
            p.drawLine(QPointF(7.6, 5.8), QPointF(8.2, 3.6));
            p.drawLine(QPointF(8.2, 3.6), QPointF(11.8, 3.6));
            p.drawLine(QPointF(11.8, 3.6), QPointF(12.4, 5.8));
            p.drawRoundedRect(QRectF(5.2, 5.8, 9.6, 10.6), 1.6, 1.6);
            p.drawLine(QPointF(8.4, 9.0), QPointF(8.4, 13.4));
            p.drawLine(QPointF(11.6, 9.0), QPointF(11.6, 13.4));
            break;
        }
        case IconKind::Filter: {
            QPainterPath path;
            path.moveTo(3.2, 4.2);
            path.lineTo(16.8, 4.2);
            path.lineTo(11.6, 10.4);
            path.lineTo(11.6, 15.8);
            path.lineTo(8.4, 14.2);
            path.lineTo(8.4, 10.4);
            path.closeSubpath();
            p.drawPath(path);
            break;
        }
        case IconKind::FilterClear: {
            p.drawLine(QPointF(5.0, 5.0), QPointF(15.0, 15.0));
            p.drawLine(QPointF(15.0, 5.0), QPointF(5.0, 15.0));
            break;
        }
        case IconKind::Download: {
            p.drawLine(QPointF(10.0, 3.6), QPointF(10.0, 12.6));
            p.drawLine(QPointF(6.6, 9.6), QPointF(10.0, 13.0));
            p.drawLine(QPointF(13.4, 9.6), QPointF(10.0, 13.0));
            p.drawLine(QPointF(4.0, 15.8), QPointF(16.0, 15.8));
            break;
        }
        case IconKind::ChevronLeft: {
            p.drawLine(QPointF(12.2, 4.8), QPointF(7.2, 10.0));
            p.drawLine(QPointF(7.2, 10.0), QPointF(12.2, 15.2));
            break;
        }
        case IconKind::ChevronRight: {
            p.drawLine(QPointF(7.8, 4.8), QPointF(12.8, 10.0));
            p.drawLine(QPointF(12.8, 10.0), QPointF(7.8, 15.2));
            break;
        }
        case IconKind::ArrowUp: {
            p.drawLine(QPointF(10.0, 15.2), QPointF(10.0, 4.8));
            p.drawLine(QPointF(6.2, 8.6), QPointF(10.0, 4.8));
            p.drawLine(QPointF(13.8, 8.6), QPointF(10.0, 4.8));
            break;
        }
        case IconKind::ArrowDown: {
            p.drawLine(QPointF(10.0, 4.8), QPointF(10.0, 15.2));
            p.drawLine(QPointF(6.2, 11.4), QPointF(10.0, 15.2));
            p.drawLine(QPointF(13.8, 11.4), QPointF(10.0, 15.2));
            break;
        }
        case IconKind::Sun: {
            p.drawEllipse(QRectF(6.5, 6.5, 7.0, 7.0));
            for (int i = 0; i < 8; ++i) {
                const qreal angle = i * 3.14159265 / 4.0;
                const qreal c = std::cos(angle), s = std::sin(angle);
                p.drawLine(QPointF(10.0 + c * 5.6, 10.0 + s * 5.6), QPointF(10.0 + c * 7.6, 10.0 + s * 7.6));
            }
            break;
        }
        case IconKind::Moon: {
            QPainterPath path;
            path.moveTo(12.6, 3.6);
            path.cubicTo(7.4, 4.2, 4.2, 9.2, 6.0, 13.8);
            path.cubicTo(7.6, 17.6, 13.2, 18.2, 16.4, 14.8);
            path.cubicTo(12.2, 15.2, 9.2, 11.6, 10.2, 7.4);
            path.cubicTo(10.6, 5.8, 11.4, 4.5, 12.6, 3.6);
            p.drawPath(path);
            break;
        }
        case IconKind::Search: {
            p.drawEllipse(QRectF(3.6, 3.6, 9.6, 9.6));
            p.drawLine(QPointF(12.0, 12.0), QPointF(16.4, 16.4));
            break;
        }
        case IconKind::PanelBottom: {
            p.drawRoundedRect(QRectF(3.0, 3.5, 14.0, 13.0), 2.2, 2.2);
            p.drawLine(QPointF(3.0, 12.2), QPointF(17.0, 12.2));
            break;
        }
        case IconKind::ClearLog: {
            p.drawLine(QPointF(4.0, 6.0), QPointF(16.0, 6.0));
            p.drawLine(QPointF(4.0, 10.0), QPointF(13.0, 10.0));
            p.drawLine(QPointF(4.0, 14.0), QPointF(10.0, 14.0));
            break;
        }
        case IconKind::Info: {
            p.drawEllipse(QRectF(3.2, 3.2, 13.6, 13.6));
            p.drawLine(QPointF(10.0, 9.2), QPointF(10.0, 13.6));
            p.setBrush(color);
            p.drawEllipse(QRectF(9.3, 6.2, 1.4, 1.4));
            break;
        }
        case IconKind::Sparkles: {
            QPainterPath star;
            star.moveTo(10.0, 2.8);
            star.quadTo(10.4, 9.6, 17.2, 10.0);
            star.quadTo(10.4, 10.4, 10.0, 17.2);
            star.quadTo(9.6, 10.4, 2.8, 10.0);
            star.quadTo(9.6, 9.6, 10.0, 2.8);
            p.drawPath(star);
            break;
        }
        case IconKind::Upload: {
            p.drawLine(QPointF(10.0, 13.5), QPointF(10.0, 3.8));
            p.drawLine(QPointF(6.5, 7.2), QPointF(10.0, 3.8));
            p.drawLine(QPointF(13.5, 7.2), QPointF(10.0, 3.8));
            p.drawLine(QPointF(4.0, 13.5), QPointF(4.0, 16.2));
            p.drawLine(QPointF(4.0, 16.2), QPointF(16.0, 16.2));
            p.drawLine(QPointF(16.0, 16.2), QPointF(16.0, 13.5));
            break;
        }
        case IconKind::Save: {
            p.drawRoundedRect(QRectF(3.2, 3.2, 13.6, 13.6), 2.0, 2.0);
            p.drawRect(QRectF(6.2, 3.2, 7.2, 4.6));
            p.drawRect(QRectF(5.8, 10.8, 8.4, 6.0));
            break;
        }
        case IconKind::Copy: {
            p.drawRoundedRect(QRectF(7.0, 7.0, 9.6, 9.6), 1.8, 1.8);
            p.drawLine(QPointF(5.2, 13.0), QPointF(3.8, 13.0));
            p.drawLine(QPointF(3.8, 13.0), QPointF(3.8, 3.8));
            p.drawLine(QPointF(3.8, 3.8), QPointF(13.0, 3.8));
            p.drawLine(QPointF(13.0, 3.8), QPointF(13.0, 5.2));
            break;
        }
    }
    return QIcon(pm);
}

class ModernProxyStyle final : public QProxyStyle {
public:
    explicit ModernProxyStyle(ThemePalette palette)
        : QProxyStyle(QStyleFactory::create("Fusion")), palette_(std::move(palette)) {}

    void set_palette(ThemePalette palette) { palette_ = std::move(palette); }

    void drawPrimitive(PrimitiveElement element, const QStyleOption* option, QPainter* painter, const QWidget* widget) const override {
        if (element == PE_FrameFocusRect) return; // handled cleanly by QSS focus borders

        if (element == PE_IndicatorCheckBox) {
            painter->save();
            painter->setRenderHint(QPainter::Antialiasing, true);
            QRectF r = QRectF(option->rect);
            // Center cleanly when checkbox has no text (e.g. inside table cells)
            if (const auto* cb = qobject_cast<const QCheckBox*>(widget); cb && cb->text().isEmpty()) {
                const qreal sz = 16.0;
                r = QRectF((widget->width() - sz) / 2.0, (widget->height() - sz) / 2.0, sz, sz);
            } else {
                const qreal sz = std::min<qreal>(16.0, std::min(r.width(), r.height()));
                r = QRectF(r.center().x() - sz / 2.0, r.center().y() - sz / 2.0, sz, sz);
            }

            const bool enabled = option->state & State_Enabled;
            const bool checked = option->state & State_On;
            const bool hover = option->state & State_MouseOver;

            QColor bg = checked ? QColor(palette_.accent) : QColor(palette_.input_bg);
            QColor border = checked ? QColor(palette_.accent) : QColor(hover ? palette_.accent : palette_.border_strong);
            if (!enabled) {
                bg = checked ? QColor(palette_.border_strong) : QColor(palette_.input_disabled);
                border = QColor(palette_.border);
            }

            painter->setPen(QPen(border, 1.4));
            painter->setBrush(bg);
            painter->drawRoundedRect(r.adjusted(0.7, 0.7, -0.7, -0.7), 4.0, 4.0);

            if (checked) {
                QPen check_pen(enabled ? QColor("#FFFFFF") : QColor(palette_.text_muted), 1.9, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
                painter->setPen(check_pen);
                painter->drawLine(QPointF(r.left() + 4.0, r.top() + 8.3), QPointF(r.left() + 6.8, r.top() + 11.2));
                painter->drawLine(QPointF(r.left() + 6.8, r.top() + 11.2), QPointF(r.left() + 12.2, r.top() + 5.2));
            }
            painter->restore();
            return;
        }

        if (element == PE_IndicatorArrowDown || element == PE_IndicatorArrowUp) {
            painter->save();
            painter->setRenderHint(QPainter::Antialiasing, true);
            const bool enabled = option->state & State_Enabled;
            QColor col(enabled ? palette_.text_secondary : palette_.text_muted);
            painter->setPen(QPen(col, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            const QPointF c = QRectF(option->rect).center();
            const qreal w = 3.5, h = 2.0;
            if (element == PE_IndicatorArrowDown) {
                painter->drawLine(QPointF(c.x() - w, c.y() - h), QPointF(c.x(), c.y() + h));
                painter->drawLine(QPointF(c.x(), c.y() + h), QPointF(c.x() + w, c.y() - h));
            } else {
                painter->drawLine(QPointF(c.x() - w, c.y() + h), QPointF(c.x(), c.y() - h));
                painter->drawLine(QPointF(c.x(), c.y() - h), QPointF(c.x() + w, c.y() + h));
            }
            painter->restore();
            return;
        }

        if (element == PE_IndicatorBranch) {
            if (!(option->state & State_Children)) return; // no dotted legacy lines
            painter->save();
            painter->setRenderHint(QPainter::Antialiasing, true);
            const bool open = option->state & State_Open;
            QColor col(palette_.text_muted);
            if (option->state & State_Selected) col = QColor(palette_.accent);
            painter->setPen(QPen(col, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            const QPointF c = QRectF(option->rect).center();
            if (open) {
                painter->drawLine(QPointF(c.x() - 3.2, c.y() - 1.5), QPointF(c.x(), c.y() + 2.0));
                painter->drawLine(QPointF(c.x(), c.y() + 2.0), QPointF(c.x() + 3.2, c.y() - 1.5));
            } else {
                painter->drawLine(QPointF(c.x() - 1.5, c.y() - 3.2), QPointF(c.x() + 2.0, c.y()));
                painter->drawLine(QPointF(c.x() + 2.0, c.y()), QPointF(c.x() - 1.5, c.y() + 3.2));
            }
            painter->restore();
            return;
        }

        if (element == PE_IndicatorTabClose) {
            painter->save();
            painter->setRenderHint(QPainter::Antialiasing, true);
            const QRectF r = QRectF(option->rect).adjusted(2, 2, -2, -2);
            const bool hover = option->state & State_MouseOver;
            if (hover) {
                painter->setPen(Qt::NoPen);
                painter->setBrush(QColor(palette_.danger_soft));
                painter->drawRoundedRect(r, 4.0, 4.0);
            }
            QColor col = hover ? QColor(palette_.danger) : QColor(palette_.text_muted);
            painter->setPen(QPen(col, 1.5, Qt::SolidLine, Qt::RoundCap));
            const QPointF c = r.center();
            const qreal d = 3.2;
            painter->drawLine(QPointF(c.x() - d, c.y() - d), QPointF(c.x() + d, c.y() + d));
            painter->drawLine(QPointF(c.x() + d, c.y() - d), QPointF(c.x() - d, c.y() + d));
            painter->restore();
            return;
        }

        QProxyStyle::drawPrimitive(element, option, painter, widget);
    }

    void drawComplexControl(ComplexControl control, const QStyleOptionComplex* option, QPainter* painter, const QWidget* widget) const override {
        if (control == CC_ComboBox) {
            if (const auto* cb = qstyleoption_cast<const QStyleOptionComboBox*>(option)) {
                painter->save();
                painter->setRenderHint(QPainter::Antialiasing, true);

                const bool enabled = cb->state & State_Enabled;
                const bool focused = cb->state & State_HasFocus;
                const bool hover = cb->state & State_MouseOver;
                const bool open = cb->state & State_On;

                QRectF rect = QRectF(cb->rect).adjusted(1.0, 1.0, -1.0, -1.0);
                // Slightly inset when embedded inside table cell
                if (widget && widget->parentWidget() && widget->parentWidget()->parentWidget() &&
                    qobject_cast<QTableWidget*>(widget->parentWidget()->parentWidget())) {
                    rect = QRectF(cb->rect).adjusted(4.0, 4.0, -4.0, -4.0);
                }

                QColor bg(enabled ? palette_.input_bg : palette_.input_disabled);
                QColor border(palette_.border_strong);
                qreal pen_w = 1.0;
                if (!enabled) {
                    border = QColor(palette_.border);
                } else if (focused || open) {
                    border = QColor(palette_.accent);
                    pen_w = 1.5;
                } else if (hover) {
                    border = QColor(palette_.accent);
                }

                painter->setPen(QPen(border, pen_w));
                painter->setBrush(bg);
                painter->drawRoundedRect(rect, 7.0, 7.0);

                // Draw chevron arrow on the right
                const qreal cx = rect.right() - 13.0;
                const qreal cy = rect.center().y();
                QColor arrow_col(enabled ? palette_.text_secondary : palette_.text_muted);
                painter->setPen(QPen(arrow_col, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                painter->drawLine(QPointF(cx - 3.5, cy - 1.8), QPointF(cx, cy + 2.0));
                painter->drawLine(QPointF(cx, cy + 2.0), QPointF(cx + 3.5, cy - 1.8));

                painter->restore();
                return;
            }
        }

        if (control == CC_SpinBox) {
            if (const auto* sb = qstyleoption_cast<const QStyleOptionSpinBox*>(option)) {
                painter->save();
                painter->setRenderHint(QPainter::Antialiasing, true);

                const bool enabled = sb->state & State_Enabled;
                const bool focused = sb->state & State_HasFocus;
                const bool hover = sb->state & State_MouseOver;

                QRectF rect = QRectF(sb->rect).adjusted(1.0, 1.0, -1.0, -1.0);
                if (widget && widget->parentWidget() && widget->parentWidget()->parentWidget() &&
                    qobject_cast<QTableWidget*>(widget->parentWidget()->parentWidget())) {
                    rect = QRectF(sb->rect).adjusted(4.0, 4.0, -4.0, -4.0);
                }

                QColor bg(enabled ? palette_.input_bg : palette_.input_disabled);
                QColor border(palette_.border_strong);
                qreal pen_w = 1.0;
                if (!enabled) {
                    border = QColor(palette_.border);
                } else if (focused) {
                    border = QColor(palette_.accent);
                    pen_w = 1.5;
                } else if (hover) {
                    border = QColor(palette_.accent);
                }

                painter->setPen(QPen(border, pen_w));
                painter->setBrush(bg);
                painter->drawRoundedRect(rect, 7.0, 7.0);

                // Divider & Up/Down chevrons
                const qreal div_x = rect.right() - 22.0;
                painter->setPen(QPen(QColor(palette_.divider), 1.0));
                painter->drawLine(QPointF(div_x, rect.top() + 3.0), QPointF(div_x, rect.bottom() - 3.0));

                const qreal cx = div_x + 11.0;
                const qreal cy_up = rect.top() + rect.height() * 0.32;
                const qreal cy_dn = rect.top() + rect.height() * 0.68;
                QColor arrow_col(enabled ? palette_.text_secondary : palette_.text_muted);
                painter->setPen(QPen(arrow_col, 1.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                painter->drawLine(QPointF(cx - 3.0, cy_up + 1.4), QPointF(cx, cy_up - 1.6));
                painter->drawLine(QPointF(cx, cy_up - 1.6), QPointF(cx + 3.0, cy_up + 1.4));
                painter->drawLine(QPointF(cx - 3.0, cy_dn - 1.4), QPointF(cx, cy_dn + 1.6));
                painter->drawLine(QPointF(cx, cy_dn + 1.6), QPointF(cx + 3.0, cy_dn - 1.4));

                painter->restore();
                return;
            }
        }

        QProxyStyle::drawComplexControl(control, option, painter, widget);
    }

    QRect subControlRect(ComplexControl cc, const QStyleOptionComplex* opt, SubControl sc, const QWidget* widget) const override {
        if (cc == CC_ComboBox) {
            const bool in_table = widget && widget->parentWidget() && widget->parentWidget()->parentWidget() &&
                                  qobject_cast<QTableWidget*>(widget->parentWidget()->parentWidget());
            const int pad = in_table ? 4 : 1;
            const QRect r = opt->rect.adjusted(pad, pad, -pad, -pad);
            if (sc == SC_ComboBoxEditField) return r.adjusted(9, 2, -24, -2);
            if (sc == SC_ComboBoxArrow) return QRect(r.right() - 24, r.top(), 24, r.height());
            if (sc == SC_ComboBoxFrame) return r;
        }
        if (cc == CC_SpinBox) {
            const bool in_table = widget && widget->parentWidget() && widget->parentWidget()->parentWidget() &&
                                  qobject_cast<QTableWidget*>(widget->parentWidget()->parentWidget());
            const int pad = in_table ? 4 : 1;
            const QRect r = opt->rect.adjusted(pad, pad, -pad, -pad);
            if (sc == SC_SpinBoxEditField) return r.adjusted(9, 2, -24, -2);
            if (sc == SC_SpinBoxUp) return QRect(r.right() - 22, r.top(), 22, r.height() / 2);
            if (sc == SC_SpinBoxDown) return QRect(r.right() - 22, r.top() + r.height() / 2, 22, r.height() - r.height() / 2);
            if (sc == SC_SpinBoxFrame) return r;
        }
        return QProxyStyle::subControlRect(cc, opt, sc, widget);
    }

    QSize sizeFromContents(ContentsType type, const QStyleOption* option, const QSize& size, const QWidget* widget) const override {
        QSize sz = QProxyStyle::sizeFromContents(type, option, size, widget);
        if (type == CT_ComboBox) {
            sz.setHeight(std::max(sz.height(), 32));
            sz.setWidth(sz.width() + 18);
        } else if (type == CT_SpinBox) {
            sz.setHeight(std::max(sz.height(), 32));
        }
        return sz;
    }

    QRect subElementRect(SubElement element, const QStyleOption* option, const QWidget* widget) const override {
        if (element == SE_CheckBoxIndicator) {
            if (const auto* cb = qobject_cast<const QCheckBox*>(widget); cb && cb->text().isEmpty()) {
                return QRect((widget->width() - 16) / 2, (widget->height() - 16) / 2, 16, 16);
            }
        }
        return QProxyStyle::subElementRect(element, option, widget);
    }

private:
    ThemePalette palette_;
};

inline QString build_stylesheet(const ThemePalette& p) {
    QString css = R"(
/* ==================== Base & Typography ==================== */
QMainWindow, QDialog {
    background-color: %CANVAS%;
    color: %TEXT_PRIMARY%;
}
QWidget {
    color: %TEXT_PRIMARY%;
    selection-background-color: %ACCENT%;
    selection-color: %TEXT_ON_ACCENT%;
}
QLabel {
    background: transparent;
    color: %TEXT_PRIMARY%;
}
QLabel[muted="true"] {
    color: %TEXT_SECONDARY%;
}
QLabel[subtle="true"] {
    color: %TEXT_MUTED%;
}
QLabel[sectionTitle="true"] {
    font-size: 12px;
    font-weight: 600;
    color: %TEXT_SECONDARY%;
}
QLabel[dialogTitle="true"] {
    font-size: 16px;
    font-weight: 600;
    color: %TEXT_PRIMARY%;
}
QLabel[dialogSubtitle="true"] {
    font-size: 12px;
    color: %TEXT_SECONDARY%;
}

/* ==================== Menu Bar & Menus ==================== */
QMenuBar {
    background-color: %HEADER_BG%;
    border-bottom: 1px solid %DIVIDER%;
    padding: 2px 8px;
    spacing: 2px;
}
QMenuBar::item {
    background: transparent;
    padding: 5px 10px;
    border-radius: 6px;
    color: %TEXT_SECONDARY%;
}
QMenuBar::item:selected, QMenuBar::item:pressed {
    background-color: %SURFACE_HOVER%;
    color: %TEXT_PRIMARY%;
}
QMenu {
    background-color: %SURFACE%;
    border: 1px solid %BORDER_STRONG%;
    border-radius: 8px;
    padding: 5px;
}
QMenu::item {
    padding: 7px 24px 7px 12px;
    border-radius: 6px;
    color: %TEXT_PRIMARY%;
}
QMenu::item:selected {
    background-color: %ACCENT_SOFT%;
    color: %ACCENT%;
}
QMenu::item:disabled {
    color: %TEXT_MUTED%;
}
QMenu::separator {
    height: 1px;
    background: %DIVIDER%;
    margin: 4px 6px;
}

/* ==================== Top Header Toolbar ==================== */
QToolBar {
    background-color: %SURFACE%;
    border: none;
    border-bottom: 1px solid %BORDER%;
    padding: 5px 10px;
    spacing: 2px;
}
QToolBar::separator {
    width: 1px;
    background-color: %BORDER%;
    margin: 6px 5px;
}
QToolButton {
    background: transparent;
    border: 1px solid transparent;
    border-radius: 7px;
    padding: 5px 7px;
    color: %TEXT_PRIMARY%;
    font-weight: 500;
}
QToolButton:hover {
    background-color: %SURFACE_HOVER%;
    border-color: %BORDER%;
}
QToolButton:pressed {
    background-color: %SURFACE_ACTIVE%;
}
QToolButton:disabled {
    color: %TEXT_MUTED%;
}

/* ==================== Buttons ==================== */
QPushButton {
    background-color: %SURFACE%;
    color: %TEXT_PRIMARY%;
    border: 1px solid %BORDER_STRONG%;
    border-radius: 7px;
    padding: 6px 13px;
    font-weight: 500;
    min-height: 18px;
}
QPushButton:hover {
    background-color: %SURFACE_HOVER%;
    border-color: %ACCENT%;
}
QPushButton:pressed {
    background-color: %SURFACE_ACTIVE%;
}
QPushButton:disabled {
    background-color: %INPUT_DISABLED%;
    color: %TEXT_MUTED%;
    border-color: %BORDER%;
}
QPushButton[variant="primary"] {
    background-color: %ACCENT%;
    color: %TEXT_ON_ACCENT%;
    border: 1px solid %ACCENT%;
    font-weight: 600;
}
QPushButton[variant="primary"]:hover {
    background-color: %ACCENT_HOVER%;
    border-color: %ACCENT_HOVER%;
}
QPushButton[variant="primary"]:pressed {
    background-color: %ACCENT_PRESSED%;
    border-color: %ACCENT_PRESSED%;
}
QPushButton[variant="primary"]:disabled {
    background-color: %BORDER_STRONG%;
    border-color: %BORDER_STRONG%;
    color: %TEXT_MUTED%;
}
QPushButton[variant="danger"] {
    background-color: %DANGER_SOFT%;
    color: %DANGER%;
    border: 1px solid %DANGER_BORDER%;
}
QPushButton[variant="danger"]:hover {
    background-color: %DANGER%;
    color: #FFFFFF;
    border-color: %DANGER%;
}
QPushButton[variant="danger"]:disabled {
    background-color: %INPUT_DISABLED%;
    color: %TEXT_MUTED%;
    border-color: %BORDER%;
}
QPushButton[variant="ghost"] {
    background-color: transparent;
    border: 1px solid transparent;
    color: %TEXT_SECONDARY%;
    padding: 4px 8px;
}
QPushButton[variant="ghost"]:hover {
    background-color: %SURFACE_HOVER%;
    color: %TEXT_PRIMARY%;
}
QPushButton[variant="card"] {
    background-color: %SURFACE%;
    border: 1px solid %BORDER%;
    border-radius: 12px;
    padding: 16px 18px;
    text-align: left;
    color: %TEXT_PRIMARY%;
}
QPushButton[variant="card"]:hover {
    border-color: %ACCENT%;
    background-color: %ACCENT_SOFT%;
}

/* ==================== Inputs & Combos ==================== */
QLineEdit, QPlainTextEdit {
    background-color: %INPUT_BG%;
    color: %TEXT_PRIMARY%;
    border: 1px solid %BORDER_STRONG%;
    border-radius: 7px;
    padding: 5px 10px;
}
QLineEdit:focus, QPlainTextEdit:focus {
    border: 1.5px solid %ACCENT%;
}
QLineEdit:disabled, QPlainTextEdit:disabled {
    background-color: %INPUT_DISABLED%;
    color: %TEXT_MUTED%;
    border-color: %BORDER%;
}
QSpinBox QLineEdit {
    background: transparent;
    border: none;
    padding: 0px;
}
QSpinBox:disabled QLineEdit {
    color: %TEXT_MUTED%;
}
QComboBox QAbstractItemView {
    background-color: %SURFACE%;
    color: %TEXT_PRIMARY%;
    border: 1px solid %BORDER_STRONG%;
    border-radius: 8px;
    padding: 4px;
    outline: none;
}
QComboBox QAbstractItemView::item {
    padding: 6px 10px;
    border-radius: 5px;
    min-height: 22px;
}
QComboBox QAbstractItemView::item:selected {
    background-color: %ACCENT_SOFT%;
    color: %ACCENT%;
}
QCheckBox {
    spacing: 7px;
    color: %TEXT_PRIMARY%;
}
QCheckBox:disabled {
    color: %TEXT_MUTED%;
}

/* ==================== Splitters ==================== */
QSplitter::handle {
    background-color: %DIVIDER%;
}
QSplitter::handle:horizontal {
    width: 1px;
}
QSplitter::handle:vertical {
    height: 1px;
}
QSplitter::handle:hover {
    background-color: %ACCENT%;
}

/* ==================== Sidebar & Object Tree ==================== */
QWidget#sidebarPanel {
    background-color: %SIDEBAR%;
    border-right: 1px solid %BORDER%;
}
QWidget#sidebarHeader {
    background-color: %SIDEBAR%;
    border-bottom: 1px solid %DIVIDER%;
}
QLineEdit#treeSearch {
    background-color: %SURFACE%;
    border: 1px solid %BORDER%;
    border-radius: 7px;
    padding: 5px 10px;
    font-size: 12px;
}
QLineEdit#treeSearch:focus {
    border-color: %ACCENT%;
}
QTreeWidget#objectTree {
    background-color: %SIDEBAR%;
    border: none;
    outline: none;
    padding: 6px;
}
QTreeWidget#objectTree::item {
    height: 30px;
    padding: 2px 6px;
    border-radius: 6px;
    color: %TEXT_PRIMARY%;
}
QTreeWidget#objectTree::item:hover {
    background-color: %SURFACE_HOVER%;
}
QTreeWidget#objectTree::item:selected {
    background-color: %ACCENT_SOFT%;
    color: %ACCENT%;
    font-weight: 600;
}

/* ==================== Tabs (Workspace & SQL Results) ==================== */
QTabWidget#workspace::pane {
    border: none;
    background-color: %CANVAS%;
}
QTabWidget#workspace > QTabBar {
    background-color: %HEADER_BG%;
    border-bottom: 1px solid %BORDER%;
}
QTabWidget#workspace > QTabBar::tab {
    background: transparent;
    color: %TEXT_SECONDARY%;
    border: none;
    border-bottom: 2px solid transparent;
    padding: 9px 16px;
    margin: 0px 2px;
    font-weight: 500;
}
QTabWidget#workspace > QTabBar::tab:hover {
    color: %TEXT_PRIMARY%;
    background-color: %SURFACE_HOVER%;
}
QTabWidget#workspace > QTabBar::tab:selected {
    color: %ACCENT%;
    border-bottom: 2px solid %ACCENT%;
    background-color: %SURFACE%;
    font-weight: 600;
}

QTabWidget#sqlResults::pane {
    border: 1px solid %BORDER%;
    border-radius: 8px;
    background-color: %SURFACE%;
    top: -1px;
}
QTabWidget#sqlResults > QTabBar::tab {
    background-color: %HEADER_BG%;
    color: %TEXT_SECONDARY%;
    border: 1px solid %BORDER%;
    border-bottom: none;
    border-top-left-radius: 7px;
    border-top-right-radius: 7px;
    padding: 6px 14px;
    margin-right: 4px;
}
QTabWidget#sqlResults > QTabBar::tab:selected {
    background-color: %SURFACE%;
    color: %ACCENT%;
    font-weight: 600;
}

/* ==================== Cards & Containers ==================== */
QFrame[card="true"] {
    background-color: %SURFACE%;
    border: 1px solid %BORDER%;
    border-radius: 10px;
}
QFrame[subtleCard="true"] {
    background-color: %HEADER_BG%;
    border: 1px solid %BORDER%;
    border-radius: 9px;
}
QLabel[badge="accent"] {
    background-color: %ACCENT_SOFT%;
    color: %ACCENT%;
    border: 1px solid %ACCENT_BORDER%;
    border-radius: 10px;
    padding: 2px 10px;
    font-size: 12px;
    font-weight: 600;
}
QLabel[badge="warning"] {
    background-color: %WARNING_SOFT%;
    color: %WARNING%;
    border: 1px solid %WARNING_BORDER%;
    border-radius: 10px;
    padding: 2px 10px;
    font-size: 12px;
    font-weight: 600;
}
QLabel[badge="neutral"] {
    background-color: %SURFACE_HOVER%;
    color: %TEXT_SECONDARY%;
    border: 1px solid %BORDER%;
    border-radius: 10px;
    padding: 2px 10px;
    font-size: 12px;
}
QLabel[badge="success"] {
    background-color: %SUCCESS_SOFT%;
    color: %SUCCESS%;
    border-radius: 10px;
    padding: 2px 10px;
    font-size: 12px;
    font-weight: 600;
}
QLabel#formError {
    background-color: %DANGER_SOFT%;
    color: %DANGER%;
    border: 1px solid %DANGER_BORDER%;
    border-radius: 8px;
    padding: 8px 12px;
    font-size: 12px;
}

/* ==================== Data Tables ==================== */
QTableView, QTableWidget {
    background-color: %SURFACE%;
    alternate-background-color: %SURFACE_ALT%;
    color: %TEXT_PRIMARY%;
    border: 1px solid %BORDER%;
    border-radius: 9px;
    gridline-color: %DIVIDER%;
    outline: none;
    selection-background-color: %ACCENT_SOFT%;
    selection-color: %TEXT_PRIMARY%;
}
QTableView::item, QTableWidget::item {
    padding: 5px 10px;
    border: none;
}
QTableView::item:selected, QTableWidget::item:selected {
    background-color: %ACCENT_SOFT%;
    color: %TEXT_PRIMARY%;
}
QHeaderView {
    background-color: %HEADER_BG%;
    border: none;
}
QHeaderView::section {
    background-color: %HEADER_BG%;
    color: %TEXT_SECONDARY%;
    border: none;
    border-bottom: 1px solid %BORDER%;
    border-right: 1px solid %DIVIDER%;
    padding: 7px 10px;
    font-weight: 600;
    font-size: 12px;
}
QHeaderView::section:vertical {
    border-right: 1px solid %BORDER%;
    border-bottom: 1px solid %DIVIDER%;
    color: %TEXT_MUTED%;
    font-weight: 500;
    padding: 4px 8px;
}
QTableCornerButton::section {
    background-color: %HEADER_BG%;
    border: none;
    border-bottom: 1px solid %BORDER%;
    border-right: 1px solid %BORDER%;
}

/* Embedded form widgets inside CreateTable / Filter grids */
QTableWidget#fieldGrid QLineEdit,
QTableWidget#filterGrid QLineEdit,
QTableWidget#filterGrid QPlainTextEdit {
    border-radius: 6px;
    border: 1px solid %BORDER%;
    margin: 4px 4px;
    padding: 2px 8px;
}
QTableWidget#fieldGrid QLineEdit:focus,
QTableWidget#filterGrid QLineEdit:focus,
QTableWidget#filterGrid QPlainTextEdit:focus {
    border: 1.5px solid %ACCENT%;
}

/* ==================== Log Console & Status Bar ==================== */
QWidget#logPanel {
    background-color: %SURFACE%;
    border-top: 1px solid %BORDER%;
}
QWidget#logHeader {
    background-color: %HEADER_BG%;
    border-bottom: 1px solid %DIVIDER%;
}
QPlainTextEdit#operationMessages {
    background-color: %SURFACE%;
    color: %TEXT_SECONDARY%;
    border: none;
    border-radius: 0px;
    padding: 6px 12px;
}
QPlainTextEdit#sqlEditor {
    background-color: %SURFACE%;
    color: %TEXT_PRIMARY%;
    border: 1px solid %BORDER%;
    border-radius: 9px;
    padding: 6px;
}
QStatusBar {
    background-color: %HEADER_BG%;
    border-top: 1px solid %BORDER%;
    color: %TEXT_SECONDARY%;
    padding: 2px 10px;
}
QStatusBar::item {
    border: none;
}

/* ==================== Scroll Areas & Modern Scrollbars ==================== */
QScrollArea {
    background: transparent;
    border: none;
}
QScrollBar:vertical {
    background: transparent;
    width: 10px;
    margin: 2px;
}
QScrollBar::handle:vertical {
    background: %SCROLL_HANDLE%;
    border-radius: 4px;
    min-height: 28px;
    margin: 1px;
}
QScrollBar::handle:vertical:hover {
    background: %SCROLL_HOVER%;
}
QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical,
QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical {
    background: none;
    height: 0px;
}
QScrollBar:horizontal {
    background: transparent;
    height: 10px;
    margin: 2px;
}
QScrollBar::handle:horizontal {
    background: %SCROLL_HANDLE%;
    border-radius: 4px;
    min-width: 28px;
    margin: 1px;
}
QScrollBar::handle:horizontal:hover {
    background: %SCROLL_HOVER%;
}
QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal,
QScrollBar::add-page:horizontal, QScrollBar::sub-page:horizontal {
    background: none;
    width: 0px;
}

/* ==================== Tooltips & MessageBox ==================== */
QToolTip {
    background-color: %SURFACE%;
    color: %TEXT_PRIMARY%;
    border: 1px solid %BORDER_STRONG%;
    border-radius: 6px;
    padding: 5px 8px;
}
)";

    const QPair<QString, QString> tokens[] = {
        {"%CANVAS%", p.canvas},
        {"%SIDEBAR%", p.sidebar},
        {"%SURFACE%", p.surface},
        {"%SURFACE_ALT%", p.surface_alt},
        {"%SURFACE_HOVER%", p.surface_hover},
        {"%SURFACE_ACTIVE%", p.surface_active},
        {"%HEADER_BG%", p.header_bg},
        {"%INPUT_BG%", p.input_bg},
        {"%INPUT_DISABLED%", p.input_disabled},
        {"%BORDER%", p.border},
        {"%BORDER_STRONG%", p.border_strong},
        {"%DIVIDER%", p.divider},
        {"%TEXT_PRIMARY%", p.text_primary},
        {"%TEXT_SECONDARY%", p.text_secondary},
        {"%TEXT_MUTED%", p.text_muted},
        {"%TEXT_ON_ACCENT%", p.text_on_accent},
        {"%ACCENT%", p.accent},
        {"%ACCENT_HOVER%", p.accent_hover},
        {"%ACCENT_PRESSED%", p.accent_pressed},
        {"%ACCENT_SOFT%", p.accent_soft},
        {"%ACCENT_BORDER%", p.accent_border},
        {"%DANGER%", p.danger},
        {"%DANGER_HOVER%", p.danger_hover},
        {"%DANGER_SOFT%", p.danger_soft},
        {"%DANGER_BORDER%", p.danger_border},
        {"%SUCCESS%", p.success},
        {"%SUCCESS_SOFT%", p.success_soft},
        {"%WARNING%", p.warning},
        {"%WARNING_SOFT%", p.warning_soft},
        {"%WARNING_BORDER%", p.warning_border},
        {"%SCROLL_HANDLE%", p.scroll_handle},
        {"%SCROLL_HOVER%", p.scroll_hover},
    };
    for (const auto& kv : tokens) css.replace(kv.first, kv.second);
    return css;
}

class ThemeManager {
public:
    static ThemeManager& instance() {
        static ThemeManager mgr;
        return mgr;
    }

    ThemeMode mode() const { return mode_; }
    const ThemePalette& palette() const { return palette_; }
    bool is_dark() const { return mode_ == ThemeMode::Dark; }

    void initialize(std::optional<ThemeMode> forced = std::nullopt) {
        if (forced.has_value()) {
            mode_ = *forced;
        } else {
            QSettings settings("Yabhu", "YabhuStudio");
            const QString saved = settings.value("ui/theme", "light").toString();
            mode_ = (saved == "dark") ? ThemeMode::Dark : ThemeMode::Light;
        }
        apply(false);
    }

    void set_mode(ThemeMode mode, bool persist = true) {
        if (mode_ == mode && style_installed_) return;
        mode_ = mode;
        if (persist) {
            QSettings settings("Yabhu", "YabhuStudio");
            settings.setValue("ui/theme", mode_ == ThemeMode::Dark ? "dark" : "light");
        }
        apply(true);
    }

    void toggle() {
        set_mode(mode_ == ThemeMode::Dark ? ThemeMode::Light : ThemeMode::Dark, true);
    }

    void subscribe(QObject* owner, std::function<void(ThemeMode)> callback) {
        listeners_.push_back({QPointer<QObject>(owner), std::move(callback)});
    }

    QIcon icon(IconKind kind, int size = 18) const {
        return draw_icon(kind, QColor(palette_.text_secondary), size);
    }

    QIcon icon_colored(IconKind kind, const QString& hex, int size = 18) const {
        return draw_icon(kind, QColor(hex), size);
    }

private:
    ThemeManager() : palette_(light_palette()) {}

    void apply(bool notify) {
        palette_ = (mode_ == ThemeMode::Dark) ? dark_palette() : light_palette();
        if (auto* app = qobject_cast<QApplication*>(QCoreApplication::instance())) {
            if (!style_installed_) {
                proxy_style_ = new ModernProxyStyle(palette_);
                app->setStyle(proxy_style_);
                style_installed_ = true;
            } else if (proxy_style_) {
                proxy_style_->set_palette(palette_);
            }

            QPalette qpal;
            qpal.setColor(QPalette::Window, QColor(palette_.canvas));
            qpal.setColor(QPalette::WindowText, QColor(palette_.text_primary));
            qpal.setColor(QPalette::Base, QColor(palette_.surface));
            qpal.setColor(QPalette::AlternateBase, QColor(palette_.surface_alt));
            qpal.setColor(QPalette::Text, QColor(palette_.text_primary));
            qpal.setColor(QPalette::Button, QColor(palette_.surface));
            qpal.setColor(QPalette::ButtonText, QColor(palette_.text_primary));
            qpal.setColor(QPalette::Highlight, QColor(palette_.accent));
            qpal.setColor(QPalette::HighlightedText, QColor(palette_.text_on_accent));
            qpal.setColor(QPalette::PlaceholderText, QColor(palette_.text_muted));
            qpal.setColor(QPalette::ToolTipBase, QColor(palette_.surface));
            qpal.setColor(QPalette::ToolTipText, QColor(palette_.text_primary));
            app->setPalette(qpal);
            app->setStyleSheet(build_stylesheet(palette_));

            for (auto* w : app->topLevelWidgets()) {
                apply_windows_titlebar_theme(w, mode_);
                w->update();
            }
        }
        if (notify) {
            std::vector<Listener> alive;
            alive.reserve(listeners_.size());
            for (auto& l : listeners_) {
                if (l.owner) {
                    l.callback(mode_);
                    alive.push_back(std::move(l));
                }
            }
            listeners_ = std::move(alive);
        }
    }

    struct Listener {
        QPointer<QObject> owner;
        std::function<void(ThemeMode)> callback;
    };

    ThemeMode mode_{ThemeMode::Light};
    ThemePalette palette_;
    ModernProxyStyle* proxy_style_{nullptr};
    bool style_installed_{false};
    std::vector<Listener> listeners_;
};

inline QFont monospace_font(int point_size = 10) {
    QFont f;
#ifdef Q_OS_WIN
    const QStringList candidates = {QStringLiteral("Cascadia Code"), QStringLiteral("JetBrains Mono"), QStringLiteral("Consolas"), QStringLiteral("Courier New")};
    for (const auto& name : candidates) {
        if (QFontDatabase::hasFamily(name)) {
            f = QFont(name, point_size);
            break;
        }
    }
#endif
    if (f.family().isEmpty()) {
        f = QFontDatabase::systemFont(QFontDatabase::FixedFont);
        f.setPointSize(point_size);
    }
    f.setStyleHint(QFont::Monospace);
    return f;
}

} // namespace yabhu_gui
