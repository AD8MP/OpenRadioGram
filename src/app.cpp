// The main window and the RadioGram form (Python: RadiogramApp, first half).
#include "app.h"
#include "consts.h"
#include "pdf.h"
#include "map.h"
#include "nets.h"
#include <QApplication>
#include <QLineEdit>
#include <QTextEdit>
#include <QPlainTextEdit>
#include <QAbstractSpinBox>
#include <QComboBox>
#include <QCloseEvent>
#include <QFontDatabase>
#include <QGridLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QKeyEvent>
#include <QMenuBar>
#include <QScreen>
#include <QScrollArea>
#include <QShortcut>
#include <QStatusBar>
#include <QStyle>
#include <QStyleFactory>
#include <QToolTip>
#include <algorithm>

using namespace py;

namespace {
// an event filter made of a function (Qt without moc)
class FnFilter : public QObject {
public:
    std::function<bool(QObject *, QEvent *)> f;
    explicit FnFilter(QObject *parent, std::function<bool(QObject *, QEvent *)> fn) : QObject(parent), f(std::move(fn)) {}
protected:
    bool eventFilter(QObject *o, QEvent *e) override { return f(o, e); }
};

QString hex8(qint64 v) { return QString::number(v, 16).toUpper().rightJustified(8, '0'); }

QStringList tabRow(int i) { return consts::toStrList(consts::get("TABS").toArray()[i]); }
int tabCount() { return consts::get("TABS").toArray().size(); }
// Colours for the coloured themes. Each family has a night (dark) and a day (light) look in the
// style of David's ray-tracer screen: deep background, rounded buttons, amber section titles.
QMap<QString, QString> theme_colours(const QString &theme) {
    static const QMap<QString, QStringList> T{
        // bg, fg, field, button, active, select, border, dim, accent, sky (checks), edge (box borders)
        {"blue_night", {"#0b1220", "#d6deeb", "#111a2e", "#1e2a44", "#2a3a5c", "#2f6fc0", "#2a3a5c", "#8a9bb8", "#f0a030", "#4da3ff", "#3d5a88"}},
        {"blue_day", {"#eaf0f8", "#14203a", "#ffffff", "#d3dff0", "#c0d2ec", "#2f7fd8", "#9fb3d1", "#5a6b88", "#b0600a", "#2f7fd8", "#8ea6c8"}},
        {"red_night", {"#1a0b0e", "#eed8db", "#261218", "#3d1c24", "#55283a", "#b83a4a", "#5a2a34", "#b8939a", "#f0a030", "#ff6b7a", "#7a3a48"}},
        {"red_day", {"#f8ecee", "#2a1015", "#ffffff", "#f0d3d8", "#e8bfc6", "#c0394b", "#d19aa4", "#7a5a60", "#b0600a", "#c0394b", "#c48a95"}},
        {"purple_night", {"#140d1f", "#e3dbf0", "#1e1530", "#2e2148", "#3e2d62", "#7a4fd0", "#43316a", "#a596c0", "#f0a030", "#b48cff", "#5d4590"}},
        {"purple_day", {"#f1ecf8", "#1f1433", "#ffffff", "#ddd0f0", "#cdbbe8", "#7a4fd0", "#b39fd6", "#6a5a88", "#b0600a", "#7a4fd0", "#a690cc"}},
        {"green_night", {"#0b1a12", "#d8ebdf", "#12261b", "#1d3a2a", "#285038", "#2f8f5a", "#2c5640", "#8fb39d", "#f0a030", "#5fd08a", "#3d7556"}},
        {"green_day", {"#ebf5ef", "#102a1c", "#ffffff", "#cfe8d9", "#b9dcc6", "#2f8f5a", "#95c4a8", "#557a64", "#b0600a", "#2f8f5a", "#86b89a"}},
    };
    static const QStringList keys{"bg", "fg", "field", "button", "active", "select", "border", "dim", "accent", "sky", "edge"};
    QStringList v = T.value(theme, T["blue_night"]);
    QMap<QString, QString> c;
    for (int i = 0; i < keys.size(); ++i) c[keys[i]] = v[i];
    return c;
}
const Var *theme_var = nullptr;
QString dark(const char *k) {
    if (theme_var && theme_var->get().endsWith("_night")) return theme_colours(theme_var->get()).value(k);
    return consts::strMap("DARK").value(k);
}
} // namespace

// ================================================================ construction
RadiogramApp::RadiogramApp() {
    app = this;
    theme_var = &opt_theme;
    kind = "radiogram";
    list_columns = LIST_COLUMNS;
    setWindowTitle(APP_TITLE);
    resize(1200, 800);
    setMinimumSize(800, 560);
    db = std::make_unique<Database>(configured_db_path());

    for (const auto &k : VAR_KEYS) v[k] = std::make_unique<Var>();
    for (auto it = LOG_SPLIT.begin(); it != LOG_SPLIT.end(); ++it) {
        if (!v.count(it.value().first)) v[it.value().first] = std::make_unique<Var>();
        if (!v.count(it.value().second)) v[it.value().second] = std::make_unique<Var>();
    }
    lock_var = v["locked"].get();
    sort_col = "num";
    sort_rev = true;

    QJsonObject cfg = load_config();
    opt_now.set(cfg.value("now_time").toString("utc"));
    QString zone = cfg.value("time_zone").toString(SYSTEM_ZONE);
    opt_zone.set(time_zone_names().contains(zone) || zone == SYSTEM_ZONE ? zone : SYSTEM_ZONE);
    opt_theme.set(cfg.value("theme").toString("light"));
    QSet<QString> hidden;
    for (const auto &h : cfg.value("hidden_tabs").toArray()) hidden << h.toString();
    system_ui_family = QApplication::font().family();
    QFont fixed = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    system_fixed_family = fixed.family();
    opt_font_ui.set(known_font(cfg.value("font_ui").toString(), QString()));
    for (int i = 0; i < tabCount(); ++i) {
        QString name = tabRow(i)[1];
        opt_font_tab[name] = new Var(known_font(cfg.value("tab_fonts").toObject().value(name).toString(), QString()));
        opt_font_tab_input[name] =
            new Var(known_font(cfg.value("tab_input_fonts").toObject().value(name).toString(), QString()));
        opt_font_tab_list[name] =
            new Var(known_font(cfg.value("tab_list_fonts").toObject().value(name).toString(), QString()));
        opt_font_tab_pdf[name] =
            new Var(known_font(cfg.value("tab_pdf_fonts").toObject().value(name).toString(), QString()));
    }
    opt_font_fixed.set(known_font(cfg.value("font_fixed").toString(), QString()));
    opt_font_pdf.set(known_font(cfg.value("font_pdf").toString(), default_pdf_family()));
    set_pdf_family(opt_font_pdf.get());
    opt_open_first.setBool(cfg.value("open_first").toBool(true));
    mono = fixed;
    mono.setPointSizeF(QApplication::font().pointSizeF());
    apply_fonts();

    light_style = QApplication::style()->name();
    light_palette = QApplication::palette();
    build_ui();
    apply_tab_fonts();
    for (int i = 0; i < tabCount(); ++i) {
        QString name = tabRow(i)[1];
        view_actions[name]->setChecked(!hidden.contains(name));
    }
    bind_dirty_tracking();
    for (FormPanel *form : forms()) {
        form->refresh_list();
        form->new_radiogram(true);
    }
    apply_view();
    QString first = "arrl";
    for (int i = 0; i < tabCount(); ++i)
        if (view_actions[tabRow(i)[1]]->isChecked()) {
            first = tabRow(i)[1];
            break;
        }
    show_tab(first);
    focus_start();
    tick_clock();
    if (opt_theme.get() != "light") apply_theme();

    QTimer::singleShot(100, this, [this]() { fit_layout(); });
    QTimer::singleShot(250, this, [this]() { focus_start(); });
    QTimer::singleShot(400, this, [this]() { announce_migration(); });
    QTimer::singleShot(700, this, [this]() { auto_backup_at_start(); });

    auto *s = new QShortcut(QKeySequence("Ctrl+S"), this);
    QObject::connect(s, &QShortcut::activated, this, [this]() { act("save"); });
    auto *n = new QShortcut(QKeySequence("Ctrl+N"), this);
    QObject::connect(n, &QShortcut::activated, this, [this]() { act("new_radiogram"); });
    // Ctrl+C clears the form, unless text is selected in a box (then it only copies)
    qApp->installEventFilter(new FnFilter(this, [this](QObject *o, QEvent *e) {
        if (e->type() != QEvent::KeyPress) return false;
        auto *k = static_cast<QKeyEvent *>(e);
        if (k->key() != Qt::Key_C || (k->modifiers() & ~Qt::KeypadModifier) != Qt::ControlModifier) return false;
        auto *w = qobject_cast<QWidget *>(o);
        if (!w || w->window() != this) return false;
        bool handled = false;
        clear_shortcut_or_copy(handled);
        return handled;
    }));
}

RadiogramApp::~RadiogramApp() = default;

void RadiogramApp::clear_shortcut_or_copy(bool &handled) {
    QWidget *w = QApplication::focusWidget();
    if (auto *e = qobject_cast<QLineEdit *>(w); e && e->hasSelectedText()) return;
    if (auto *t = qobject_cast<QPlainTextEdit *>(w); t && t->textCursor().hasSelection()) return;
    if (auto *t = qobject_cast<QTextEdit *>(w); t && t->textCursor().hasSelection()) return;
    QString tab = active_tab();
    if (tab == "notes" || tab == "service" || tab == "hxi" || tab == "map" || tab == "nets") return;
    act("clear_form");
    handled = true;
}

// ================================================================ AppBase
void RadiogramApp::setStatus(const QString &text) {
    if (status_label) status_label->setText(text);
}

void RadiogramApp::updateTitle() {
    bool unsaved = dirty || (ics && ics->dirty) || (notes && notes->dirty);
    setWindowTitle(APP_TITLE + (unsaved ? " *" : ""));
}

void RadiogramApp::refreshToolTab() {
    QString tab = hxi ? active_tab() : QString();
    if (tab == "service") service->refresh();
    else if (tab == "hxi") hxi->refresh();
}

QPair<QDateTime, QString> RadiogramApp::nowTime() {
    if (opt_now.get() == "local") return {zone_now(opt_zone.get()).first, "L"};
    return {QDateTime::currentDateTimeUtc(), "Z"};
}

QPair<QString, QString> RadiogramApp::now_parts() {
    auto [t, mark] = nowTime();
    return {MONTHS[t.date().month() - 1] + " " + QString::number(t.date().day()), t.toString("HHmm") + mark};
}

bool RadiogramApp::okToReplace(const QString &what, const QString &old, const QString &now) {
    return mb::askyesno("Update date and time?",
                        what + " already has: " + old + "\n\nOK to update it to now: " + now + "?", this);
}

// ================================================================ menus
void RadiogramApp::build_menu() {
    QMenuBar *bar = menuBar();
    QMenu *files = bar->addMenu("Files");
    files->addAction("Open Database...", this, [this]() { open_database(); });
    files->addAction("New Database...", this, [this]() { new_database(); });
    files->addSeparator();
    files->addAction("File Location", this, [this]() { choose_file_location(); });
    files->addAction("Backup", this, [this]() { backup_data(); });
    files->addAction("Restore Backup...", this, [this]() { restore_backup(); });
    files->addSeparator();
    QMenu *imp = files->addMenu("Import");
    QMenu *exp = files->addMenu("Export");
    for (const auto &[label, table] : QList<QPair<QString, QString>>{
             {"RadioGrams...", "radiograms"}, {"ICS 213 Messages...", "ics213"}, {"Notes...", "notes"}}) {
        QString t = table;
        imp->addAction(label, this, [this, t]() { import_records(t); });
        exp->addAction(label, this, [this, t]() { export_records(t); });
    }

    QMenu *view = bar->addMenu("View");
    QMenu *tabs_menu = view->addMenu("Tabs");
    for (int i = 0; i < tabCount(); ++i) {
        QStringList t = tabRow(i);
        QAction *a = tabs_menu->addAction(t[0]);
        a->setCheckable(true);
        a->setChecked(true);
        QString name = t[1];
        QObject::connect(a, &QAction::triggered, this, [this, name]() { view_toggled(name); });
        view_actions[name] = a;
    }
    tabs_menu->addSeparator();
    tabs_menu->addAction("Show All Tabs", this, [this]() { view_all(); });

    QMenu *fonts = view->addMenu("Fonts");
    font_defaults_action = fonts->addAction("Use Defaults");
    font_defaults_action->setCheckable(true);
    font_defaults_action->setChecked(fonts_are_defaults());
    QObject::connect(font_defaults_action, &QAction::triggered, this, [this](bool on) {
        if (on) {
            opt_font_ui.set("");
            opt_font_fixed.set("");
            for (Var *tv : opt_font_tab) tv->set("");
            for (Var *tv : opt_font_tab_input) tv->set("");
            for (Var *tv : opt_font_tab_list) tv->set("");
            for (Var *tv : opt_font_tab_pdf) tv->set("");
            opt_font_pdf.set(default_pdf_family());
            font_changed();
        } else {
            font_defaults_action->setChecked(fonts_are_defaults());
        }
    });
    QStringList choices = font_choices();
    auto add_group = [&](const QString &heading, Var *var, const QString &system_family, bool with_system,
                         QMenu *parent = nullptr, const QString &first_label = QString()) {
        QMenu *sub = (parent ? parent : fonts)->addMenu(heading);
        auto *grp = new QActionGroup(sub);
        QList<QPair<QString, QString>> items;
        if (with_system)
            items << qMakePair(first_label.isEmpty() ? QString("System (%1)").arg(system_family) : first_label, QString());
        for (const auto &f : choices) items << qMakePair(f, f);
        for (const auto &[label, value] : items) {
            QAction *a = sub->addAction(label);
            if (with_system && value.isEmpty()) sub->addSeparator();
            a->setCheckable(true);
            a->setActionGroup(grp);
            a->setChecked(var->get() == value);
            QString val = value;
            QObject::connect(a, &QAction::triggered, this, [this, var, val]() {
                var->set(val);
                font_changed();
            });
            font_actions << qMakePair(a, std::make_pair(var, value));
        }
    };
    fonts->addSeparator();
    // Outside the tabs, and the starting point for every tab.
    QMenu *prog = fonts->addMenu("Program");
    add_group("Menus, toolbar, tab names and windows", &opt_font_ui, system_ui_family, true, prog);
    add_group("Word blocks and text windows", &opt_font_fixed, system_fixed_family, true, prog);
    add_group("PDF files", &opt_font_pdf, QString(), false, prog);
    fonts->addSeparator();
    // Each tab keeps its own fonts.
    for (int i = 0; i < tabCount(); ++i) {
        QStringList t = tabRow(i);
        QMenu *tm = fonts->addMenu(t[0] + " tab");
        QString same = "Same as Program";
        if (t[1] == "nets") {
            add_group("Labels", opt_font_tab[t[1]], QString(), true, tm, same);
            add_group("Fields", opt_font_tab_input[t[1]], QString(), true, tm, same);
            add_group("List", opt_font_tab_list[t[1]], QString(), true, tm, same);
            add_group("PDF files", opt_font_tab_pdf[t[1]], QString(), true, tm, same);
            continue;
        }
        if (t[1] == "map") {
            add_group("Labels", opt_font_tab[t[1]], QString(), true, tm, same);
            add_group("Map labels", opt_font_tab_input[t[1]], QString(), true, tm, same);
            continue;
        }
        add_group("Labels", opt_font_tab[t[1]], QString(), true, tm, same);
        add_group(t[1] == "notes" ? "Fields and the note" : "Fields and word blocks", opt_font_tab_input[t[1]],
                  QString(), true, tm, same);
        add_group("List", opt_font_tab_list[t[1]], QString(), true, tm, same);
        add_group("PDF files", opt_font_tab_pdf[t[1]], QString(), true, tm, same);
    }
    QMenu *theme = view->addMenu("Theme");
    auto *theme_grp = new QActionGroup(theme);
    for (const auto &[label, value] : QList<QPair<QString, QString>>{{"Light", "light"}, {"Dark", "dark"}, {"Blue night", "blue_night"}, {"Blue day", "blue_day"}, {"Red night", "red_night"}, {"Red day", "red_day"}, {"Purple night", "purple_night"}, {"Purple day", "purple_day"}, {"Green night", "green_night"}, {"Green day", "green_day"}}) {
        QAction *a = theme->addAction(label);
        a->setCheckable(true);
        a->setActionGroup(theme_grp);
        a->setChecked(opt_theme.get() == value);
        QString val = value;
        QObject::connect(a, &QAction::triggered, this, [this, val]() {
            opt_theme.set(val);
            theme_changed();
        });        if (val == "dark" || (val.endsWith("_day") && val != "green_day")) theme->addSeparator();
    }

    radiogram_menu = bar->addMenu("RadioGram");
    QObject::connect(radiogram_menu, &QMenu::aboutToShow, this, [this]() { fill_radiogram_menu(); });
    fill_radiogram_menu();

    QMenu *logs = bar->addMenu("Logs");
    logs->addAction("ICS 309 Communications Log...", this, [this]() { comm_log(); });

    QMenu *options = bar->addMenu("Options");
    auto *now_grp = new QActionGroup(options);
    for (const auto &[label, value] : QList<QPair<QString, QString>>{{"Now button: UTC time (e.g. 0215Z)", "utc"},
                                                                     {"Now button: local time (e.g. 2115L)", "local"}}) {
        QAction *a = options->addAction(label);
        a->setCheckable(true);
        a->setActionGroup(now_grp);
        a->setChecked(opt_now.get() == value);
        QString val = value;
        QObject::connect(a, &QAction::triggered, this, [this, val]() {
            opt_now.set(val);
            save_options();
        });
    }
    options->addSeparator();
    QMenu *zones = options->addMenu("Time Zone");
    auto *zone_grp = new QActionGroup(zones);
    auto add_zone = [&](const QString &label, const QString &value) {
        QAction *a = zones->addAction(label);
        a->setCheckable(true);
        a->setActionGroup(zone_grp);
        a->setChecked(opt_zone.get() == value);
        QString val = value;
        QObject::connect(a, &QAction::triggered, this, [this, val]() {
            opt_zone.set(val);
            zone_changed();
            if (nets_retime) nets_retime();
        });
    };
    add_zone(QString("System time zone (%1)").arg(system_zone_abbrev()), SYSTEM_ZONE);
    zones->addSeparator();
    for (const auto &name : time_zone_names()) add_zone(name, name);
    options->addSeparator();
    options->addAction("My Station...", this, [this]() { edit_my_station(); });
    options->addAction("Auto Backup...", this, [this]() { edit_auto_backup(); });

    help_menu = bar->addMenu("Help");
    help_menu->addAction("User Guide", this, [this]() { show_help(); });
    help_menu->addAction("ProWords", this, [this]() { show_prowords(); });
    help_menu->addAction("ARL Numbered Texts", this, [this]() { show_arl(); });
    help_menu->addAction("Precedence", this, [this]() { show_precedence(); });
    help_menu->addAction("HX Codes", this, [this]() { show_hx_codes(); });
    future_sep = help_menu->addSeparator();
    future_action = help_menu->addAction("Future", this, [this]() { show_future(); });
    future_sep->setVisible(false);
    future_action->setVisible(false);
}

void RadiogramApp::update_future_menu() {
    // Help > Future is shown only while AD8MP is the amateur station in 'received at'
    bool want = val("rx_station").trimmed().toUpper() == "AD8MP";
    future_sep->setVisible(want);
    future_action->setVisible(want);
}

void RadiogramApp::fill_radiogram_menu() {
    QMenu *menu = radiogram_menu;
    menu->clear();
    QString form = nb ? active_form() : "arrl";
    if (form == "arrl") {
        menu->addAction("RadioGram Text", this, [this]() { show_text(); });
        menu->addAction("Service Message", this, [this]() { show_tab("service"); });
        menu->addSeparator();
        menu->addAction("Book...", this, [this]() { book_window(); });
        menu->addAction("Add to Book", this, [this]() { add_to_book(); });
        menu->addAction("Receive Book...", this, [this]() { receive_book(); });
    } else if (form == "ics") {
        menu->addAction("ICS 213 Text", this, [this]() { ics->show_text(); });
        menu->addAction("ICS 213 Radiogram (HXI)", this, [this]() { show_tab("hxi"); });
    }
    if (form == "arrl" || form == "ics") menu->addSeparator();
    menu->addAction("Export .txt", this, [this]() { act("export_txt"); });
    menu->addAction("Create PDF", this, [this]() { act("pdf"); });
    menu->addAction("WinLink text", this, [this]() { act("winlink"); });
    if (form == "arrl" || form == "ics") menu->addAction("Send by Voice", this, [this]() { act("send"); });
}

void RadiogramApp::announce_migration() {
    if (!db->migration_note.isEmpty()) {
        mb::showinfo("Data file converted", db->migration_note, this);
        db->migration_note.clear();
    }
}

// ================================================================ the window
void RadiogramApp::build_ui() {
    build_menu();
    auto *central = new QWidget;
    setCentralWidget(central);
    auto *outer = new QVBoxLayout(central);
    outer->setContentsMargins(6, 6, 6, 0);
    outer->setSpacing(0);

    // ---- toolbar
    auto *toolbar = new QHBoxLayout;
    toolbar->setSpacing(4);
    lbl_clock = new QLabel;
    setFontRole(lbl_clock, "clock");
    lbl_clock->setFont(roleFont("clock", mono));
    struct Tool { QString text; QString name; QString tip; };
    QList<Tool> tools = {
        {"New", "new_radiogram", "Start a new message   (Ctrl+N)"},
        {"Clear", "clear_form", "Clear all fields   (Ctrl+C)"},
        {"Duplicate", "duplicate", "Copy this message into a new one"},
        {"Delete", "delete_current", "Delete this message"},
        {"Save", "save", "Save this message   (Ctrl+S)"},
        {"clock", "", ""},
        {"Text", "show_text", "Show this form as plain text, with a Copy button (as RadioGram > RadioGram Text / ICS 213 Text)"},
        {"PDF", "pdf", "Create a PDF of this form and open it"},
        {"WinLink", "winlink", "Make WinLink text of this form to copy into a WinLink message"},
        {"Send", "send", "Show the words to say to send this message by voice"}};
    for (const auto &t : tools) {
        if (t.text == "clock") {
            toolbar->addSpacing(12);
            toolbar->addWidget(lbl_clock);
            toolbar->addSpacing(12);
            continue;
        }
        QString name = t.name;
        auto *b = button(t.text, [this, name]() { act(name); });
        tip(b, t.tip);
        toolbar->addWidget(b);
    }
    toolbar->addStretch(1);
    outer->addLayout(toolbar);
    outer->addSpacing(6);
    auto *sep = new QFrame;
    sep->setFrameShape(QFrame::HLine);
    sep->setFrameShadow(QFrame::Sunken);
    outer->addWidget(sep);
    outer->addSpacing(6);

    paned = new QSplitter(Qt::Horizontal);
    paned->setChildrenCollapsible(false);
    outer->addWidget(paned, 1);

    // ---- right of the divider: the stored lists (the one of the form showing)
    list_box = new QWidget;
    auto *lb = new QVBoxLayout(list_box);
    lb->setContentsMargins(4, 0, 0, 0);
    arrl_list = new QWidget;
    auto *left = new QVBoxLayout(arrl_list);
    left->setContentsMargins(0, 0, 0, 0);
    left->setSpacing(2);
    auto *title = new QLabel("RadioGrams");
    setFontRole(title, "bold");
    title->setFont(roleFont("bold", mono));
    left->addWidget(title);
    auto *head = new QHBoxLayout;
    head->addWidget(new QLabel("Search for RadioGrams"));
    head->addStretch(1);
    auto *ns = new QCheckBox("Not Sent");
    ns->setFocusPolicy(Qt::NoFocus);
    opt_open_first.bind(ns, "1", "0", [this]() { open_first_clicked(); });
    tip(ns, "Ticked: radiograms not yet sent (no Sent to) and not delivered (no DLVD date) stay at the top of the "
            "list. Untick to sort the whole list by the column only.");
    head->addWidget(ns);
    left->addSpacing(4);
    left->addLayout(head);
    auto *search = new QLineEdit;
    search_var.bind(search);
    search_var.trace([this]() { refresh_list(current_id); });
    left->addWidget(search);
    left->addSpacing(2);
    build_tree(left);
    lb->addWidget(arrl_list, 1);

    // ---- left of the divider: the tabs (a bar of coloured labels over the pages)
    auto *right = new QWidget;
    auto *rl = new QVBoxLayout(right);
    rl->setContentsMargins(0, 0, 0, 0);
    rl->setSpacing(0);
    tab_bar = new QWidget;
    auto *tbl = new QHBoxLayout(tab_bar);
    tbl->setContentsMargins(0, 0, 0, 0);
    tbl->setSpacing(2);
    rl->addWidget(tab_bar);
    tab_line = new QWidget;
    tab_line->setFixedHeight(4);
    tab_line->setAutoFillBackground(true);
    rl->addWidget(tab_line);
    rl->addSpacing(4);
    nb = new QStackedWidget;
    rl->addWidget(nb, 1);
    QMap<QString, QWidget *> tabs;
    for (int i = 0; i < tabCount(); ++i) {
        QStringList t = tabRow(i);
        auto *page = new QWidget;
        tabs[t[1]] = page;
        bool scroll = t[1] == "arrl" || t[1] == "ics";
        if (scroll) {
            auto *sa = new QScrollArea;
            sa->setWidgetResizable(true);
            sa->setFrameShape(QFrame::NoFrame);
            sa->setWidget(page);
            nb->addWidget(sa);
        } else {
            nb->addWidget(page);
        }
        auto *lbl = new QLabel(t[0]);
        lbl->setCursor(Qt::PointingHandCursor);
        tbl->addWidget(lbl, 0, Qt::AlignBottom);
        Hook::of(lbl)->press.push_back([this, i]() {
            nb->setCurrentIndex(i);
            tab_changed();
        });
        tab_labels << qMakePair(lbl, t[1]);
    }
    tbl->addStretch(1);
    build_edit_tab(tabs["arrl"]);

    paned->addWidget(right);
    paned->addWidget(list_box);
    paned->setStretchFactor(0, 4);
    paned->setStretchFactor(1, 1);

    status_label = new QLabel;
    status_label->setFrameShape(QFrame::StyledPanel);
    status_label->setFrameShadow(QFrame::Sunken);
    statusBar()->addWidget(status_label, 1);
    statusBar()->setSizeGripEnabled(true);

    ics = new ICS213Panel(this, tabs["ics"]);
    notes = new NotesPanel(this, tabs["notes"]);
    lb->addWidget(ics->list_frame, 1);
    lb->addWidget(notes->list_frame, 1);
    service = new ServicePanel(this, tabs["service"]);
    hxi = new RadiogramICSPanel(this, tabs["hxi"]);
    build_map_tab(tabs["map"]);
    build_nets_tab(this, tabs["nets"]);
    paint_tabs();
}

void RadiogramApp::paint_tabs() {
    int shown = nb ? nb->currentIndex() : 0;
    for (int i = 0; i < tab_labels.size(); ++i) {
        QStringList t = tabRow(i);
        bool on = i == shown;
        QString colour = on ? t[3] : t[4];
        QLabel *lbl = tab_labels[i].first;
        lbl->setStyleSheet(QString("QLabel { background: %1; color: #000000; border: 1px solid #000000; "
                                   "padding: %2px 12px; }")
                               .arg(colour)
                               .arg(on ? 6 : 3));
        lbl->setFont(roleFont(on ? "bold" : "plain", mono));
        if (on) tab_line->setStyleSheet(QString("background: %1;").arg(t[3]));
    }
}

void RadiogramApp::apply_view() {
    for (auto &[lbl, name] : tab_labels) lbl->setVisible(view_actions[name]->isChecked());
    paint_tabs();
}

void RadiogramApp::show_tab(const QString &name) {
    if (!view_actions[name]->isChecked()) {
        view_actions[name]->setChecked(true);
        save_view();
        apply_view();
    }
    for (int i = 0; i < tabCount(); ++i)
        if (tabRow(i)[1] == name) nb->setCurrentIndex(i);
    tab_changed();
}

void RadiogramApp::save_view() {
    QJsonObject cfg = load_config();
    QJsonArray hidden;
    for (int i = 0; i < tabCount(); ++i) {
        QString n = tabRow(i)[1];
        if (!view_actions[n]->isChecked()) hidden << n;
    }
    cfg["hidden_tabs"] = hidden;
    save_config(cfg);
}

void RadiogramApp::view_toggled(const QString &name) {
    QStringList shown;
    for (int i = 0; i < tabCount(); ++i)
        if (view_actions[tabRow(i)[1]]->isChecked()) shown << tabRow(i)[1];
    if (shown.isEmpty()) {
        view_actions[name]->setChecked(true);
        setStatus("At least one tab must stay on");
        return;
    }
    QString was = active_tab();
    apply_view();
    save_view();
    if (!view_actions[was]->isChecked())
        for (int i = 0; i < tabCount(); ++i)
            if (tabRow(i)[1] == shown[0]) nb->setCurrentIndex(i);
    tab_changed();
}

void RadiogramApp::view_all() {
    for (auto *a : view_actions) a->setChecked(true);
    apply_view();
    save_view();
}

QString RadiogramApp::active_tab() const {
    int i = nb ? nb->currentIndex() : 0;
    return i >= 0 && i < tabCount() ? tabRow(i)[1] : QString("arrl");
}

QString RadiogramApp::active_form() const {
    int i = nb ? nb->currentIndex() : 0;
    return i >= 0 && i < tabCount() ? tabRow(i)[2] : QString("arrl");
}

void RadiogramApp::act(const QString &name) {
    FormPanel *f = forms().value(active_form());
    if (!f) return;
    if (name == "new_radiogram") f->new_radiogram();
    else if (name == "clear_form") f->clear_form();
    else if (name == "duplicate") f->duplicate();
    else if (name == "delete_current") f->delete_current();
    else if (name == "save") f->save();
    else if (name == "show_text") f->show_text();
    else if (name == "pdf") f->pdf();
    else if (name == "winlink") f->winlink();
    else if (name == "send") f->send();
    else if (name == "export_txt") f->export_txt();
}

void RadiogramApp::tab_changed() {
    paint_tabs();
    if (!notes) return;
    QString shown = active_form();
    QMap<QString, QWidget *> frames{{"arrl", arrl_list}, {"ics", ics->list_frame}, {"notes", notes->list_frame}};
    for (auto it = frames.begin(); it != frames.end(); ++it) it.value()->setVisible(it.key() == shown);
    list_box->setVisible(shown != "map" && shown != "nets"); // Map and Nets have their own lists
    apply_open_tab_fonts();
    refreshToolTab();
}

bool RadiogramApp::confirm_discard_all(const QString &prompt) {
    for (FormPanel *f : {static_cast<FormPanel *>(this), static_cast<FormPanel *>(ics), static_cast<FormPanel *>(notes)})
        if (!f->confirm_discard(prompt)) return false;
    return true;
}

double RadiogramApp::font_scale() {
    QString sample = "NUMBER 207 ROUTINE W1AW 1830Z JUL 1 abc";
    QFont sys(system_ui_family);
    sys.setPointSizeF(QApplication::font().pointSizeF());
    double a = QFontMetrics(QApplication::font()).horizontalAdvance(sample);
    double b = std::max(1, QFontMetrics(sys).horizontalAdvance(sample));
    return std::max(0.6, std::min(2.0, a / b));
}

void RadiogramApp::scale_columns() {
    // the column widths are given for Tk's pixels at 96 dpi; follow the screen and font
    double scale = font_scale() * std::max(1.0, logicalDpiX() / 96.0) * 1.15;
    for (FormPanel *f : forms())
        for (int i = 0; i < f->list_columns.size(); ++i) f->tree->setColumnWidth(i, int(f->list_columns[i].width * scale));
}

void RadiogramApp::fit_layout() {
    scale_columns();
    QWidget *page = qobject_cast<QScrollArea *>(nb->widget(0)) ? qobject_cast<QScrollArea *>(nb->widget(0))->widget()
                                                              : nb->widget(0);
    int edit_w = page->sizeHint().width() + 40;
    int edit_h = page->sizeHint().height();
    int list_w = 40;
    for (int i = 0; i < tree->columnCount(); ++i) list_w += tree->columnWidth(i);
    QRect scr = screen() ? screen()->availableGeometry() : QRect(0, 0, 1600, 1000);
    int total = std::min(edit_w + list_w + 30, scr.width() - 20);
    int extra_h = menuBar()->sizeHint().height() + statusBar()->sizeHint().height() + 140;
    int height = std::min(edit_h + extra_h, scr.height() - 40);
    resize(total, height);
    move(scr.x() + std::max(0, (scr.width() - frameGeometry().width()) / 2),
         scr.y() + std::max(0, (scr.height() - frameGeometry().height()) / 2 - 20));
    setMinimumSize(std::min(total, 900), std::min(height, 600));
    sash_at = std::min(edit_w, total - 250);
    paned->setSizes({sash_at, std::max(250, total - sash_at)});
}

// ================================================================ the RadioGram form
QLineEdit *RadiogramApp::field(QBoxLayout *row, const QString &label, const QString &key, int width) {
    QLineEdit *w = labeled_entry(row, label, v[key].get(), width);
    widgets[key] = w;
    return w;
}

QLineEdit *RadiogramApp::grid_entry(QGridLayout *g, int r, const QString &label, const QString &key, int width) {
    auto *l = new QLabel(label);
    l->setMinimumWidth(QFontMetrics(l->font()).horizontalAdvance('0') * 16);
    g->addWidget(l, r, 0);
    auto *e = new QLineEdit;
    setCharsWidth(e, width);
    v[key]->bind(e);
    g->addWidget(e, r, 1, Qt::AlignLeft);
    widgets[key] = e;
    return e;
}

void RadiogramApp::build_edit_tab(QWidget *tab) {
    auto *lay = new QVBoxLayout(tab);
    lay->setContentsMargins(6, 6, 6, 6);
    lay->setSpacing(6);
    // ---- header
    QBoxLayout *hdr;
    lay->addWidget(group("Preamble", &hdr));
    auto *row1 = hrow(hdr);
    field(row1, "Number", "number", 7);
    QLabel *prec_title = nullptr;
    QLineEdit *prec = labeled_entry(row1, "Precedence", v["precedence"].get(), 18, &prec_title);
    widgets["precedence"] = prec;
    onFocusOut(prec, [this]() { prec_focus_out(); });
    tip(prec, precedence_tip());
    tip(prec_title, precedence_tip());
    QLabel *hx_title = nullptr;
    QLineEdit *hx = labeled_entry(row1, "HX code", v["hx_code"].get(), 21, &hx_title);
    widgets["hx_code"] = hx;
    onFocusOut(hx, [this]() { hx_focus_out(); });
    onKey(hx, Qt::Key_Return, [this]() {
        hx_focus_out();
        return false;
    });
    tip(hx, hx_tip());
    tip(hx_title, hx_tip());
    field(row1, "Station of origin", "station_origin", 10);
    {
        auto *chk = new QWidget;
        auto *cl = new QVBoxLayout(chk);
        cl->setContentsMargins(4, 2, 4, 2);
        cl->setSpacing(1);
        cl->addWidget(new QLabel("Check"));
        check_entry = new QLineEdit;
        setCharsWidth(check_entry, 7);
        v["check_text"]->bind(check_entry);
        cl->addWidget(check_entry);
        row1->addWidget(chk, 0, Qt::AlignBottom);
    }
    field(row1, "Place of origin", "place_origin", 24);
    field(row1, "Time filed", "time_filed", 7);
    field(row1, "Date", "date_filed", 6);
    QPushButton *now_btn = nullptr;
    nowBox(row1, "Now", [this]() { fill_now(); }, &now_btn);
    tip(now_btn, "Fill in Time filed and Date with the time now: UTC (e.g. 0215Z) or local time (e.g. 2115L), as "
                 "chosen in Options");
    {
        auto *opts = new QWidget;
        auto *ol = new QVBoxLayout(opts);
        ol->setContentsMargins(10, 2, 4, 2);
        ol->setSpacing(0);
        ol->addWidget(lock_checkbox());
        auto *ac = new QCheckBox("Auto Check");
        ac->setFocusPolicy(Qt::NoFocus);
        auto_check.bind(ac, "1", "0", [this]() { on_change(); });
        ol->addWidget(ac);
        auto *arl_cb = new QCheckBox("ARL");
        arl_cb->setFocusPolicy(Qt::NoFocus);
        arl.bind(arl_cb, "1", "0", [this]() { arl_clicked(); });
        ol->addWidget(arl_cb);
        new HoverPanel(arl_cb, [this]() { return arl_panel_content(); });
        row1->addWidget(opts, 0, Qt::AlignBottom);
        lock_buttons = {now_btn, ac, arl_cb};
    }
    row1->addStretch(1);
    hx_hint = new QLabel;
    setFontRole(hx_hint, "hx");
    hx_hint->setFont(roleFont("hx", mono));
    hx_hint->setStyleSheet("color: #555555;");
    hdr->addSpacing(4);
    hdr->addWidget(hx_hint);

    // ---- address (left) and "This radio message was received at" (right)
    auto *side = new QHBoxLayout;
    side->setSpacing(8);
    lay->addLayout(side);
    QBoxLayout *addr_l;
    QGroupBox *addr = group("To (address)", &addr_l);
    auto *ag = new QGridLayout;
    ag->setVerticalSpacing(2);
    addr_l->addLayout(ag);
    addr_l->addStretch(1);
    struct F { QString label, key; int w; };
    int r = 0;
    for (const F &f : QList<F>{{"Name", "to_name", 50},
                               {"Street", "to_street", 50},
                               {"City, State, ZIP", "to_city", 50},
                               {"Telephone", "to_phone", 16},
                               {"Email", "to_email", 50}}) {
        QLineEdit *e = grid_entry(ag, r, f.label, f.key, f.w);
        if (f.key == "to_city") {
            lbl_zip = new QLabel;
            lbl_zip->setStyleSheet("color: #c00000;");
            ag->addWidget(lbl_zip, r, 2);
            onFocusOut(e, [this]() { check_zip(); });
        }
        ++r;
    }
    side->addWidget(addr, 0, Qt::AlignTop);
    side->addStretch(1);
    QBoxLayout *rx_l;
    QGroupBox *rx = group("This radio message was received at", &rx_l);
    auto *rg = new QGridLayout;
    rg->setVerticalSpacing(2);
    rx_l->addLayout(rg);
    {
        auto *l = new QLabel("Amateur station");
        l->setMinimumWidth(QFontMetrics(l->font()).horizontalAdvance('0') * 16);
        rg->addWidget(l, 0, 0);
        auto *first = new QHBoxLayout;
        auto *e1 = new QLineEdit;
        setCharsWidth(e1, 12);
        v["rx_station"]->bind(e1);
        widgets["rx_station"] = e1;
        first->addWidget(e1);
        first->addSpacing(12);
        first->addWidget(new QLabel("Phone"));
        first->addSpacing(4);
        auto *e2 = new QLineEdit;
        setCharsWidth(e2, 16);
        v["rx_phone"]->bind(e2);
        widgets["rx_phone"] = e2;
        first->addWidget(e2);
        first->addStretch(1);
        rg->addLayout(first, 0, 1);
    }
    r = 1;
    for (const F &f : QList<F>{{"Name", "rx_name", 30}, {"Street", "rx_street", 56}, {"City, State, ZIP", "rx_city", 56},
                               {"Email", "rx_email", 56}})
        grid_entry(rg, r++, f.label, f.key, f.w);
    onFocusOut(entry("rx_city"), [this]() { check_zip(); });
    {
        auto *btns = new QHBoxLayout;
        auto *b1 = button("Use my station", [this]() { use_my_station(); });
        tip(b1, "Fill these boxes with the station saved with 'Save as my station'. New radiograms start with it "
                "filled in.");
        lock_buttons << b1;
        auto *b2 = button("Save as my station", [this]() { save_my_station(); });
        tip(b2, "Remember these boxes as your station for new radiograms");
        lbl_rx_zip = new QLabel;
        lbl_rx_zip->setStyleSheet("color: #c00000;");
        btns->addWidget(b1);
        btns->addSpacing(6);
        btns->addWidget(b2);
        btns->addSpacing(8);
        btns->addWidget(lbl_rx_zip);
        btns->addStretch(1);
        rg->addLayout(btns, 5, 1);
    }
    rx_l->addStretch(1);
    side->addWidget(rx, 0, Qt::AlignTop);

    // ---- the delivery OP NOTE
    QBoxLayout *hnd;
    lay->addWidget(group("Op Note (delivery, optional)", &hnd));
    {
        auto *row = hrow(hnd);
        auto *e = new QLineEdit;
        v["handling"]->bind(e);
        widgets["handling"] = e;
        row->addWidget(e, 9);
        row->addStretch(1);
        hnd->addWidget(dimLabel("e.g. WORKDAY ONLY. Sent as OP NOTE after the telephone; not part of the message "
                                "delivered to the addressee."));
    }

    // ---- message text
    QBoxLayout *txt;
    lay->addWidget(group("Message text", &txt));
    body_grid = new WordGrid(nullptr, [this]() { on_change(); }, mono, [this]() { limit_notice(); },
                             [this]() { focus("signature"); }, [this]() { check_on_exit(); });
    body_grid->setHeightScale(1.07); // David: message text 7% taller on the RadioGram tab
    txt->addWidget(body_grid, 0, Qt::AlignHCenter);
    {
        auto *tools = hrow(txt);
        lbl_count = new QLabel("Words: 0");
        tools->addWidget(lbl_count);
        tools->addSpacing(12);
        tools->addWidget(dimLabel("Space or Tab moves to the next block; Enter goes to the signature; arrow keys move "
                                  "between blocks."));
        tools->addStretch(1);
        auto *exc = new QCheckBox("Exception");
        exc->setFocusPolicy(Qt::NoFocus);
        v["exception"]->bind(exc, "X", "");
        tools->addWidget(exc);
        lock_buttons << exc;
        tip(exc, QString("Tick to allow more than %1 words in the message text.").arg(WORD_LIMIT));
    }

    // ---- signature
    QBoxLayout *sig;
    lay->addWidget(group("Signature", &sig));
    {
        auto *row = hrow(sig);
        auto *e = new QLineEdit;
        v["signature"]->bind(e);
        widgets["signature"] = e;
        row->addWidget(e, 9);
        row->addStretch(1);
        auto *sop = hrow(sig);
        sop->addWidget(new QLabel("Op Note (reply, optional)"));
        sop->addSpacing(6);
        auto *e2 = new QLineEdit;
        v["sig_op_note"]->bind(e2);
        widgets["sig_op_note"] = e2;
        sop->addWidget(e2, 9);
        sop->addStretch(1);
        tip(e2, "Sent as OP NOTE after the signature, e.g. REPLY VIA N1ABC AT WA1ABC BBS CT. For the handling "
                "operators; not normally delivered.");
    }

    // ---- station log
    QBoxLayout *log;
    lay->addWidget(group("Station log", &log));
    {
        auto *r1 = hrow(log);
        field(r1, "Rec'd from", "rcvd_from", 22);
        field(r1, "Net", "rcvd_net", 8);
        field(r1, "Time", "rcvd_time", 6);
        field(r1, "Date", "rcvd_date", 7);
        log_now_button(r1, "rcvd_dt", "received");
        field(r1, "Sent to", "sent_to", 22);
        field(r1, "Net", "sent_net", 8);
        field(r1, "Time", "sent_time", 6);
        field(r1, "Date", "sent_date", 7);
        log_now_button(r1, "sent_dt", "sent");
        auto *rb = button("Records...", [this]() { open_records(); });
        r1->addSpacing(8);
        r1->addWidget(rb, 0, Qt::AlignBottom);
        r1->addStretch(1);
        tip(rb, "ORIG (the person the message was taken from) and DLVD (delivery) records");
        lbl_tds = new QLabel;
        log->addSpacing(2);
        log->addWidget(lbl_tds);
        tip(lbl_tds, "NTS 2.0 Traffic Delivery Standard: end-to-end limits from filing are EMERGENCY 30 minutes, "
                     "Priority 2 hours, Welfare 24 hours, Certified 48 hours, Routine 5 days; each station relays "
                     "within the same time (Routine 3 days). Worked out from Date and Time filed and the station log.");
    }
    lay->addStretch(1);
}

QList<QWidget *> RadiogramApp::lock_entries() {
    QList<QWidget *> out = FormPanel::lock_entries();
    out << check_entry;
    return out;
}

void RadiogramApp::log_now_button(QBoxLayout *row, const QString &key, const QString &what) {
    auto *b = button("Now", [this, key]() { log_now(key); }, 5);
    row->addWidget(b, 0, Qt::AlignBottom);
    row->addSpacing(6);
    lock_buttons << b;
    tip(b, "Fill in the Time and Date the message was " + what +
               ": now, in UTC (1420Z and DEC 2) or local time (0920L), as chosen in Options");
}

// ================================================================ clock and Now buttons
static QString clock_stamp(const QDateTime &t) {
    return MONTHS[t.date().month() - 1] + " " + QString::number(t.date().day()) + " " + t.toString("HHmm");
}

QDateTime RadiogramApp::show_clock() {
    QDateTime utc = QDateTime::currentDateTimeUtc();
    auto [local, abbr] = zone_now(opt_zone.get(), utc);
    lbl_clock->setText("Local: " + clock_stamp(local) + " " + abbr + "\nUTC:   " + clock_stamp(utc) + "Z");
    return utc;
}

void RadiogramApp::tick_clock() {
    QDateTime utc = show_clock();
    show_tds();
    if (active_form() == "arrl" && !(tds_tick % 5)) refresh_list(current_id);
    ++tds_tick;
    int wait = (60 - utc.time().second()) * 1000 - utc.time().msec() + 50;
    QTimer::singleShot(wait, this, [this]() { tick_clock(); });
}

void RadiogramApp::fill_now() {
    auto [date, hhmm] = now_parts();
    QStringList oldp;
    for (const auto &x : {val("date_filed").trimmed(), val("time_filed").trimmed()})
        if (!x.isEmpty()) oldp << x;
    QString old = oldp.join(" ");
    if (!old.isEmpty() && !okToReplace("Time filed and Date", old, date + " " + hhmm)) return;
    var("time_filed").set(hhmm);
    var("date_filed").set(date);
}

void RadiogramApp::log_now(const QString &key) {
    auto [date_key, time_key] = LOG_SPLIT.value(key);
    auto [date, hhmm] = now_parts();
    QStringList oldp;
    for (const auto &x : {val(date_key).trimmed(), val(time_key).trimmed()})
        if (!x.isEmpty()) oldp << x;
    QString old = oldp.join(" ");
    QString what = key == "rcvd_dt" ? "Rec'd from Time and Date" : "Sent to Time and Date";
    if (!old.isEmpty() && old != date + " " + hhmm && !okToReplace(what, old, date + " " + hhmm)) return;
    var(date_key).set(date);
    var(time_key).set(hhmm);
}

// ================================================================ options, fonts, theme
void RadiogramApp::save_options() {
    QJsonObject cfg = load_config();
    cfg["now_time"] = opt_now.get();
    cfg["time_zone"] = opt_zone.get();
    cfg["theme"] = opt_theme.get();
    cfg["font_ui"] = opt_font_ui.get();
    cfg["font_fixed"] = opt_font_fixed.get();
    cfg["font_pdf"] = opt_font_pdf.get();
    QJsonObject tf;
    for (auto it = opt_font_tab.begin(); it != opt_font_tab.end(); ++it)
        if (!it.value()->get().isEmpty()) tf[it.key()] = it.value()->get();
    cfg["tab_fonts"] = tf;
    QJsonObject ti;
    for (auto it = opt_font_tab_input.begin(); it != opt_font_tab_input.end(); ++it)
        if (!it.value()->get().isEmpty()) ti[it.key()] = it.value()->get();
    cfg["tab_input_fonts"] = ti;
    for (const auto &[key, m] : {std::make_pair(QString("tab_list_fonts"), &opt_font_tab_list),
                                 std::make_pair(QString("tab_pdf_fonts"), &opt_font_tab_pdf)}) {
        QJsonObject o;
        for (auto it = m->begin(); it != m->end(); ++it)
            if (!it.value()->get().isEmpty()) o[it.key()] = it.value()->get();
        cfg[key] = o;
    }
    save_config(cfg);
}

void RadiogramApp::apply_fonts() {
    QFont ui = QApplication::font();
    ui.setFamily(opt_font_ui.get().isEmpty() ? system_ui_family : opt_font_ui.get());
    QApplication::setFont(ui);
    QFont m = mono;
    m.setFamily(opt_font_fixed.get().isEmpty() ? system_fixed_family : opt_font_fixed.get());
    m.setStyleHint(QFont::TypeWriter);
    m.setPointSizeF(ui.pointSizeF());
    mono = m;
    bold = roleFont("bold", mono);
    if (centralWidget()) {
        applyRoleFonts(this, mono);
        for (auto &w : windows)
            if (w) applyRoleFonts(w, mono);
        paint_tabs();
    }
    if (notes) notes->set_family(ui.family());
    apply_tab_fonts();
}

// Fonts set per tab (View > Fonts > Screen text by tab): the screen text (labels, titles, buttons)
// and, separately, the input boxes and word blocks (the Message text included). Sizes and bold stay.
static bool in_word_grid(QWidget *w) {
    for (QWidget *p = w->parentWidget(); p; p = p->parentWidget())
        if (dynamic_cast<WordGrid *>(p)) return true;
    return false;
}

void RadiogramApp::apply_tab_fonts() {
    if (!nb || !centralWidget()) return;
    QString ui_family = QApplication::font().family();
    for (int i = 0; i < tabCount() && i < nb->count(); ++i) {
        QString name = tabRow(i)[1];
        QString fam = opt_font_tab.contains(name) ? opt_font_tab[name]->get() : QString();
        if (fam.isEmpty()) fam = ui_family;
        QString in_fam = opt_font_tab_input.contains(name) ? opt_font_tab_input[name]->get() : QString();
        QWidget *page = nb->widget(i);
        if (auto *sa = qobject_cast<QScrollArea *>(page); sa && sa->widget()) page = sa->widget();
        QFont pf = QApplication::font();
        pf.setFamily(fam);
        page->setFont(pf);
        for (QWidget *w : page->findChildren<QWidget *>()) {
            if (in_word_grid(w)) continue;
            QString role = w->property("fontRole").toString();
            bool input = qobject_cast<QLineEdit *>(w) || qobject_cast<QTextEdit *>(w) ||
                         qobject_cast<QPlainTextEdit *>(w) || qobject_cast<QAbstractSpinBox *>(w) ||
                         qobject_cast<QComboBox *>(w);
            if (input) {
                QFont f = role == "mono" ? mono : role.isEmpty() ? QApplication::font() : roleFont(role, mono);
                if (!in_fam.isEmpty()) f.setFamily(in_fam);
                w->setFont(f);
            } else if (!role.isEmpty() && role != "mono") {
                QFont f = roleFont(role, mono);
                f.setFamily(fam);
                w->setFont(f);
            }
        }
        QFont cells = mono;
        if (!in_fam.isEmpty()) cells.setFamily(in_fam);
        for (QWidget *w : page->findChildren<QWidget *>()) // WordGrid has no Q_OBJECT: test each widget
            if (auto *g = dynamic_cast<WordGrid *>(w)) g->setCellFont(cells);
        if (name == "notes" && notes) notes->set_family(in_fam.isEmpty() ? QApplication::font().family() : in_fam);
        if (name == "nets")
            if (QWidget *nt = page->findChild<QWidget *>("nets_table")) {
                QString lf = opt_font_tab_list.contains(name) ? opt_font_tab_list[name]->get() : QString();
                QFont f = QApplication::font();
                f.setFamily(lf.isEmpty() ? fam : lf);
                nt->setFont(f);
            }
        if (name == "map")
            if (QWidget *mv = page->findChild<QWidget *>("map_view")) {
                QFont f = QApplication::font();
                if (!in_fam.isEmpty()) f.setFamily(in_fam);
                mv->setFont(f);
            }
    }
    apply_open_tab_fonts();
}

// What follows the open tab: the list on the right, the PDF font and the Text / WinLink / Send windows.
void RadiogramApp::apply_open_tab_fonts() {
    if (!nb || !list_box) return;
    QString name = active_tab();
    auto pick = [&](const QMap<QString, Var *> &m) { return m.contains(name) ? m[name]->get() : QString(); };
    QString lf = pick(opt_font_tab_list);
    if (lf.isEmpty()) lf = QApplication::font().family();
    QFont base = QApplication::font();
    base.setFamily(lf);
    list_box->setFont(base);
    for (QWidget *w : list_box->findChildren<QWidget *>()) {
        QString role = w->property("fontRole").toString();
        QFont f = role.isEmpty() || role == "mono" ? base : roleFont(role, mono);
        f.setFamily(lf);
        w->setFont(f);
    }
    QString pf = pick(opt_font_tab_pdf);
    set_pdf_family(pf.isEmpty() ? opt_font_pdf.get() : pf);
    QString of = pick(opt_font_tab_input);
    out_font = QFont();
    if (!of.isEmpty() && name != "map") {
        out_font = mono;
        out_font.setFamily(of);
    }
}

bool RadiogramApp::fonts_are_defaults() {
    for (Var *tv : opt_font_tab)
        if (!tv->get().isEmpty()) return false;
    for (auto *m : {&opt_font_tab_input, &opt_font_tab_list, &opt_font_tab_pdf})
        for (Var *tv : *m)
            if (!tv->get().isEmpty()) return false;
    return opt_font_ui.get().isEmpty() && opt_font_fixed.get().isEmpty() && opt_font_pdf.get() == default_pdf_family();
}

void RadiogramApp::font_changed() {
    if (font_defaults_action) font_defaults_action->setChecked(fonts_are_defaults());
    for (auto &[a, vv] : font_actions) a->setChecked(vv.first->get() == vv.second);
    apply_fonts();
    apply_open_tab_fonts();
    save_options();
    scale_columns();
    setStatus("Fonts saved");
}

void RadiogramApp::zone_changed() {
    save_options();
    auto [t, abbr] = zone_now(opt_zone.get(), show_clock());
    setStatus("Local time zone: " + opt_zone.get() + " (" + abbr + ")");
}

void RadiogramApp::restyle_dim(QWidget *top) {
    QString colour = dark() ? ::dark("dim") : "#666666";
    for (QLabel *l : top->findChildren<QLabel *>())
        if (l->property("dim").toBool()) l->setStyleSheet("color: " + colour + ";");
    if (hx_hint && top == this) {
        bool warn = hx_warning();
        hx_hint->setStyleSheet(QString("color: %1;").arg(warn ? "#ff0000" : dark() ? ::dark("dim") : "#555555"));
    }
}

void RadiogramApp::apply_theme() {
    QString t = opt_theme.get();
    qApp->setStyleSheet(QString());
    if (t == "dark" || blue()) {
        QApplication::setStyle(QStyleFactory::create("Fusion"));
        QMap<QString, QString> c;
        if (blue()) c = theme_colours(t);
        else
            for (const char *k : {"bg", "fg", "field", "button", "active", "select", "border", "dim"}) c[k] = ::dark(k);
        QPalette p;
        QColor bg(c["bg"]), fg(c["fg"]), field(c["field"]), btn(c["button"]), sel(c["select"]), dim(c["dim"]);
        p.setColor(QPalette::Window, bg);
        p.setColor(QPalette::WindowText, fg);
        p.setColor(QPalette::Base, field);
        p.setColor(QPalette::AlternateBase, bg);
        p.setColor(QPalette::ToolTipBase, QColor("#ffffe0"));
        p.setColor(QPalette::ToolTipText, Qt::black);
        p.setColor(QPalette::Text, fg);
        p.setColor(QPalette::Button, btn);
        p.setColor(QPalette::ButtonText, fg);
        p.setColor(QPalette::BrightText, Qt::white);
        p.setColor(QPalette::Highlight, sel);
        p.setColor(QPalette::HighlightedText, Qt::white);
        p.setColor(QPalette::PlaceholderText, dim);
        p.setColor(QPalette::Link, QColor(blue() ? c["sky"] : "#6ea8fe"));
        p.setColor(QPalette::Disabled, QPalette::Text, dim);
        p.setColor(QPalette::Disabled, QPalette::ButtonText, dim);
        p.setColor(QPalette::Disabled, QPalette::WindowText, dim);
        if (blue()) {
            p.setColor(QPalette::Light, QColor(c["active"]));
            p.setColor(QPalette::Mid, QColor(c["border"]));
            p.setColor(QPalette::Dark, QColor(c["border"]));
        }
        QApplication::setPalette(p);
        if (!blue())
            // Room to the left of menu items, as in the coloured themes.
            qApp->setStyleSheet(QString("QMenu { padding: 4px 0px; }"
                                        "QMenu::item { padding: 4px 28px 4px 28px; margin: 0px 4px; }"
                                        "QMenu::item:selected { background: %1; color: #ffffff; border-radius: 4px; }"
                                        "QMenu::indicator { width: 13px; height: 13px; left: 8px; }"
                                        "QMenu::separator { height: 1px; background: %2; margin: 4px 10px; }")
                                    .arg(c["select"], c["border"]));
        if (blue())
            // Amber section titles, rounded steel-blue buttons and pill-like menu highlights.
            qApp->setStyleSheet(QString(
                "QGroupBox { border: 1px solid %1; border-radius: 6px; margin-top: 0.9em; padding-top: 4px; }"
                "QGroupBox::title { subcontrol-origin: margin; left: 8px; padding: 0 4px; color: %2; font-weight: bold; }"
                "QPushButton { background: %3; border: 1px solid %1; border-radius: 5px; padding: 3px 10px; }"
                "QPushButton:hover { background: %4; }"
                "QPushButton:pressed, QPushButton:checked { background: %5; color: #ffffff; }"
                "QPushButton:disabled { color: %6; }"
                "QMenu { padding: 4px 0px; }"
                "QMenu::item { padding: 4px 28px 4px 28px; margin: 0px 4px; }"
                "QMenu::indicator { width: 13px; height: 13px; left: 8px; }"
                "QMenu::separator { height: 1px; background: %1; margin: 4px 10px; }"
                "QMenuBar::item { padding: 3px 8px; }"
                "QMenu::item:selected, QMenuBar::item:selected { background: %5; color: #ffffff; border-radius: 4px; }"
                "QToolTip { color: #000000; background: #ffffe0; border: 1px solid #808080; }"
                "QLineEdit, QTextEdit, QPlainTextEdit, QComboBox, QSpinBox, QDateEdit, QListWidget, QTreeWidget, "
                "QTreeView, QTableWidget, QTextBrowser { border: 1px solid %7; border-radius: 3px; }"
                "QLineEdit, QComboBox, QSpinBox, QDateEdit { padding: 2px 3px; }"
                "QCheckBox::indicator, QRadioButton::indicator { width: 12px; height: 12px; border: 1px solid %7; "
                "background: %9; }"
                "QCheckBox::indicator { border-radius: 3px; } QRadioButton::indicator { border-radius: 7px; }"
                "QCheckBox::indicator:checked, QRadioButton::indicator:checked { background: %8; border-color: %8; }"
                "QCheckBox::indicator:disabled, QRadioButton::indicator:disabled { border-color: %1; }")
                                    .arg(c["border"], c["accent"], c["button"], c["active"], c["select"], c["dim"],
                                         c["edge"], c["sky"], c["field"]));
    } else {
        QApplication::setStyle(QStyleFactory::create(light_style));
        QApplication::setPalette(light_palette);
    }
    QPalette tp = QToolTip::palette();
    tp.setColor(QPalette::ToolTipBase, QColor("#ffffe0"));
    tp.setColor(QPalette::ToolTipText, Qt::black);
    QToolTip::setPalette(tp);
    restyle_dim(this);
    for (auto &w : windows)
        if (w) restyle_dim(w);
    paint_tabs();
    show_tds();
}

void RadiogramApp::theme_changed() {
    save_options();
    apply_theme();
    QString t = opt_theme.get().replace('_', ' ');
    setStatus("Theme: " + t.left(1).toUpper() + t.mid(1));
}

// ================================================================ field handling
void RadiogramApp::bind_dirty_tracking() {
    for (auto &[key, var] : v) {
        QString k = key;
        var->trace([this, k]() { on_var(k); });
    }
    v["rx_station"]->trace([this]() { update_future_menu(); });
    update_future_menu();
    for (const auto &[key, how] : QList<QPair<QString, QString (*)(const QString &)>>{{"date_filed", tidy_date},
                                                                                     {"time_filed", tidy_time},
                                                                                     {"rcvd_date", tidy_date},
                                                                                     {"rcvd_time", tidy_time},
                                                                                     {"sent_date", tidy_date},
                                                                                     {"sent_time", tidy_time}}) {
        QString k = key;
        auto f = how;
        onFocusOut(entry(k), [this, k, f]() {
            QString t = f(val(k));
            if (t != val(k)) var(k).set(t);
        });
    }
    for (const auto &[date_key, year_key] : QList<QPair<QString, QString>>{
             {"date_filed", "date_filed_year"}, {"rcvd_date", "rcvd_year"}, {"sent_date", "sent_year"}})
        if (QLineEdit *w = entry(date_key)) year_box(w, &var(date_key), &var(year_key), [this]() { return loading; });
    for (const auto &key : ARRL_ADDR_KEYS + ARRL_PHONE_KEYS + ARRL_TEXT_KEYS) {
        if (QLineEdit *w = entry(key)) {
            QString k = key;
            onFocusOut(w, [this, k]() { tidy_entry(k); });
        }
    }
    // Signature: Tab and Enter move on to its Op Note; delivery Op Note: Tab goes to the first block
    QLineEdit *sig = entry("signature");
    auto sig_tab = [this]() {
        QString k = entry("sig_op_note") ? "sig_op_note" : "rcvd_from";
        focus(k);
        return true;
    };
    onKey(sig, Qt::Key_Tab, sig_tab);
    onKey(sig, Qt::Key_Return, sig_tab);
    onKey(entry("handling"), Qt::Key_Tab, [this]() {
        body_grid->focus_cell(0);
        return true;
    });
    onKey(entry("to_email"), Qt::Key_Tab, [this]() {
        focus("handling");
        return true;
    });
    onKey(entry("handling"), Qt::Key_Backtab, [this]() {
        focus("to_email");
        return true;
    }, Qt::ShiftModifier, true);
}

void RadiogramApp::on_var(const QString &key) {
    if (key == "locked" || key == "book_id") return;
    Var *vr = v[key].get();
    if (locked_revert(key)) return;
    recase_entry(vr, entry(key), arrl_mode(key));
    QString value = vr->get();
    if (key == "precedence") {
        if (!precedence_typing_ok(value)) {
            vr->set(loading ? QString() : prev_prec);
            if (auto *w = entry(key)) w->setCursorPosition(w->text().size());
            return;
        }
        prev_prec = value;
    }
    if (key == "hx_code") {
        if (!value.isEmpty() && !hx_box_typing_ok(value)) {
            vr->set(loading ? QString() : prev_hx);
            if (auto *w = entry(key)) w->setCursorPosition(w->text().size());
            return;
        }
        prev_hx = value;
    }
    on_change();
}

QString RadiogramApp::hx_code_norm() { return hx_box_text(hx_box_pairs(val("hx_code"))); }
HxPairs RadiogramApp::hx_pairs_now() { return hx_box_pairs(val("hx_code")); }

void RadiogramApp::hx_focus_out() {
    QString norm = hx_code_norm();
    if (norm != val("hx_code")) var("hx_code").set(norm);
}

void RadiogramApp::tidy_entry(const QString &key) {
    Var *vr = v[key].get();
    recase_entry(vr, entry(key), arrl_mode(key), false);
    QString value = vr->get();
    QString t = value;
    if (ARRL_STATE_KEYS.contains(key)) t = states_to_codes(t);
    if (ARRL_PHONE_KEYS.contains(key)) t = phone_groups(t);
    if (key.endsWith("_street")) t = spell_direction(t);
    if (ARRL_STATE_KEYS.contains(key) || ARRL_PHONE_KEYS.contains(key)) t = split(t).join(" ");
    if (t != value) vr->set(t);
}

void RadiogramApp::limit_notice() {
    setStatus(QString("Message text is limited to %1 words unless Precedence is EMERGENCY or Exception is ticked.")
                  .arg(WORD_LIMIT));
}

void RadiogramApp::update_arl() {
    bool has_arl = false;
    for (const auto &w : body_grid->get_words())
        if (w.toUpper() == "ARL") has_arl = true;
    if (has_arl && !arl.getBool()) {
        arl.setBool(true);
        arl_auto = true;
    } else if (!has_arl) {
        if (arl_auto && arl.getBool()) arl.setBool(false);
        arl_auto = false;
    }
}

HoverPanel::Content RadiogramApp::arl_panel_content() {
    return {"ARL numbered radiograms", {"ARL number", "Message"}, arl_rows()};
}

void RadiogramApp::arl_clicked() {
    arl_auto = false;
    on_change();
}

void RadiogramApp::check_on_exit() {
    if (!loading) update_check();
}

void RadiogramApp::update_check() {
    update_arl();
    if (auto_check.getBool()) {
        QString c = computed_check();
        if (val("check_text") != c) var("check_text").set(c);
    }
}

void RadiogramApp::check_zip() {
    if (lbl_zip) lbl_zip->setText(zip_problem(val("to_city")));
    if (lbl_rx_zip) lbl_rx_zip->setText(zip_problem(val("rx_city")));
}

void RadiogramApp::show_tds() {
    if (!lbl_tds) return;
    Rec rec;
    for (const char *k : {"precedence", "date_filed", "time_filed", "dlvd_dt", "dlvd_method", "dlvd_confirmed"})
        rec[k] = val(k);
    for (auto it = LOG_SPLIT.begin(); it != LOG_SPLIT.end(); ++it) {
        QStringList p;
        for (const auto &x : {val(it.value().first), val(it.value().second)})
            if (!x.trimmed().isEmpty()) p << x;
        rec[it.key()] = p.join(" ");
    }
    if (rec["precedence"].trimmed().isEmpty() || rec["date_filed"].trimmed().isEmpty()) {
        setWrapped(lbl_tds, "", 700);
        return;
    }
    DeliveryStatus st = delivery_status(rec, opt_zone.get());
    QString text = st.longText, level = st.level;
    QString problem = delivery_problem(rec);
    if (!problem.isEmpty()) {
        text = problem + "  " + text;
        level = "late";
    }
    QString colour = level == "late" ? "#c00000" : level == "warn" ? "#b36b00" : dark() ? ::dark("dim") : "#555555";
    setWrapped(lbl_tds, text, 700);
    lbl_tds->setStyleSheet("color: " + colour + ";");
}

bool RadiogramApp::hx_warning() {
    for (const auto &[c, d] : hx_pairs_now())
        if (HX_NEEDS_DETAIL.contains(c) && !hx_detail_valid(c, d)) return true;
    return false;
}

void RadiogramApp::update_derived() {
    update_check();
    show_tds();
    if (val("to_city").trimmed().isEmpty() && lbl_zip) lbl_zip->setText("");
    if (val("rx_city").trimmed().isEmpty() && lbl_rx_zip) lbl_rx_zip->setText("");
    bool warn = hx_warning();
    if (warn != hx_bad_shown) {
        if (auto *w = entry("hx_code")) w->setStyleSheet(warn ? "QLineEdit { background: #ff9a9a; color: #000000; }" : "");
        hx_bad_shown = warn;
    }
    int n = body_grid->count();
    bool emergency = is_emergency(prec_norm());
    bool lim = !emergency && val("exception").trimmed().isEmpty();
    body_grid->set_limit(lim);
    if (lim) {
        QString over = n > WORD_LIMIT ? "   OVER LIMIT: shorten, tick Exception, or set Precedence to EMERGENCY" : "";
        lbl_count->setText(QString("Words: %1 / %2%3").arg(n).arg(WORD_LIMIT).arg(over));
    } else if (emergency) {
        lbl_count->setText(QString("Words: %1   (EMERGENCY: no word limit)").arg(n));
    } else {
        lbl_count->setText(QString("Words: %1   (Exception: no word limit)").arg(n));
    }
    QStringList meanings;
    for (const auto &[c, d] : hx_pairs_now()) meanings << hx_meaning(c, d);
    setWrapped(hx_hint, meanings.join("\n"), 900);
    hx_hint->setVisible(!meanings.isEmpty());
    hx_hint->setStyleSheet(QString("color: %1;").arg(warn ? "#ff0000" : dark() ? ::dark("dim") : "#555555"));
}

QString RadiogramApp::computed_check() {
    int n = text_words(body_grid).size();
    if (n == 0) return QString();
    return arl.getBool() ? QString("ARL %1").arg(n) : QString::number(n);
}

// ================================================================ data
Rec RadiogramApp::collect(bool upper) {
    body_grid->settle_all();
    Rec rec;
    for (const auto &k : VAR_KEYS) rec[k] = val(k).trimmed();
    for (auto it = LOG_SPLIT.begin(); it != LOG_SPLIT.end(); ++it) {
        QStringList p;
        for (const auto &x : {val(it.value().first).trimmed(), val(it.value().second).trimmed()})
            if (!x.isEmpty()) p << x;
        rec[it.key()] = p.join(" ");
    }
    rec["body"] = text_words(body_grid).join(" ");
    auto [codes, values] = hx_box_store(val("hx_code"));
    rec["hx_code"] = codes;
    rec["hx_value"] = values;
    rec["precedence"] = prec_norm();
    if (upper)
        for (auto it = rec.begin(); it != rec.end(); ++it) it.value() = it.value().toUpper();
    return rec;
}

void RadiogramApp::fill_form(const Rec &rec) {
    set_locked_widgets(false, false);
    loading = true;
    for (const auto &k : VAR_KEYS) var(k).set(rec.value(k));
    for (const auto &k : ARRL_EMAIL_KEYS) {
        QString fixed = email_atsign(val(k));
        if (fixed != val(k)) var(k).set(fixed);
    }
    for (auto it = LOG_SPLIT.begin(); it != LOG_SPLIT.end(); ++it) {
        auto [date, hhmm] = split_log_date_time(rec.value(it.key()));
        var(it.value().first).set(date);
        var(it.value().second).set(hhmm);
    }
    for (const char *k : {"handling", "signature"})
        if (val(k).contains('\n')) var(k).set(split(val(k)).join(" "));
    // records saved before years were kept: the year they were saved in
    for (const auto &[date_key, year_key] : QList<QPair<QString, QString>>{
             {"date_filed", "date_filed_year"}, {"rcvd_date", "rcvd_year"}, {"sent_date", "sent_year"}})
        if (val(year_key).isEmpty() && !val(date_key).trimmed().isEmpty())
            var(year_key).set(guess_year(val(date_key), rec.value("created")));
    var("hx_code").set(hx_box_text(hx_pairs(rec.value("hx_code"), rec.value("hx_value"))));
    body_grid->set_limit(!is_emergency(rec.value("precedence")) && rec.value("exception").trimmed().isEmpty());
    body_grid->set_words(split(rec.value("body")));
    QString check = rec.value("check_text");
    arl.setBool(check.toUpper().startsWith("ARL"));
    arl_auto = false;
    QString computed = computed_check();
    bool blank = check.isEmpty() && rec.value("body").trimmed().isEmpty();
    auto_check.setBool(blank ? false : (check.isEmpty() || check == computed));
    if (auto_check.getBool()) var("check_text").set(computed);
    loading = false;
    set_locked_widgets(is_locked());
    check_zip();
    dirty = false;
    updateTitle();
    if (book_refresh) QTimer::singleShot(0, this, [this]() {
            if (book_refresh) book_refresh();
        });
}

Rec RadiogramApp::empty_record() {
    Rec r;
    for (const auto &c : COLUMNS) r[c] = "";
    return r;
}

Rec RadiogramApp::blank_record() {
    Rec r = empty_record();
    Rec mine = my_station();
    for (auto it = mine.begin(); it != mine.end(); ++it) r[it.key()] = it.value();
    return r;
}

Rec RadiogramApp::new_record() {
    Rec r = blank_record();
    r["number"] = next_number();
    return r;
}

// The next message number for my station: one more than the highest number on the radiograms
// saved with my station as the station of origin and filed this year. Numbers start again at 1
// each year (ARRL MPG 1.1.1). Empty when no station is saved under Options > My Station.
QString RadiogramApp::next_number() {
    QString mine = my_station().value("rx_station").trimmed().toUpper();
    if (mine.isEmpty() || !db) return QString();
    static const QRegularExpression num_re("^(?:SVC ?)?(\\d+)$", QRegularExpression::CaseInsensitiveOption);
    const QString this_year = QString::number(QDate::currentDate().year());
    int top = 0;
    for (const auto &r : db->list()) {
        if (r.value("station_origin").trimmed().toUpper() != mine) continue;
        QString year = r.value("date_filed_year");
        if (year.isEmpty()) year = guess_year(r.value("date_filed").trimmed(), r.value("created"));
        if (year != this_year) continue;
        auto m = num_re.match(r.value("number").trimmed());
        if (m.hasMatch()) top = std::max(top, m.captured(1).toInt());
    }
    return QString::number(top + 1);
}

Rec RadiogramApp::my_station() {
    QJsonValue saved = load_config().value("my_station");
    if (!saved.isObject()) return Rec();
    QJsonObject o = saved.toObject();
    Rec mine;
    for (const auto &k : RX_KEYS) {
        QJsonValue x = o.value(k);
        mine[k] = x.isString() ? x.toString() : x.isDouble() ? QString::number(x.toDouble()) : QString();
    }
    mine["rx_email"] = email_atsign(mine["rx_email"]);
    return mine;
}

void RadiogramApp::use_my_station() {
    Rec mine = my_station();
    bool any = false;
    for (const auto &x : mine)
        if (!x.isEmpty()) any = true;
    if (!any) {
        mb::showinfo("My station", "No station is saved yet. Fill in the boxes, then click 'Save as my station'.");
        return;
    }
    for (auto it = mine.begin(); it != mine.end(); ++it) var(it.key()).set(it.value());
    setStatus("Filled in 'received at' with my station");
}

void RadiogramApp::save_my_station() {
    QJsonObject cfg = load_config();
    QJsonObject m;
    for (const auto &k : RX_KEYS) m[k] = val(k).trimmed();
    cfg["my_station"] = m;
    save_config(cfg);
    setStatus("Saved as my station; new radiograms will start with it");
}

bool RadiogramApp::is_unsaved() {
    if (dirty) return true;
    return !current_id && (body_grid->count() || !val("to_name").trimmed().isEmpty());
}

void RadiogramApp::focus_start() { focus("number"); }

void RadiogramApp::duplicate() {
    Rec rec = collect();
    for (const char *k : {"number", "rcvd_from", "rcvd_dt", "sent_to", "sent_dt", "locked", "book_id"}) rec[k] = "";
    if (rec["station_origin"].trimmed().toUpper() == my_station().value("rx_station").trimmed().toUpper())
        rec["number"] = next_number();
    duplicate_rec(rec);
}

bool RadiogramApp::save() {
    if (locked_save()) return true;
    update_check();
    Rec rec = collect(true);
    if (rec["number"].isEmpty()) {
        mb::showwarning("Missing number", "Please enter a radiogram number.");
        return false;
    }
    if (!number_ok(rec["number"]) &&
        !mb::askyesno("Message number", "The number '" + rec["number"] +
                                            "' is not in the usual form: figures only, with no letters, leading zeros "
                                            "or dashes (SVC may go in front for a service message). Save anyway?"))
        return false;
    if (rec["station_origin"].isEmpty()) {
        mb::showwarning("Missing station of origin", "Please enter the station of origin (the call sign of the station "
                                                     "originating the message).");
        return false;
    }
    if (rec["date_filed"].isEmpty()) {
        mb::showwarning("Missing date", "Please enter the month and day filed, e.g. DEC 1 (or click Now).");
        return false;
    }
    if (!rec["body"].isEmpty() && rec["check_text"].isEmpty()) {
        mb::showwarning("Missing check", "Please enter the check (the number of groups in the text), or tick Auto "
                                         "Check.");
        return false;
    }
    if (!rec["place_origin"].isEmpty() && !place_has_state(rec["place_origin"]) &&
        !mb::askyesno("Place of origin", "The place of origin '" + rec["place_origin"] +
                                             "' does not end with a two-letter state (or province) code, e.g. "
                                             "NEWINGTON CT. Save anyway?"))
        return false;
    if (rec["precedence"].startsWith("TEST") &&
        !(split(rec["body"]).contains("EXERCISE") || rec["body"].contains("TEST MESSAGE")) &&
        !mb::askyesno("Exercise message", "This is a TEST precedence message, but the text does not say TEST MESSAGE "
                                          "or EXERCISE. Exercise messages should say so, ideally with EXERCISE as the "
                                          "first and last groups of the text. Save anyway?"))
        return false;
    if (!time_ok(rec["time_filed"]) &&
        !mb::askyesno("Time filed", "The time filed '" + rec["time_filed"] +
                                        "' is not in the usual form: four figures in 24-hour time followed by Z (UTC), "
                                        "L (local) or a time zone, e.g. 1830Z. Save anyway?"))
        return false;
    if (!PRECEDENCES.contains(rec["precedence"])) {
        mb::showwarning("Precedence", "Precedence must be R, C, W, P or EMERGENCY (TEST in front for an exercise "
                                      "message).");
        return false;
    }
    QStringList codes = hx_codes(rec["hx_code"]);
    QString last_prec = split(rec["precedence"]).last();
    if (codes.contains("HXR") && !QStringList{"C", "P", "EMERGENCY"}.contains(last_prec) &&
        !mb::askyesno("HXR", "HXR (confirm the addressee has read the message) is reserved for Emergency, Priority and "
                             "Certified (C) precedence messages. Save anyway?"))
        return false;
    if (last_prec == "C") {
        if (rec["to_phone"].trimmed().isEmpty() && rec["to_email"].trimmed().isEmpty()) {
            mb::showwarning("Certified", "A Certified radiogram needs a phone number or an email address in the To "
                                         "block, so it can be delivered by phone, voicemail, email or text within its "
                                         "48 hours.");
            if (auto *w = entry("to_phone")) w->setFocus();
            return false;
        }
        if (!rec["time_filed"].endsWith("Z") &&
            !mb::askyesno("Certified", "A Certified radiogram must give its time of origin in UTC (e.g. 1420Z): its "
                                       "48-hour delivery window starts then. Save anyway?"))
            return false;
        if (codes.contains("HXG") &&
            !mb::askyesno("Certified", "HXG is about delivery by mail or other expense, but a Certified radiogram is "
                                       "never delivered by mail (only in person, by phone or voicemail, or by email / "
                                       "text). Save with HXG?"))
            return false;
        if (!current_id &&
            !mb::askyesno("Certified", "Certified precedence is only for a unique message to someone the originator "
                                       "has a prior relationship or transaction with, whose address and phone are "
                                       "known to be current (not taken from online directories). It is never for bulk "
                                       "traffic, form letters or unsolicited promotion or recruiting.\n\nDoes this "
                                       "message qualify?"))
            return false;
    }
    for (const auto &[key, where] : QList<QPair<QString, QString>>{{"to_city", "To"}, {"rx_city", "Received at"}}) {
        QString zp = zip_problem(rec[key]);
        if (!zp.isEmpty() && !mb::askyesno("ZIP code", where + " City, State, ZIP: " + zp + "\n\nSave anyway?"))
            return false;
    }
    QString problem = delivery_problem(rec);
    if (!problem.isEmpty() &&
        !mb::askyesno("Delivery standard", problem + "\n\n(NTS 2.0 Traffic Delivery Standard.) Save anyway?"))
        return false;
    if (codes.contains("HXD") && is_emergency(rec["precedence"]) &&
        !mb::askyesno("HXD", "HXD asks every station to report back. During disasters or periods of high demand on "
                             "circuit capacity, avoid using this instruction. Save with HXD?"))
        return false;
    if (!is_emergency(rec["precedence"]) && rec["exception"].isEmpty() && split(rec["body"]).size() > WORD_LIMIT) {
        mb::showwarning("Too many words", QString("The message text is limited to %1 words unless the Precedence is "
                                                  "EMERGENCY or Exception is ticked.")
                                              .arg(WORD_LIMIT));
        return false;
    }
    if (rec["to_name"].isEmpty()) {
        mb::showwarning("Missing address", "Please enter at least the addressee's name.");
        return false;
    }
    if (rec["body"].isEmpty()) {
        mb::showwarning("Missing text", "The message text is empty.");
        return false;
    }
    if (!auto_check.getBool() && rec["check_text"] != computed_check().toUpper()) {
        if (!mb::askyesno("Check mismatch", QString("Check is '%1' but the text has %2 words. Save anyway?")
                                                .arg(rec["check_text"])
                                                .arg(split(rec["body"]).size())))
            return false;
    }
    Database *d = db.get();
    if (!key_ok(Database::crc_of(rec), rec, [d](qint64 k) { return d->get(k); }, Database::same_content)) return false;
    current_id = db->store(rec, current_id);
    fill_form(*db->get(*current_id));
    refresh_list(current_id);
    setStatus(QString("Saved radiogram #%1 (key %2)").arg(rec["number"], hex8(*current_id)));
    return true;
}

void RadiogramApp::refresh_list(std::optional<qint64> select_id) {
    QString zone = opt_zone.get();
    QString term = search_var.get().trimmed();
    QList<Rec> rows = db->list(term);
    for (auto &r : rows) r["due"] = delivery_status(r, zone).shortText;
    QMap<QString, QList<Rec>> books;
    for (const auto &r : term.isEmpty() ? rows : db->list(""))
        if (!r.value("book_id").isEmpty()) books[r.value("book_id")] << r;
    QMap<QString, QString> place;
    for (auto it = books.begin(); it != books.end(); ++it) {
        QList<Rec> members = book_sorted(it.value());
        for (int i = 0; i < members.size(); ++i)
            place[members[i].value("crc")] = QString("%1 %2/%3").arg(it.key()).arg(i + 1).arg(members.size());
    }
    for (auto &r : rows) {
        r["book_label"] = place.value(r.value("crc"));
        r["to_place"] = city_state(r.value("to_city"));
        // the list shows the year of the date (the boxes do not)
        QString date = r.value("date_filed").trimmed();
        QString year = r.value("date_filed_year");
        if (year.isEmpty()) year = guess_year(date, r.value("created"));
        r["date_shown"] = date.isEmpty() || year.isEmpty() ? date : date + " " + year;
    }
    auto open = [](const Rec &r) {
        return r.value("sent_to").trimmed().isEmpty() && r.value("dlvd_dt").trimmed().isEmpty();
    };
    fill_tree(
        rows, "crc", select_id,
        [open](const Rec &r) {
            if (open(r)) return ROW_GREEN;
            return r.value("locked").trimmed().isEmpty() ? ROW_BLUE : ROW_RED;
        },
        nullptr, opt_open_first.getBool() ? std::function<bool(const Rec &)>(open) : nullptr);
}

void RadiogramApp::open_first_clicked() {
    QJsonObject cfg = load_config();
    cfg["open_first"] = opt_open_first.getBool();
    save_config(cfg);
    refresh_list(current_id);
}

QString RadiogramApp::file_name(const QString &ext) {
    Rec rec = collect(true);
    return QString("RadioGram Num %1-%2.%3").arg(safe_name(rec["number"]), hex8(Database::crc_of(rec)), ext);
}

void RadiogramApp::show_text() { new TextWindow(this, "RadioGram Text", format_radiogram(collect(true)), PREVIEW_WIDTH); }
void RadiogramApp::export_txt() { export_text(this, file_name("txt"), format_radiogram(collect(true))); }

void RadiogramApp::winlink() {
    Rec rec = collect(true);
    new TextWindow(this, "WinLink - ARRL Radiogram", winlink_radiogram_text(rec), WINLINK_WIDTH, rri_note(rec));
}

void RadiogramApp::send() {
    Rec rec = collect(true);
    if (rec["body"].isEmpty()) {
        mb::showwarning("Send", "The message text is empty.");
        return;
    }
    new VoiceWindow(this, rec);
}

void RadiogramApp::pdf() {
    FormPDF p = build_radiogram_pdf(collect(true));
    make_pdf(this, p, file_name("pdf"));
}

void RadiogramApp::closeEvent(QCloseEvent *ev) {
    if (!confirm_discard_all()) {
        ev->ignore();
        return;
    }
    if (load_config().value("auto_backup_close").toBool()) {
        try {
            auto_backup("close");
        } catch (const std::exception &exc) {
            if (!mb::askyesno("Auto Backup", QString("The backup when closing could not be made:\n%1\n\nClose the "
                                                     "program anyway?")
                                                 .arg(QString::fromUtf8(exc.what())),
                              this)) {
                ev->ignore();
                return;
            }
        }
    }
    for (auto &w : windows)
        if (w) w->close();
    ev->accept();
}
