// The three form tabs (RadioGram, ICS 213, Notes) and what they share: the sortable list of
// stored items, starting / clearing / duplicating / deleting / recalling, Lock Record.
#pragma once
#include <QTextEdit>
#include "db.h"
#include "ui.h"
#include "pdf.h"
#include <QGroupBox>
#include <QStyledItemDelegate>
#include <QTreeWidget>
#include <map>
#include <optional>

class RadiogramApp;

// a Var that lives as long as owner (freed just after owner goes)
Var *ownedVar(QObject *owner, const QString &init = QString());
// a framed block with a bold title; *inner is the layout to fill
QGroupBox *group(const QString &title, QBoxLayout **inner, bool horizontal = false, int padding = 4);
QHBoxLayout *hrow(QBoxLayout *parent);   // a row (horizontal layout) added to parent
// a font role, kept when the fonts change: "bold", "big", "clock", "hx", "mono", "plain"
void setFontRole(QWidget *w, const QString &role);
QFont roleFont(const QString &role, const QFont &mono);
void applyRoleFonts(QWidget *top, const QFont &mono);
QPushButton *button(const QString &text, std::function<void()> f, int width_chars = 0);
QWidget *nowBox(QBoxLayout *row, const QString &text, std::function<void()> f, QPushButton **out = nullptr);
QPlainTextEdit *readOnlyText(const QFont &f);

// selected rows of the lists: always orange with black text
class RowDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    void paint(QPainter *p, const QStyleOptionViewItem &o, const QModelIndex &i) const override;
};
QTreeWidget *simpleTree(const QList<QPair<QString, int>> &cols, bool multi = false);

class SortableList {
public:
    virtual ~SortableList() = default;
    QList<ListColumn> list_columns;
    QTreeWidget *tree = nullptr;
    QString sort_col;
    bool sort_rev = false;
    std::optional<qint64> current_id;
    bool selecting = false;

    void build_tree(QBoxLayout *parent);
    using RowFn = std::function<QString(const Rec &)>;
    void fill_tree(const QList<Rec> &rows, const QString &id_field, std::optional<qint64> select_id,
                   RowFn colour = nullptr, std::function<QStringList(const Rec &)> values = nullptr,
                   std::function<bool(const Rec &)> first = nullptr);
    void update_headings();
    void sort_by(const QString &col);
    void deselect_tree();
    bool tree_has(qint64 id) const;
    void select_row(qint64 id);       // selection_set + see (no on_select)
    void on_select();
    virtual void refresh_list(std::optional<qint64> select_id = std::nullopt) = 0;
    virtual bool confirm_discard(const QString &prompt = QString()) = 0;
    virtual void load(qint64 rid) = 0;
};

class FormPanel : public SortableList {
public:
    RadiogramApp *app = nullptr;
    QString kind = "item";
    bool dirty = false, loading = false;
    Var search_var;
    Var *lock_var = nullptr;
    QList<QPointer<QWidget>> lock_buttons;
    std::map<QString, std::unique_ptr<Var>> v;
    QMap<QString, QPointer<QWidget>> widgets;
    std::optional<QMap<QString, QString>> lock_snapshot;
    QWidget *list_frame = nullptr;

    Var &var(const QString &k) const { return *v.at(k); }
    QString val(const QString &k) const { return v.at(k)->get(); }
    QLineEdit *entry(const QString &k) const { return qobject_cast<QLineEdit *>(widgets.value(k).data()); }
    void focus(const QString &k) const;

    virtual std::optional<Rec> db_get(qint64 key) = 0;
    virtual void db_remove(qint64 key) = 0;
    virtual QString describe(const Rec &rec) { return "#" + rec.value("number") + " to " + rec.value("to_name"); }
    virtual Rec blank_record() = 0;
    virtual Rec empty_record() { return blank_record(); }
    virtual Rec new_record() { return blank_record(); }   // File > New
    virtual void update_derived() {}
    virtual void fill_form(const Rec &rec) = 0;
    virtual bool save() = 0;
    virtual bool is_unsaved() = 0;
    virtual void focus_start() = 0;
    virtual void db_set_locked(qint64 key, bool locked) = 0;
    virtual QList<QWidget *> lock_entries();
    virtual QList<QWidget *> lock_texts() { return {}; }
    virtual QList<WordGrid *> lock_grids() { return {}; }
    virtual void duplicate() = 0;
    virtual void export_txt() = 0;
    virtual void pdf() = 0;
    virtual void winlink() = 0;
    virtual void send() = 0;
    virtual void show_text() = 0;

    void status(const QString &text);
    void on_change();
    QString prec_norm() const { return norm_precedence(val("precedence")); }
    void prec_focus_out();
    bool confirm_discard(const QString &prompt = QString()) override;
    void start_fresh(const Rec &rec, const QString &message, bool make_dirty = false);
    void new_radiogram(bool force = false);
    void clear_form();
    void duplicate_rec(const Rec &rec);
    bool is_locked() const { return lock_var && !lock_var->get().trimmed().isEmpty(); }
    QCheckBox *lock_checkbox();
    void lock_clicked();
    void set_locked_widgets(bool locked, bool update = true);
    bool locked_revert(const QString &key);
    bool locked_save();
    void delete_current();
    void load(qint64 rid) override;
    void after_db_change();
    bool key_ok(qint64 key, const Rec &rec, std::function<std::optional<Rec>(qint64)> get,
                std::function<bool(const Rec &, const Rec &)> same);
    QWidget *build_list_frame(const QString &title, const QString &search_label, const QStringList &notes);
};

// ---- ICS 213
class ICS213Panel : public FormPanel {
public:
    ICS213Panel(RadiogramApp *app, QWidget *tab);
    std::optional<Rec> db_get(qint64 key) override;
    void db_remove(qint64 key) override;
    Rec blank_record() override;
    void update_derived() override;
    void fill_form(const Rec &rec) override;
    bool save() override;
    bool is_unsaved() override;
    void focus_start() override { focus("incident_name"); }
    void db_set_locked(qint64 key, bool locked) override;
    QList<WordGrid *> lock_grids() override;
    void duplicate() override;
    void export_txt() override;
    void pdf() override;
    void winlink() override;
    void send() override;
    void show_text() override;
    void refresh_list(std::optional<qint64> select_id = std::nullopt) override;
    Rec collect(bool upper = false);
    void update_checks();
    QString current_text();

    struct Part { WordGrid *grid; QLabel *lbl; Var *auto_; QString check; };
    std::map<QString, Part> parts;   // "message", "reply"
private:
    QLineEdit *field(QBoxLayout *row, const QString &label, const QString &key, int width);
    QGroupBox *block(const QString &title, const QString &help_key, QBoxLayout **inner);
    void build_edit(QWidget *tab);
    void build_part(QBoxLayout *parent, const QString &which, const QString &check_key, std::function<void()> on_enter);
    void now_button(QBoxLayout *row, std::function<void()> command, const QString &tiptext);
    void fill_now(const QString &date_key = "date_filed", const QString &time_key = "time_filed",
                  const QString &what = "Time and Date");
    void tidy(const QString &key, std::function<QString(const QString &)> how);
    void on_var(const QString &key);
    void limit_notice();
    void check_on_exit();
    QString computed_check(const QString &which);
    bool limited(const QString &which, std::optional<QString> prec = std::nullopt,
                 std::optional<QString> exception = std::nullopt);
    QString file_name(const QString &ext);
    QString prev_prec;
};

// ---- Notes
class NotesPanel : public FormPanel {
public:
    NotesPanel(RadiogramApp *app, QWidget *tab);
    std::optional<Rec> db_get(qint64 key) override;
    void db_remove(qint64 key) override;
    QString describe(const Rec &rec) override { return "'" + rec.value("title") + "'"; }
    Rec blank_record() override { return Rec(); }
    void fill_form(const Rec &rec) override;
    bool save() override;
    bool is_unsaved() override;
    void focus_start() override;
    void db_set_locked(qint64 key, bool locked) override;
    QList<QWidget *> lock_entries() override { return {e_title}; }
    QList<QWidget *> lock_texts() override { return {t_body}; }
    void duplicate() override;
    void export_txt() override;
    void pdf() override;
    void winlink() override;
    void send() override;
    void show_text() override;
    void refresh_list(std::optional<qint64> select_id = std::nullopt) override;
    void set_family(const QString &family);
    QFont note_font;
private:
    QString body() const;
    QPair<QString, QString> note() const;
    QString file_stem(const QString &title) const;
    void text_size_changed();
    // editing (the note is plain text: lists and indents are characters in it)
    int tab_width = 4;
    void apply_tab_width();
    QString out_body() const;                       // tabs expanded, for the outputs
    bool editable() const;
    void toggle_list(bool numbered);
    void indent_lines(bool in);
    bool enter_in_list();
    void hang_indents();     // wrapped lines on screen line up under the indent / list text
    bool hanging = false;
    Var title_var, lock_store, size_var;
    QLineEdit *e_title = nullptr;
    QTextEdit *t_body = nullptr;   // plain text only (QTextEdit for hanging indents)
    QLabel *lbl_saved = nullptr;
};

// ---- tool tabs
class ServicePanel {
public:
    ServicePanel(RadiogramApp *app, QWidget *tab);
    void refresh();
    void start();
private:
    void kind_changed();
    void fill_text();
    RadiogramApp *app;
    std::optional<Rec> rec;
    Var kind{"undeliverable"}, extra, text, svc{"1"};
    QLabel *lbl_about, *lbl_extra;
    QPushButton *btn;
};

class RadiogramICSPanel {
public:
    RadiogramICSPanel(RadiogramApp *app, QWidget *tab);
    void refresh();
    void copy();
    void open_on_form();
private:
    RadiogramApp *app;
    std::optional<Rec> rg;
    QLabel *lbl_about;
    QPlainTextEdit *t;
    QPushButton *btn_open;
};

QString stamp_iso(const QString &iso);
FormPDF build_note_pdf(const Rec &rec);
