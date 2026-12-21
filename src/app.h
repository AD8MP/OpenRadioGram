// The main window: menus, toolbar, the coloured tab bar, the lists, the status line, and
// the RadioGram form itself (as in the Python program, the window is also that form).
#pragma once
#include "forms.h"
#include <QActionGroup>
#include <QMainWindow>
#include <QMenu>
#include <QSplitter>
#include <QStackedWidget>

class RadiogramApp : public QMainWindow, public AppBase, public FormPanel {
public:
    RadiogramApp();
    ~RadiogramApp() override;

    // AppBase
    void setStatus(const QString &text) override;
    Database *database() override { return db.get(); }
    QWidget *mainWidget() override { return this; }
    void updateTitle() override;
    void refreshToolTab() override;
    Rec myStation() override { return my_station(); }
    QPair<QDateTime, QString> nowTime() override;
    bool okToReplace(const QString &what, const QString &old, const QString &now) override;

    // FormPanel (the RadioGram)
    std::optional<Rec> db_get(qint64 key) override { return db->get(key); }
    void db_remove(qint64 key) override { db->remove(key); }
    Rec empty_record() override;
    Rec blank_record() override;
    Rec new_record() override;
    QString next_number();   // next message number for my station this year, or ""
    void update_derived() override;
    void fill_form(const Rec &rec) override;
    bool save() override;
    bool is_unsaved() override;
    void focus_start() override;
    void db_set_locked(qint64 key, bool locked) override { db->set_locked(key, locked); }
    QList<QWidget *> lock_entries() override;
    QList<WordGrid *> lock_grids() override { return {body_grid}; }
    void duplicate() override;
    void export_txt() override;
    void pdf() override;
    void winlink() override;
    void send() override;
    void show_text() override;
    void refresh_list(std::optional<qint64> select_id = std::nullopt) override;

    Rec collect(bool upper = false);
    static Rec my_station();
    QPair<QString, QString> now_parts();
    void show_tab(const QString &name);
    void show_help(const QString &topic = QString());
    bool confirm_discard_all(const QString &prompt = QString());
    void use_my_station();
    bool dark() const { return opt_theme.get() == "dark" || opt_theme.get().endsWith("_night"); }
    // The coloured night/day themes (blue_night, red_day, ...).
    bool blue() const { return opt_theme.get().contains('_'); }

    std::unique_ptr<Database> db;
    QString time_zone_setting() const { return opt_zone.get(); }   // Options > Time Zone
    std::function<void()> nets_refresh;   // Nets tab: reload its list
    std::function<void()> nets_retime;    // Nets tab: redo Your time (time zone changed)
    ICS213Panel *ics = nullptr;
    NotesPanel *notes = nullptr;
    ServicePanel *service = nullptr;
    RadiogramICSPanel *hxi = nullptr;
    QMap<QString, FormPanel *> forms() { return {{"arrl", this}, {"ics", ics}, {"notes", notes}}; }

protected:
    void closeEvent(QCloseEvent *ev) override;

private:
    // ---- building
    void build_menu();
    void build_ui();
    void build_edit_tab(QWidget *tab);
    QLineEdit *field(QBoxLayout *row, const QString &label, const QString &key, int width);
    QLineEdit *grid_entry(QGridLayout *g, int r, const QString &label, const QString &key, int width);
    void log_now_button(QBoxLayout *row, const QString &key, const QString &what);
    void bind_dirty_tracking();
    void fill_radiogram_menu();
    void update_future_menu();
    void paint_tabs();
    void apply_view();
    void save_view();
    void view_toggled(const QString &name);
    void view_all();
    QString active_tab() const;
    QString active_form() const;
    void act(const QString &name);
    void tab_changed();
    void fit_layout();
    double font_scale();
    void scale_columns();
    // ---- data files
    bool use_database(const QString &path, const QString &title, std::function<void()> prepare = nullptr);
    void announce_migration();
    void open_database();
    void new_database();
    void choose_file_location();
    void backup_data();
    void restore_backup();
    void export_records(const QString &table);
    void import_records(const QString &table);
    QString auto_backup_prefix();
    QString auto_backup(const QString &when);   // throws DbError
    void auto_backup_at_start();
    void edit_auto_backup();
    // ---- clock and Now buttons
    void tick_clock();
    QDateTime show_clock();
    void fill_now();
    void log_now(const QString &key);
    // ---- options, fonts, theme
    void save_options();
    void apply_fonts();
    bool fonts_are_defaults();
    void font_changed();
    void zone_changed();
    void edit_my_station();
    void apply_theme();
    void theme_changed();
    void restyle_dim(QWidget *top);
    // ---- field handling
    void on_var(const QString &key);
    QString hx_code_norm();
    HxPairs hx_pairs_now();
    void hx_focus_out();
    void tidy_entry(const QString &key);
    void limit_notice();
    void update_arl();
    void arl_clicked();
    void check_on_exit();
    void update_check();
    void check_zip();
    void show_tds();
    bool hx_warning();
    QString computed_check();
    void save_my_station();
    void clear_shortcut_or_copy(bool &handled);
    // ---- windows
    void comm_log();
    void open_records();
    void show_arl();
    void show_notes(const QString &key, const QString &title, const QString &intro, const QStringList &items);
    void show_precedence();
    void show_future();
    void show_hx_codes();
    void show_prowords();
    // ---- books
    QList<Rec> book_rows(const QString &book_id);
    bool ready_for_book();
    void set_book(qint64 key, const QString &book_id);
    void book_changed();
    QString start_book();
    void add_to_book();
    void book_window();
    void pick_for_book(const QString &bid, QWidget *parent);
    void receive_book();
    QString file_name(const QString &ext);
    void open_first_clicked();
    HoverPanel::Content arl_panel_content();

    // ---- state
    Var auto_check{"0"}, arl{"0"};
    bool arl_auto = false;
    QString prev_prec, prev_hx;
    bool hx_bad_shown = false;
    int tds_tick = 1;
    Var opt_now, opt_zone, opt_theme, opt_font_ui, opt_font_fixed, opt_font_pdf, opt_open_first;
    QString system_ui_family, system_fixed_family;
    QMap<QString, QAction *> view_actions;
    QAction *font_defaults_action = nullptr;
    QList<QPair<QAction *, std::pair<Var *, QString>>> font_actions;
    // View > Fonts > Screen text by tab: a family per tab name ("" = same as Screen text).
    QMap<QString, Var *> opt_font_tab;
    // ... and for that tab's input boxes and word blocks ("" = as the main Fonts settings).
    QMap<QString, Var *> opt_font_tab_input; // Fields and word blocks (Map tab: the map's own labels)
    QMap<QString, Var *> opt_font_tab_list;  // the list on the right while this tab is open
    QMap<QString, Var *> opt_font_tab_pdf;   // PDFs made while this tab is open
    void apply_open_tab_fonts();
    void apply_tab_fonts();
    QMenu *radiogram_menu = nullptr, *help_menu = nullptr;
    QAction *future_sep = nullptr, *future_action = nullptr;
    QLabel *status_label = nullptr, *lbl_clock = nullptr;
    QSplitter *paned = nullptr;
    QWidget *list_box = nullptr, *arrl_list = nullptr;
    QStackedWidget *nb = nullptr;
    QWidget *tab_bar = nullptr, *tab_line = nullptr;
    QList<QPair<QLabel *, QString>> tab_labels;
    QLineEdit *check_entry = nullptr;
    QLabel *hx_hint = nullptr, *lbl_zip = nullptr, *lbl_rx_zip = nullptr, *lbl_tds = nullptr, *lbl_count = nullptr;
    WordGrid *body_grid = nullptr;
    std::function<void()> book_refresh;
    std::function<void(const QString &)> help_goto;
    QString light_style;
    QPalette light_palette;
    int sash_at = 0;
    QTimer clock_timer;
    friend class ServicePanel;
    friend class RadiogramICSPanel;
};
