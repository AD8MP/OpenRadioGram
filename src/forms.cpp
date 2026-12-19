#include "forms.h"
#include "app.h"
#include "consts.h"
#include "pdf.h"
#include <QApplication>
#include <QClipboard>
#include <QHeaderView>
#include <QPainter>
#include <QPushButton>
#include <QScrollBar>
#include <QSpinBox>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <algorithm>

using namespace py;

// ---------------------------------------------------------------- small helpers
Var *ownedVar(QObject *owner, const QString &init) {
    Var *v = new Var(init);
    QObject::connect(owner, &QObject::destroyed, [v]() { QTimer::singleShot(0, [v]() { delete v; }); });
    return v;
}

void setFontRole(QWidget *w, const QString &role) {
    w->setProperty("fontRole", role);
}

QFont roleFont(const QString &role, const QFont &mono) {
    QFont base = QApplication::font();
    if (role == "mono") return mono;
    // every attribute set explicitly, so nothing is taken from a bold parent
    QFont f(base.family());
    f.setPointSizeF(base.pointSizeF() > 0 ? base.pointSizeF() : 9);
    f.setBold(false);
    f.setItalic(false);
    if (role == "bold") f.setBold(true);
    else if (role == "big") {
        f.setBold(true);
        f.setPointSizeF(f.pointSizeF() + 3);
    } else if (role == "clock") {
        f.setBold(true);
        f.setPointSizeF(f.pointSizeF() + 2);
    } else if (role == "hx") {
        f.setPointSizeF(std::max(7.0, f.pointSizeF() - 1));
    }
    return f;
}

void applyRoleFonts(QWidget *top, const QFont &mono) {
    QList<QWidget *> all = top->findChildren<QWidget *>();
    all.prepend(top);
    for (QWidget *w : all) {
        QString role = w->property("fontRole").toString();
        if (!role.isEmpty()) w->setFont(roleFont(role, mono));
        if (auto *g = dynamic_cast<WordGrid *>(w)) g->setCellFont(mono);
    }
    for (QWidget *w : all)
        if (auto *l = qobject_cast<QLabel *>(w)) rewrap(l);
}

QGroupBox *group(const QString &title, QBoxLayout **inner, bool horizontal, int padding) {
    auto *g = new QGroupBox(title);
    setFontRole(g, "bold");
    g->setFont(roleFont("bold", QFont()));
    auto *outer = new QVBoxLayout(g);
    outer->setContentsMargins(0, 0, 0, 0);
    auto *body = new QWidget;
    setFontRole(body, "plain");
    body->setFont(roleFont("plain", QFont()));
    outer->addWidget(body);
    QBoxLayout *lay = horizontal ? static_cast<QBoxLayout *>(new QHBoxLayout(body)) : new QVBoxLayout(body);
    lay->setContentsMargins(padding, padding, padding, padding);
    lay->setSpacing(2);
    *inner = lay;
    return g;
}

QHBoxLayout *hrow(QBoxLayout *parent) {
    auto *r = new QHBoxLayout;
    r->setContentsMargins(0, 0, 0, 0);
    r->setSpacing(0);
    parent->addLayout(r);
    return r;
}

QPushButton *button(const QString &text, std::function<void()> f, int width_chars) {
    auto *b = new QPushButton(text);
    b->setAutoDefault(false);
    b->setFocusPolicy(Qt::NoFocus);                   // Tab never stops on a button
    if (width_chars) b->setMinimumWidth(QFontMetrics(b->font()).horizontalAdvance('0') * (width_chars + 3));
    QObject::connect(b, &QPushButton::clicked, b, [f]() { f(); });
    return b;
}

// a button in a frame laid out like the boxes (an empty title line above it)
QWidget *nowBox(QBoxLayout *row, const QString &text, std::function<void()> f, QPushButton **out) {
    auto *box = new QWidget;
    auto *l = new QVBoxLayout(box);
    l->setContentsMargins(0, 2, 6, 2);
    l->setSpacing(1);
    l->addWidget(new QLabel(" "));
    auto *b = button(text, f, 5);
    l->addWidget(b);
    row->addWidget(box, 0, Qt::AlignBottom);
    if (out) *out = b;
    return box;
}

QPlainTextEdit *readOnlyText(const QFont &f) {
    auto *t = new QPlainTextEdit;
    t->setFont(f);
    t->setReadOnly(true);
    t->setLineWrapMode(QPlainTextEdit::NoWrap);
    return t;
}

void RowDelegate::paint(QPainter *p, const QStyleOptionViewItem &o, const QModelIndex &i) const {
    QStyleOptionViewItem opt(o);
    initStyleOption(&opt, i);
    QVariant bg = i.data(Qt::BackgroundRole);
    if (opt.state & QStyle::State_Selected) {
        opt.state &= ~QStyle::State_Selected;
        opt.backgroundBrush = QColor(SEL_ORANGE);
        opt.palette.setColor(QPalette::Text, Qt::black);
    } else if (bg.isValid()) {
        opt.palette.setColor(QPalette::Text, Qt::black);
    }
    opt.state &= ~QStyle::State_HasFocus;
    opt.state &= ~QStyle::State_MouseOver;
    if (opt.backgroundBrush.style() != Qt::NoBrush) p->fillRect(opt.rect, opt.backgroundBrush);
    opt.backgroundBrush = Qt::NoBrush;
    const QWidget *w = opt.widget;
    QStyle *s = w ? w->style() : QApplication::style();
    s->drawControl(QStyle::CE_ItemViewItem, &opt, p, w);
}

QTreeWidget *simpleTree(const QList<QPair<QString, int>> &cols, bool multi) {
    auto *t = new QTreeWidget;
    t->setRootIsDecorated(false);
    t->setColumnCount(cols.size());
    QStringList heads;
    for (const auto &c : cols) heads << c.first;
    t->setHeaderLabels(heads);
    for (int i = 0; i < cols.size(); ++i) t->setColumnWidth(i, cols[i].second);
    t->setSelectionMode(multi ? QAbstractItemView::ExtendedSelection : QAbstractItemView::SingleSelection);
    t->setItemDelegate(new RowDelegate(t));
    t->setUniformRowHeights(true);
    return t;
}

// ---------------------------------------------------------------- SortableList
void SortableList::build_tree(QBoxLayout *parent) {
    tree = new QTreeWidget;
    tree->setRootIsDecorated(false);
    tree->setUniformRowHeights(true);
    tree->setColumnCount(list_columns.size());
    tree->setSelectionMode(QAbstractItemView::SingleSelection);
    tree->setItemDelegate(new RowDelegate(tree));
    tree->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    tree->header()->setStretchLastSection(false);
    tree->header()->setSectionsClickable(true);
    tree->header()->setSectionsMovable(false);
    for (int i = 0; i < list_columns.size(); ++i) tree->setColumnWidth(i, list_columns[i].width);
    update_headings();
    QObject::connect(tree->header(), &QHeaderView::sectionClicked, tree, [this](int i) {
        if (i >= 0 && i < list_columns.size()) sort_by(list_columns[i].id);
    });
    QObject::connect(tree, &QTreeWidget::itemSelectionChanged, tree, [this]() {
        if (!selecting) on_select();
    });
    parent->addWidget(tree, 1);
}

void SortableList::fill_tree(const QList<Rec> &rows, const QString &id_field, std::optional<qint64> select_id,
                             RowFn colour, std::function<QStringList(const Rec &)> values,
                             std::function<bool(const Rec &)> first) {
    selecting = true;
    int scroll = tree->verticalScrollBar()->value();
    tree->clear();
    QString field;
    for (const auto &c : list_columns)
        if (c.id == sort_col) field = c.field;
    QList<Rec> filled, empty;
    for (const auto &r : rows) (r.value(field).trimmed().isEmpty() ? empty : filled) << r;
    QString col = sort_col;
    std::stable_sort(filled.begin(), filled.end(), [&](const Rec &a, const Rec &b) {
        SortKey ka = sort_value(col, a.value(field)), kb = sort_value(col, b.value(field));
        return sort_rev ? kb < ka : ka < kb;
    });
    QList<Rec> ordered = filled + empty;
    if (first) {
        QList<Rec> a, b;
        for (const auto &r : ordered) (first(r) ? a : b) << r;
        ordered = a + b;
    }
    QTreeWidgetItem *sel = nullptr;
    QList<QTreeWidgetItem *> items;
    for (const auto &row : ordered) {
        QStringList vals;
        if (values) vals = values(row);
        else
            for (const auto &c : list_columns) vals << row.value(c.field);
        auto *it = new QTreeWidgetItem(vals);
        it->setData(0, Qt::UserRole, row.value(id_field).toLongLong());
        if (colour) {
            QString c = colour(row);
            if (!c.isEmpty())
                for (int i = 0; i < vals.size(); ++i) {
                    it->setBackground(i, QColor(c));
                    it->setForeground(i, QColor("#000000"));
                }
        }
        for (int i = 0; i < vals.size(); ++i) it->setToolTip(i, QString());
        items << it;
        if (select_id && row.value(id_field).toLongLong() == *select_id) sel = it;
    }
    tree->addTopLevelItems(items);
    tree->verticalScrollBar()->setValue(scroll);
    if (sel) {
        tree->setCurrentItem(sel);
        sel->setSelected(true);
        tree->scrollToItem(sel);
    }
    selecting = false;
}

void SortableList::update_headings() {
    QStringList heads;
    for (const auto &c : list_columns) {
        QString mark;
        if (c.id == sort_col) mark = sort_rev ? QString(" ▼") : QString(" ▲");
        heads << c.title + mark;
    }
    tree->setHeaderLabels(heads);
}

void SortableList::sort_by(const QString &col) {
    if (sort_col == col) sort_rev = !sort_rev;
    else {
        sort_col = col;
        sort_rev = false;
    }
    update_headings();
    refresh_list(current_id);
}

void SortableList::deselect_tree() {
    selecting = true;
    tree->clearSelection();
    tree->setCurrentItem(nullptr);
    selecting = false;
}

bool SortableList::tree_has(qint64 id) const {
    for (int i = 0; i < tree->topLevelItemCount(); ++i)
        if (tree->topLevelItem(i)->data(0, Qt::UserRole).toLongLong() == id) return true;
    return false;
}

void SortableList::select_row(qint64 id) {
    selecting = true;
    for (int i = 0; i < tree->topLevelItemCount(); ++i) {
        auto *it = tree->topLevelItem(i);
        if (it->data(0, Qt::UserRole).toLongLong() == id) {
            tree->clearSelection();
            tree->setCurrentItem(it);
            it->setSelected(true);
            tree->scrollToItem(it);
        }
    }
    selecting = false;
}

void SortableList::on_select() {
    auto sel = tree->selectedItems();
    if (sel.isEmpty()) return;
    qint64 rid = sel[0]->data(0, Qt::UserRole).toLongLong();
    if (current_id && rid == *current_id) return;
    if (!confirm_discard()) {
        if (current_id && tree_has(*current_id)) select_row(*current_id);
        else deselect_tree();
        return;
    }
    load(rid);
}

// ---------------------------------------------------------------- FormPanel
void FormPanel::focus(const QString &k) const {
    if (auto *w = entry(k)) {
        w->setFocus(Qt::OtherFocusReason);
        w->setCursorPosition(w->text().size());
    }
}

QList<QWidget *> FormPanel::lock_entries() {
    QList<QWidget *> out;
    for (const auto &w : widgets)
        if (w) out << w.data();
    return out;
}

void FormPanel::status(const QString &text) { app->setStatus(text); }

void FormPanel::on_change() {
    if (loading) return;
    dirty = true;
    update_derived();
    app->updateTitle();
}

void FormPanel::prec_focus_out() {
    QString norm = prec_norm();
    if (norm != val("precedence")) var("precedence").set(norm);
}

bool FormPanel::confirm_discard(const QString &prompt) {
    if (!is_unsaved()) return true;
    int ans = mb::askyesnocancel("Save current " + kind + "?",
                                 prompt.isEmpty() ? "Save changes to this " + kind + "?" : prompt);
    if (ans < 0) return false;
    return ans ? save() : true;
}

void FormPanel::start_fresh(const Rec &rec, const QString &message, bool make_dirty) {
    current_id.reset();
    deselect_tree();
    fill_form(rec);
    if (make_dirty) {
        dirty = true;
        app->updateTitle();
    }
    status(message);
}

void FormPanel::new_radiogram(bool force) {
    if (!force && !confirm_discard("Do you want to save the current " + kind + " before starting a new one?")) return;
    start_fresh(new_record(), "New " + kind + " (not yet saved)");
    focus_start();
}

void FormPanel::clear_form() {
    if (is_unsaved() && !mb::askyesno("Clear all fields", "Clear all fields? Anything not saved will be lost."))
        return;
    start_fresh(empty_record(), "All " + kind + " fields cleared");
    focus_start();
}

void FormPanel::duplicate_rec(const Rec &rec) {
    start_fresh(rec, "Duplicated as a new " + kind + " (not yet saved)", true);
}

static QString cap(const QString &s) { return s.left(1).toUpper() + s.mid(1); }

QCheckBox *FormPanel::lock_checkbox() {
    auto *cb = new QCheckBox("Lock Record");
    cb->setFocusPolicy(Qt::NoFocus);
    lock_var->bind(cb, "X", "", [this]() { lock_clicked(); });
    tip(cb, "Lock this " + kind + " so it cannot be changed or deleted by mistake. Unticking asks first.");
    return cb;
}

void FormPanel::lock_clicked() {
    Var *lv = lock_var;
    QString what = kind;
    if (!lv->get().trimmed().isEmpty()) {
        if (!current_id && !is_unsaved()) {
            lv->set("");
            mb::showinfo("Lock Record", "There is nothing to lock yet: fill in and save the " + what + " first.");
            return;
        }
        if (!current_id || dirty) {
            if (!mb::askyesno("Lock Record", "Save this " + what + " and lock it?")) {
                lv->set("");
                return;
            }
            if (!save()) {
                lv->set("");
                return;
            }
            lv->set("X");
        }
        db_set_locked(*current_id, true);
        refresh_list(current_id);
        set_locked_widgets(true);
        status(cap(what) + " locked: it cannot be changed or deleted until Lock Record is unticked");
    } else {
        if (!mb::askyesno("Unlock Record", "Are you sure you want to unlock this " + what +
                                               "?\n\nOnce unlocked it can be changed or deleted.")) {
            lv->set("X");
            return;
        }
        if (current_id) {
            db_set_locked(*current_id, false);
            refresh_list(current_id);
        }
        set_locked_widgets(false);
        status(cap(what) + " unlocked");
    }
}

void FormPanel::set_locked_widgets(bool locked, bool update) {
    for (QWidget *w : lock_entries()) {
        if (auto *e = qobject_cast<QLineEdit *>(w)) e->setReadOnly(locked);
        else if (auto *c = qobject_cast<QComboBox *>(w)) c->setEnabled(!locked);
    }
    for (QWidget *t : lock_texts())
        if (auto *p = qobject_cast<QPlainTextEdit *>(t)) p->setReadOnly(locked);
        else if (auto *q = qobject_cast<QTextEdit *>(t)) q->setReadOnly(locked);
    for (WordGrid *g : lock_grids()) g->set_locked(locked);
    for (const auto &b : lock_buttons)
        if (b) b->setEnabled(!locked);
    lock_snapshot.reset();
    if (update) update_derived();
    if (locked && !v.empty()) {
        QMap<QString, QString> snap;
        for (const auto &[k, var] : v)
            if (k != "locked") snap[k] = var->get();
        lock_snapshot = snap;
    }
}

bool FormPanel::locked_revert(const QString &key) {
    if (!lock_snapshot || loading || !lock_snapshot->contains(key)) return false;
    QString want = lock_snapshot->value(key);
    if (val(key) != want) var(key).set(want);
    return true;
}

bool FormPanel::locked_save() {
    if (is_locked() && current_id && !dirty) {
        status("This " + kind + " is locked: nothing to save (untick Lock Record to change it)");
        return true;
    }
    return false;
}

void FormPanel::delete_current() {
    if (is_locked()) {
        mb::showinfo("Locked", "This " + kind + " is locked. Untick Lock Record before deleting it.");
        return;
    }
    if (!current_id) {
        if (mb::askyesno("Discard", "Discard this unsaved " + kind + "?")) new_radiogram(true);
        return;
    }
    auto rec = db_get(*current_id);
    if (!rec) return;
    if (mb::askyesno("Delete " + kind, "Permanently delete " + kind + " " + describe(*rec) + "?")) {
        db_remove(*current_id);
        current_id.reset();
        refresh_list();
        new_radiogram(true);
        status(cap(kind) + " deleted");
    }
}

void FormPanel::load(qint64 rid) {
    auto rec = db_get(rid);
    if (rec) {
        current_id = rid;
        fill_form(*rec);
        status("Loaded " + kind + " " + describe(*rec));
        app->refreshToolTab();
    }
}

void FormPanel::after_db_change() {
    current_id.reset();
    search_var.set("");
    refresh_list();
    new_radiogram(true);
}

bool FormPanel::key_ok(qint64 key, const Rec &rec, std::function<std::optional<Rec>(qint64)> get,
                       std::function<bool(const Rec &, const Rec &)> same) {
    if (current_id && key == *current_id) return true;
    auto other = get(key);
    if (!other) return true;
    if (same(*other, rec))
        return mb::askyesno("Already stored", "An identical " + kind + " (" + describe(*other) +
                                                  ") is already stored. Replace it with this one?");
    mb::showwarning("Key clash", "A different stored " + kind +
                                     " happens to produce the same CRC-32 key (this is extremely rare). Change any "
                                     "field slightly and save again.");
    return false;
}

// the list pane of a form: a title, a search box, notes, the sortable list
QWidget *FormPanel::build_list_frame(const QString &title, const QString &search_label, const QStringList &notes) {
    list_frame = new QWidget;
    auto *left = new QVBoxLayout(list_frame);
    left->setContentsMargins(0, 0, 0, 0);
    left->setSpacing(2);
    auto *t = new QLabel(title);
    setFontRole(t, "bold");
    t->setFont(roleFont("bold", QFont()));
    left->addWidget(t);
    left->addSpacing(4);
    left->addWidget(new QLabel(search_label));
    auto *search = new QLineEdit;
    search_var.bind(search);
    search_var.trace([this]() { refresh_list(current_id); });
    left->addWidget(search);
    left->addSpacing(2);
    for (const auto &n : notes) left->addWidget(dimLabel(n, nullptr, 300));
    build_tree(left);
    return list_frame;
}

// ================================================================ ICS 213
ICS213Panel::ICS213Panel(RadiogramApp *a, QWidget *tab) {
    app = a;
    kind = "ICS 213 message";
    for (const auto &c : consts::get("ICS_LIST_COLUMNS").toArray()) {
        auto l = c.toArray();
        list_columns << ListColumn{l[0].toString(), l[1].toString(), l[2].toInt(), l[3].toString()};
    }
    for (const auto &k : ICS_VAR_KEYS + ICS_SPLIT_KEYS) v[k] = std::make_unique<Var>();
    lock_var = v["locked"].get();
    sort_col = "num";
    sort_rev = true;
    build_edit(tab);
    build_list_frame("ICS 213 Messages", "Search for messages",
                     {"Green = Msg Sent not ticked; blue = Msg Sent ticked; red = locked",
                      "Click a column title to sort the list"});
    for (auto &[key, var] : v) {
        QString k = key;
        var->trace([this, k]() { on_var(k); });
    }
}

std::optional<Rec> ICS213Panel::db_get(qint64 key) { return app->db->ics_get(key); }
void ICS213Panel::db_remove(qint64 key) { app->db->ics_delete(key); }
void ICS213Panel::db_set_locked(qint64 key, bool locked) { app->db->ics_set_locked(key, locked); }
QList<WordGrid *> ICS213Panel::lock_grids() {
    QList<WordGrid *> out;
    for (auto &[k, p] : parts) out << p.grid;
    return out;
}

QLineEdit *ICS213Panel::field(QBoxLayout *row, const QString &label, const QString &key, int width) {
    QLabel *title = nullptr;
    QLineEdit *w = labeled_entry(row, label, v[key].get(), width, &title);
    auto help = consts::strMap("ICS_FIELD_HELP");
    if (help.contains(key)) tip(title, consts::strMap("ICS_HELP").value(help.value(key)));
    if (ICS_TEXT_KEYS.contains(key))
        onFocusOut(w, [this, key, w]() { recase_entry(v[key].get(), w, "text", false); });
    widgets[key] = w;
    return w;
}

QGroupBox *ICS213Panel::block(const QString &title, const QString &help_key, QBoxLayout **inner) {
    QGroupBox *g = group(title, inner);
    tip(g, consts::strMap("ICS_HELP").value(help_key));
    return g;
}

void ICS213Panel::build_edit(QWidget *tab) {
    auto *lay = new QVBoxLayout(tab);
    lay->setContentsMargins(6, 6, 6, 6);
    lay->setSpacing(6);
    QBoxLayout *pre;
    lay->addWidget(group("Preamble", &pre));
    auto *r0 = hrow(pre);
    field(r0, "Incident name", "incident_name", 40);
    r0->addStretch(1);
    r0->addWidget(lock_checkbox(), 0, Qt::AlignTop | Qt::AlignRight);
    auto *r1 = hrow(pre);
    field(r1, "Number", "number", 8);
    QLabel *prec_title = nullptr;
    QLineEdit *prec = labeled_entry(r1, "Precedence", v["precedence"].get(), 18, &prec_title);
    widgets["precedence"] = prec;
    onFocusOut(prec, [this]() { prec_focus_out(); });
    onKey(prec, Qt::Key_Tab, [this]() {
        prec_focus_out();
        focus("to_name");
        return true;
    });
    tip(prec, precedence_tip());
    tip(prec_title, precedence_tip());
    QLineEdit *chk = field(r1, "Check", "msg_check", 7);
    tip(chk, "Check for the Message (the word count)");
    r1->addStretch(1);
    auto *r2 = hrow(pre);
    field(r2, "To (name)", "to_name", 24);
    field(r2, "To (position)", "to_position", 20);
    field(r2, "From (name)", "from_name", 24);
    field(r2, "From (position)", "from_position", 20);
    r2->addStretch(1);
    auto *r3 = hrow(pre);
    field(r3, "Subject", "subject", 50);
    field(r3, "Time", "time_filed", 6);
    QLineEdit *d = field(r3, "Date", "date_filed", 10);
    onFocusOut(d, [this]() { tidy("date_filed", ics_md); });
    v["date_filed_year"] = std::make_unique<Var>();
    year_box(d, &var("date_filed"), &var("date_filed_year"), [this]() { return loading; }, true,
             "Date as mm/dd, e.g. 12/03 (this year), or 12/03/2025 for another year. The year is kept but not "
             "shown in the box.");
    now_button(r3, [this]() { fill_now(); },
               "Fill in Time and Date with the time now: 1420Z (UTC) or 0920L (local) and 12/03/2026, as chosen in "
               "Options");
    r3->addStretch(1);

    QBoxLayout *msg;
    lay->addWidget(block("Message", "message", &msg));
    build_part(msg, "message", "msg_check", [this]() { focus("approved_name"); });

    QBoxLayout *appr;
    lay->addWidget(block("Approved by", "approved", &appr));
    auto *ra = hrow(appr);
    field(ra, "Name", "approved_name", 24);
    field(ra, "Signature", "approved_sig", 20);
    field(ra, "Position / Title", "approved_position", 24);
    auto *sent = new QCheckBox("Msg Sent");
    v["msg_sent"]->bind(sent, "X", "");
    ra->addSpacing(14);
    ra->addWidget(sent, 0, Qt::AlignBottom);
    ra->addStretch(1);
    lock_buttons << sent;

    QBoxLayout *rep;
    lay->addWidget(block("Reply", "reply", &rep));
    build_part(rep, "reply", "reply_check", [this]() { focus("replied_name"); });

    QBoxLayout *repd;
    lay->addWidget(block("Replied by", "replied", &repd));
    auto *rr = hrow(repd);
    field(rr, "Name", "replied_name", 24);
    field(rr, "Position / Title", "replied_position", 20);
    field(rr, "Signature", "replied_sig", 20);
    QLineEdit *rt = field(rr, "Time", "replied_time", 6);
    onFocusOut(rt, [this]() { tidy("replied_time", tidy_time); });
    tip(rt, "Time of the reply, 24-hour, e.g. 1420Z or 0920L");
    QLineEdit *rd = field(rr, "Date", "replied_date", 10);
    onFocusOut(rd, [this]() { tidy("replied_date", ics_md); });
    v["replied_year"] = std::make_unique<Var>();
    year_box(rd, &var("replied_date"), &var("replied_year"), [this]() { return loading; }, true,
             "Date of the reply as mm/dd, e.g. 12/03 (this year), or 12/03/2025 for another year. The year is kept "
             "but not shown in the box.");
    now_button(rr, [this]() { fill_now("replied_date", "replied_time", "Replied by Time and Date"); },
               "Fill in the date and time of the reply: now, e.g. 12/03/2026 and 1420Z (UTC) or 0920L (local), as "
               "chosen in Options");
    rr->addStretch(1);
    lay->addStretch(1);
}

void ICS213Panel::build_part(QBoxLayout *parent, const QString &which, const QString &check_key,
                             std::function<void()> on_enter) {
    auto *grid = new WordGrid(nullptr, [this]() { on_change(); }, app->mono, [this]() { limit_notice(); }, on_enter,
                              [this]() { check_on_exit(); });
    parent->addWidget(grid, 0, Qt::AlignHCenter);
    auto *bar = hrow(parent);
    auto *lbl = new QLabel("Words: 0");
    bar->addWidget(lbl);
    if (which == "reply") {
        bar->addSpacing(16);
        bar->addWidget(new QLabel("Check"));
        bar->addSpacing(4);
        auto *ent = new QLineEdit;
        setCharsWidth(ent, 7);
        v[check_key]->bind(ent);
        bar->addWidget(ent);
        widgets[check_key] = ent;
        tip(ent, "Check for the Reply (the word count)");
    } else {
        bar->addSpacing(16);
        bar->addWidget(dimLabel("Check is in the Preamble"));
    }
    bar->addStretch(1);
    Var *auto_ = new Var("1");
    auto *auto_cb = new QCheckBox("Auto Check");
    auto_cb->setFocusPolicy(Qt::NoFocus);
    auto_->bind(auto_cb, "1", "0", [this]() { on_change(); });
    bar->addWidget(auto_cb);
    bar->addSpacing(8);
    lock_buttons << auto_cb;
    QString exc_key = which == "message" ? "exception" : "reply_exception";
    auto *exc = new QCheckBox("Exception");
    exc->setFocusPolicy(Qt::NoFocus);
    v[exc_key]->bind(exc, "X", "");
    bar->addWidget(exc);
    lock_buttons << exc;
    tip(exc, QString("Tick to allow more than %1 words in the %2 text.")
                 .arg(WORD_LIMIT)
                 .arg(which == "message" ? "Message" : "Reply"));
    parts[which] = Part{grid, lbl, auto_, check_key};
}

void ICS213Panel::now_button(QBoxLayout *row, std::function<void()> command, const QString &tiptext) {
    auto *b = button("Now", command, 5);
    row->addSpacing(0);
    row->addWidget(b, 0, Qt::AlignBottom);
    row->addSpacing(6);
    lock_buttons << b;
    tip(b, tiptext);
}

void ICS213Panel::fill_now(const QString &date_key, const QString &time_key, const QString &what) {
    auto [t, mark] = app->nowTime();
    QString date = t.toString("MM/dd/yyyy"), hhmm = t.toString("HHmm") + mark;
    QStringList oldp;
    for (const auto &x : {val(date_key).trimmed(), val(time_key).trimmed()})
        if (!x.isEmpty()) oldp << x;
    QString old = oldp.join(" ");
    if (!old.isEmpty() && old != date + " " + hhmm && !app->okToReplace(what, old, date + " " + hhmm)) return;
    var(date_key).set(date);
    var(time_key).set(hhmm);
}

void ICS213Panel::tidy(const QString &key, std::function<QString(const QString &)> how) {
    if (is_locked()) return;
    QString value = val(key);
    QString t = how(value);
    if (t != split(value.toUpper()).join(" ")) var(key).set(t);
}

void ICS213Panel::on_var(const QString &key) {
    if (key == "locked" || locked_revert(key)) return;
    Var *vr = v[key].get();
    recase_entry(vr, entry(key), ICS_TEXT_KEYS.contains(key) ? "text" : "at");
    QString value = vr->get();
    if (key == "precedence") {
        if (!precedence_typing_ok(value)) {
            vr->set(loading ? QString() : prev_prec);
            if (auto *w = entry(key)) w->setCursorPosition(w->text().size());
            return;
        }
        prev_prec = value;
    }
    on_change();
}

void ICS213Panel::limit_notice() {
    status(QString("Message and Reply text are limited to %1 words each unless Precedence is EMERGENCY or that "
                   "text's Exception is ticked.")
               .arg(WORD_LIMIT));
}

void ICS213Panel::check_on_exit() {
    if (!loading) update_checks();
}

QString ICS213Panel::computed_check(const QString &which) {
    int n = text_words(parts[which].grid).size();
    return n ? QString::number(n) : QString();
}

void ICS213Panel::update_checks() {
    for (auto &[which, p] : parts)
        if (p.auto_->getBool()) {
            QString c = computed_check(which);
            if (val(p.check) != c) var(p.check).set(c);
        }
}

bool ICS213Panel::limited(const QString &which, std::optional<QString> prec, std::optional<QString> exception) {
    QString key = which == "message" ? "exception" : "reply_exception";
    QString p = prec ? *prec : prec_norm();
    QString e = exception ? *exception : val(key);
    if (is_emergency(p)) return false;
    return e.trimmed().isEmpty();
}

void ICS213Panel::update_derived() {
    update_checks();
    for (auto &[which, p] : parts) {
        bool lim = limited(which);
        p.grid->set_limit(lim);
        int n = p.grid->count();
        if (lim) {
            QString over = n > WORD_LIMIT ? "   OVER LIMIT: shorten, tick Exception, or set Precedence to EMERGENCY" : "";
            p.lbl->setText(QString("Words: %1 / %2%3").arg(n).arg(WORD_LIMIT).arg(over));
        } else if (is_emergency(prec_norm())) {
            p.lbl->setText(QString("Words: %1   (EMERGENCY: no word limit)").arg(n));
        } else {
            p.lbl->setText(QString("Words: %1   (Exception: no word limit)").arg(n));
        }
    }
}

void ICS213Panel::duplicate() {
    Rec rec = collect();
    for (const char *k : {"number", "msg_sent", "reply", "reply_check", "reply_exception", "replied_name",
                          "replied_position", "replied_sig", "replied_dt", "locked"})
        rec[k] = "";
    duplicate_rec(rec);
}

Rec ICS213Panel::collect(bool upper) {
    for (auto &[k, p] : parts) p.grid->settle_all();
    Rec rec;
    for (const auto &k : ICS_VAR_KEYS) rec[k] = val(k).trimmed();
    // the boxes show mm/dd; the year is put back for the record
    rec["date_filed"] = ics_with_year(val("date_filed"), val("date_filed_year"));
    QStringList dt;
    for (const auto &x : {ics_with_year(val("replied_date"), val("replied_year")), val("replied_time").trimmed()})
        if (!x.isEmpty()) dt << x;
    rec["replied_dt"] = dt.join(" ");
    rec["message"] = text_words(parts["message"].grid).join(" ");
    rec["reply"] = text_words(parts["reply"].grid).join(" ");
    rec["precedence"] = prec_norm();
    if (upper)
        for (auto it = rec.begin(); it != rec.end(); ++it) it.value() = it.value().toUpper();
    return rec;
}

void ICS213Panel::fill_form(const Rec &rec) {
    set_locked_widgets(false, false);
    loading = true;
    var("date_filed_year").set(QString());
    var("replied_year").set(QString());
    for (const auto &k : ICS_VAR_KEYS) var(k).set(rec.value(k));
    var("date_filed").set(ics_md(val("date_filed")));
    auto [date, hhmm] = split_ics_date_time(rec.value("replied_dt"));
    var("replied_date").set(date);
    var("replied_date").set(ics_md(date));
    var("replied_time").set(hhmm);
    QString prec = rec.value("precedence").trimmed().toUpper();
    for (auto &[which, p] : parts) {
        QString exc_key = which == "message" ? "exception" : "reply_exception";
        p.grid->set_limit(limited(which, prec, rec.value(exc_key)));
        p.grid->set_words(split(rec.value(which)));
        QString check = rec.value(p.check);
        QString computed = computed_check(which);
        p.auto_->setBool(check.isEmpty() || check == computed);
        if (p.auto_->getBool()) var(p.check).set(computed);
    }
    loading = false;
    set_locked_widgets(is_locked());
    dirty = false;
    app->updateTitle();
}

Rec ICS213Panel::blank_record() {
    Rec r;
    for (const auto &c : ICS_COLUMNS) r[c] = "";
    return r;
}

bool ICS213Panel::is_unsaved() {
    if (dirty) return true;
    return !current_id && (parts["message"].grid->count() || parts["reply"].grid->count() ||
                           !val("to_name").trimmed().isEmpty());
}

bool ICS213Panel::save() {
    if (locked_save()) return true;
    update_checks();
    Rec rec = collect(true);
    Database *db = app->db.get();
    if (rec["number"].isEmpty()) {
        mb::showwarning("Missing number", "Please enter a message number.");
        return false;
    }
    if (!PRECEDENCES.contains(rec["precedence"])) {
        mb::showwarning("Precedence", "Precedence must be R, C, W, P or EMERGENCY (TEST in front for an exercise "
                                      "message).");
        return false;
    }
    for (const auto &[which, label] : QList<QPair<QString, QString>>{{"message", "Message"}, {"reply", "Reply"}}) {
        QString exc_key = which == "message" ? "exception" : "reply_exception";
        if (limited(which, rec["precedence"], rec[exc_key]) && split(rec[which]).size() > WORD_LIMIT) {
            mb::showwarning("Too many words", QString("The %1 text is limited to %2 words unless the Precedence is "
                                                      "EMERGENCY or the %1's Exception is ticked.")
                                                  .arg(label)
                                                  .arg(WORD_LIMIT));
            return false;
        }
    }
    if (rec["to_name"].isEmpty()) {
        mb::showwarning("Missing address", "Please enter who the message is To.");
        return false;
    }
    if (rec["message"].isEmpty()) {
        mb::showwarning("Missing text", "The Message text is empty.");
        return false;
    }
    for (const auto &[which, label] : QList<QPair<QString, QString>>{{"message", "Message"}, {"reply", "Reply"}}) {
        Part &p = parts[which];
        if (!p.auto_->getBool() && rec[p.check] != computed_check(which).toUpper()) {
            if (!mb::askyesno("Check mismatch", QString("The %1 Check is '%2' but the text has %3 words. Save anyway?")
                                                    .arg(label, rec[p.check])
                                                    .arg(split(rec[which]).size())))
                return false;
        }
    }
    if (!key_ok(Database::ics_crc_of(rec), rec, [db](qint64 k) { return db->ics_get(k); },
                Database::ics_same_content))
        return false;
    current_id = db->ics_store(rec, current_id);
    fill_form(*db->ics_get(*current_id));
    refresh_list(current_id);
    status(QString("Saved ICS 213 message #%1 (key %2)")
               .arg(rec["number"])
               .arg(QString::number(*current_id, 16).toUpper().rightJustified(8, '0')));
    return true;
}

void ICS213Panel::refresh_list(std::optional<qint64> select_id) {
    fill_tree(app->db->ics_list(search_var.get().trimmed()), "crc", select_id, [](const Rec &r) {
        if (!r.value("locked").trimmed().isEmpty()) return ROW_RED;
        return r.value("msg_sent").trimmed().isEmpty() ? ROW_GREEN : ROW_BLUE;
    });
}

QString ICS213Panel::current_text() { return format_ics213(collect(true)); }

void ICS213Panel::show_text() { new TextWindow(app, "ICS 213 Text", current_text(), PREVIEW_WIDTH); }

QString ICS213Panel::file_name(const QString &ext) {
    Rec rec = collect(true);
    return QString("ICS 213 Num %1-%2.%3")
        .arg(safe_name(rec["number"]))
        .arg(QString::number(Database::ics_crc_of(rec), 16).toUpper().rightJustified(8, '0'))
        .arg(ext);
}

void ICS213Panel::export_txt() { export_text(app, file_name("txt"), current_text()); }

void ICS213Panel::winlink() {
    QStringList subj;
    for (const auto &x : {norm_precedence(val("precedence")), val("to_name").trimmed().toUpper()})
        if (!x.isEmpty()) subj << x;
    new TextWindow(app, "WinLink - ICS 213 (RRI Radiogram-ICS213)",
                   winlink_ics213_text(collect(true), app->myStation()), WINLINK_WIDTH,
                   "To: RRI-REGION# (the liaison of the addressee's region, e.g. RRI-REGION8 for MI, OH, WV)\nCc: "
                   "RRI-ARCHIVE\nSubject: QTC 1 " +
                       subj.join(" "));
}

void ICS213Panel::send() {
    update_checks();
    Rec rec = collect(true);
    if (rec["message"].isEmpty()) {
        mb::showwarning("Send", "The Message text is empty.");
        return;
    }
    new VoiceWindow(app, rec, [](const Rec &r, const QString &e) { return voice_ics213_text(r, e); },
                    "Send by Voice - ICS 213");
}

void ICS213Panel::pdf() {
    FormPDF p = build_ics213_pdf(collect(true));
    make_pdf(app, p, file_name("pdf"));
}

// ================================================================ Notes
QString stamp_iso(const QString &iso) { return QString(iso).replace("T", " ").left(16); }

// ---------------------------------------------------------------- note text: lists and indents
// a list mark at the start of a line (after its indent): a bullet, a dash or star, or 1. / 1)
static const QRegularExpression NOTE_MARK(R"(^([ \t]*)(•|-|\*|(\d{1,3})([.)]))[ \t]+)");

static QString expand_tabs(const QString &line, int width) {
    QString out;
    for (QChar c : line) {
        if (c == '\t') {
            int n = width - (out.size() % width);
            out += QString(n, ' ');
        } else {
            out += c;
        }
    }
    return out;
}

// wrap one line of a note, keeping its indent; a list item's later lines line up under its text
static QStringList note_wrap(const QString &line, double width, const std::function<double(const QString &)> &w) {
    int lead = 0;
    while (lead < line.size() && line[lead] == ' ') ++lead;
    QString first = line.left(lead), rest = line.mid(lead);
    QString hang = first;
    auto m = QRegularExpression(R"(^(•|-|\*|\d{1,3}[.)])( +))").match(rest);
    if (m.hasMatch()) {
        first += m.captured(0);
        hang += QString(m.capturedLength(0), ' ');
        rest = rest.mid(m.capturedLength(0));
    }
    QStringList words = rest.split(' ', Qt::SkipEmptyParts);
    QStringList out;
    QString cur = first;
    bool empty = true;
    for (const auto &word : words) {
        QString trial = empty ? cur + word : cur + " " + word;
        if (!empty && w(trial) > width) {
            out << cur;
            cur = hang + word;
        } else {
            cur = trial;
        }
        empty = false;
    }
    out << (empty ? first.trimmed().isEmpty() ? QString() : first : cur);
    return out;
}

FormPDF build_note_pdf(const Rec &rec) {
    FormPDF pdf;
    pdf.footer = APP_TITLE;
    pdf.title("NOTE", "");
    pdf.cell_row({{400, "TITLE", {rec.value("title")}}, {140, "SAVED", {rec.value("saved")}}});
    pdf.strip("TEXT");
    QStringList lines;
    for (const auto &para : splitlines(rec.value("body")))
        lines += note_wrap(para, 526, [](const QString &s) { return text_width(s, 10.5, 1); });
    for (const auto &line : lines) {
        pdf.ensure(14);
        pdf.text(FormPDF::LEFT + 4, pdf.y + 11, line, 10.5, 1);
        pdf.y += 14;
    }
    return pdf;
}

NotesPanel::NotesPanel(RadiogramApp *a, QWidget *tab) {
    app = a;
    kind = "note";
    for (const auto &c : consts::get("NOTE_LIST_COLUMNS").toArray()) {
        auto l = c.toArray();
        list_columns << ListColumn{l[0].toString(), l[1].toString(), l[2].toInt(), l[3].toString()};
    }
    lock_var = &lock_store;
    sort_col = "updated";
    sort_rev = true;

    auto *lay = new QVBoxLayout(tab);
    lay->setContentsMargins(6, 6, 6, 6);
    lay->setSpacing(6);
    QBoxLayout *box;
    lay->addWidget(group("Title", &box));
    auto *row = hrow(box);
    e_title = new QLineEdit;
    setCharsWidth(e_title, 50);
    e_title->setMinimumWidth(charsWidth(e_title->font(), 20));
    e_title->setMaximumWidth(QWIDGETSIZE_MAX);
    title_var.bind(e_title);
    row->addWidget(e_title, 1);
    row->addSpacing(12);
    row->addWidget(new QLabel("Text size"));
    row->addSpacing(4);
    note_font = QApplication::font();
    int start = note_font.pointSize() > 0 ? note_font.pointSize() : 10;
    int saved = start;
    QJsonValue cv = load_config().value("notes_text_size");
    if (cv.isDouble()) saved = cv.toInt();
    else if (cv.isString() && cv.toString().toInt()) saved = cv.toString().toInt();
    saved = std::min(24, std::max(8, saved));
    size_var.set(QString::number(saved));
    note_font.setPointSize(saved);
    auto *size_box = new QComboBox;
    for (int n = 8; n <= 24; ++n) size_box->addItem(QString::number(n));
    size_box->setFocusPolicy(Qt::NoFocus);
    size_var.bind(size_box);
    QObject::connect(size_box, &QComboBox::activated, size_box, [this](int) { text_size_changed(); });
    tip(size_box, "Size of the text in the Note block, 8 to 24 (only how it looks on the screen; remembered for next "
                  "time)");
    row->addWidget(size_box);
    row->addSpacing(8);
    row->addWidget(lock_checkbox());
    box->addWidget(dimLabel("Optional. If it is left empty, the start of the note is used as its title."));
    QBoxLayout *nl;
    lay->addWidget(group("Note", &nl), 1);
    // editing buttons: lists, indents, tab spacing, undo
    auto *tools = hrow(nl);
    auto tool = [this, tools](const QString &label, const QString &tiptext, std::function<void()> fn) {
        auto *b = new QPushButton(label);
        b->setFocusPolicy(Qt::NoFocus);
        QObject::connect(b, &QPushButton::clicked, b, [this, fn]() {
            if (editable()) fn();
            t_body->setFocus();
        });
        tip(b, tiptext);
        tools->addWidget(b);
        lock_buttons << b;
        return b;
    };
    tool("• Bullets", "Start or end a bulleted list on the line, or on every line selected (Ctrl+Shift+8). Enter "
                      "starts the next bullet; Enter on an empty bullet ends the list.",
         [this]() { toggle_list(false); });
    tool("1. Numbers", "Start or end a numbered list on the line, or on every line selected (Ctrl+Shift+7). Enter "
                       "starts the next number; Enter on an empty number ends the list.",
         [this]() { toggle_list(true); });
    tool("Indent", "Move the line, or every line selected, one tab to the right (Tab with lines selected, or "
                   "Ctrl+])",
         [this]() { indent_lines(true); });
    tool("Outdent", "Move the line, or every line selected, one tab to the left (Shift+Tab, or Ctrl+[)",
         [this]() { indent_lines(false); });
    tools->addSpacing(12);
    tools->addWidget(new QLabel("Tab spacing"));
    auto *tabs = new QSpinBox;
    tabs->setRange(1, 16);
    tabs->setSuffix(" characters");
    tabs->setFocusPolicy(Qt::ClickFocus);
    QJsonValue tw = load_config().value("notes_tab_width");
    if (tw.isDouble()) tab_width = std::min(16, std::max(1, tw.toInt()));
    tabs->setValue(tab_width);
    tip(tabs, "How far a Tab (and Indent) moves the text, in characters. Also used in the PDF, text and WinLink of "
              "the note. Remembered for next time.");
    QObject::connect(tabs, &QSpinBox::valueChanged, tabs, [this](int n) {
        tab_width = n;
        apply_tab_width();
        QJsonObject cfg = load_config();
        cfg["notes_tab_width"] = n;
        save_config(cfg);
    });
    tools->addWidget(tabs);
    tools->addSpacing(12);
    tool("Undo", "Undo the last change (Ctrl+Z)", [this]() { t_body->undo(); });
    tool("Redo", "Redo what was undone (Ctrl+Y)", [this]() { t_body->redo(); });
    tools->addStretch(1);
    t_body = new QTextEdit;
    t_body->setAcceptRichText(false);
    t_body->setFont(note_font);
    t_body->setLineWrapMode(QTextEdit::WidgetWidth);
    t_body->setMinimumSize(QFontMetrics(note_font).horizontalAdvance('0') * 60, QFontMetrics(note_font).lineSpacing() * 20);
    nl->addWidget(t_body, 1);
    lbl_saved = dimLabel("Not yet saved");
    nl->addWidget(lbl_saved);
    QObject::connect(t_body, &QTextEdit::textChanged, t_body, [this]() {
        if (hanging) return;
        on_change();
        hang_indents();
    });
    apply_tab_width();
    onKey(t_body, Qt::Key_Return, [this]() { return editable() && enter_in_list(); });
    onKey(t_body, Qt::Key_Tab, [this]() {
        QTextCursor c = t_body->textCursor();
        if (!editable() || !c.hasSelection()) return false;
        if (t_body->document()->findBlock(c.selectionStart()) == t_body->document()->findBlock(c.selectionEnd()))
            return false;
        indent_lines(true);
        return true;
    });
    onKey(t_body, Qt::Key_Backtab, [this]() {
        if (editable()) indent_lines(false);
        return true;
    }, Qt::NoModifier, true);
    onKey(t_body, Qt::Key_BracketRight, [this]() { if (editable()) indent_lines(true); return true; }, Qt::ControlModifier);
    onKey(t_body, Qt::Key_BracketLeft, [this]() { if (editable()) indent_lines(false); return true; }, Qt::ControlModifier);
    onKey(t_body, Qt::Key_Asterisk, [this]() { if (editable()) toggle_list(false); return true; },
          Qt::ControlModifier | Qt::ShiftModifier);
    onKey(t_body, Qt::Key_8, [this]() { if (editable()) toggle_list(false); return true; },
          Qt::ControlModifier | Qt::ShiftModifier);
    onKey(t_body, Qt::Key_Ampersand, [this]() { if (editable()) toggle_list(true); return true; },
          Qt::ControlModifier | Qt::ShiftModifier);
    onKey(t_body, Qt::Key_7, [this]() { if (editable()) toggle_list(true); return true; },
          Qt::ControlModifier | Qt::ShiftModifier);

    build_list_frame("Notes", "Search for notes", {"Click a note to recall it; click a column title to sort. Red = locked"});
    title_var.trace([this]() { on_change(); });
}

void NotesPanel::set_family(const QString &family) {
    note_font.setFamily(family);
    t_body->setFont(note_font);
    apply_tab_width();
}

void NotesPanel::apply_tab_width() {
    if (!t_body) return;
    t_body->setTabStopDistance(QFontMetricsF(t_body->font()).horizontalAdvance(' ') * tab_width);
    hang_indents();
}

// Each line's indent (and list mark) is a hanging indent: when the line wraps on the screen, the
// wrapped part starts at the same place as the line's text, not at the left edge.
void NotesPanel::hang_indents() {
    if (!t_body || hanging) return;
    hanging = true;
    QFontMetricsF fm(t_body->font());
    QTextDocument *doc = t_body->document();
    QTextCursor c(doc);
    bool editing = false;
    for (QTextBlock b = doc->begin(); b.isValid(); b = b.next()) {
        QString text = b.text();
        auto m = NOTE_MARK.match(text);
        int n = m.hasMatch() ? m.capturedLength(0) : QRegularExpression("^[ \\t]*").match(text).capturedLength(0);
        double w = n ? fm.horizontalAdvance(expand_tabs(text.left(n), tab_width)) : 0;
        QTextBlockFormat f = b.blockFormat();
        if (qAbs(f.leftMargin() - w) < 0.5 && qAbs(f.textIndent() + w) < 0.5) continue;
        if (!editing) {
            c.joinPreviousEditBlock();   // part of the change just typed, for Undo
            editing = true;
        }
        f.setLeftMargin(w);
        f.setTextIndent(-w);
        c.setPosition(b.position());
        c.setBlockFormat(f);
    }
    if (editing) c.endEditBlock();
    hanging = false;
}

bool NotesPanel::editable() const { return t_body && !t_body->isReadOnly() && !is_locked(); }

QString NotesPanel::out_body() const {
    QStringList lines;
    for (const auto &ln : t_body->toPlainText().split('\n')) lines << expand_tabs(ln, tab_width);
    return rstrip(lines.join('\n'));
}

// the first and last blocks of the selection (or the cursor's line)
static QPair<QTextBlock, QTextBlock> selected_blocks(QTextEdit *e) {
    QTextCursor c = e->textCursor();
    QTextDocument *doc = e->document();
    QTextBlock first = doc->findBlock(c.selectionStart());
    QTextBlock last = doc->findBlock(c.selectionEnd());
    if (c.hasSelection() && last != first && c.selectionEnd() == last.position()) last = last.previous();
    return {first, last};
}

void NotesPanel::toggle_list(bool numbered) {
    auto [first, last] = selected_blocks(t_body);
    QList<QTextBlock> blocks;
    for (QTextBlock b = first; b.isValid(); b = b.next()) {
        blocks << b;
        if (b == last) break;
    }
    bool selection = first != last;
    // all lines already in this kind of list: take the marks off
    bool all = true;
    for (const auto &b : blocks) {
        if (selection && b.text().trimmed().isEmpty()) continue;
        auto m = NOTE_MARK.match(b.text());
        if (!m.hasMatch() || numbered != m.capturedLength(3) > 0) all = false;
    }
    QTextCursor c(t_body->document());
    c.beginEditBlock();
    int n = 0;
    for (const auto &b : blocks) {
        QString text = b.text();
        if (selection && text.trimmed().isEmpty()) continue;
        auto m = NOTE_MARK.match(text);
        int indent = QRegularExpression("^[ \t]*").match(text).capturedLength(0);
        // remove an old mark
        c.setPosition(b.position() + indent);
        if (m.hasMatch()) c.setPosition(b.position() + m.capturedLength(0), QTextCursor::KeepAnchor);
        if (all) {
            c.removeSelectedText();
        } else {
            ++n;
            c.insertText(numbered ? QString("%1. ").arg(n) : QString("• "));
        }
    }
    c.endEditBlock();
}

void NotesPanel::indent_lines(bool in) {
    auto [first, last] = selected_blocks(t_body);
    QTextCursor c(t_body->document());
    c.beginEditBlock();
    for (QTextBlock b = first; b.isValid(); b = b.next()) {
        QString text = b.text();
        c.setPosition(b.position());
        if (in) {
            if (!(first != last && text.trimmed().isEmpty())) c.insertText("\t");
        } else if (text.startsWith('\t')) {
            c.setPosition(b.position() + 1, QTextCursor::KeepAnchor);
            c.removeSelectedText();
        } else {
            int n = 0;
            while (n < tab_width && n < text.size() && text[n] == ' ') ++n;
            c.setPosition(b.position() + n, QTextCursor::KeepAnchor);
            c.removeSelectedText();
        }
        if (b == last) break;
    }
    c.endEditBlock();
}

// Enter in a list: the next bullet or number; Enter on an empty item ends the list
bool NotesPanel::enter_in_list() {
    QTextCursor c = t_body->textCursor();
    if (c.hasSelection()) return false;
    QTextBlock b = c.block();
    auto m = NOTE_MARK.match(b.text());
    if (!m.hasMatch() || c.positionInBlock() < m.capturedLength(0)) return false;
    if (b.text().mid(m.capturedLength(0)).trimmed().isEmpty()) {
        // an empty item inside an indent: move it one step left
        if (!m.captured(1).isEmpty()) {
            indent_lines(false);
            return true;
        }
        // an empty item: end the list (the line is left empty)
        c.setPosition(b.position());
        c.setPosition(b.position() + b.length() - 1, QTextCursor::KeepAnchor);
        c.removeSelectedText();
        t_body->setTextCursor(c);
        return true;
    }
    QString mark = m.captured(2);
    if (m.capturedLength(3)) mark = QString::number(m.captured(3).toInt() + 1) + m.captured(4);
    c.insertText("\n" + m.captured(1) + mark + " ");
    t_body->setTextCursor(c);
    t_body->ensureCursorVisible();
    return true;
}

void NotesPanel::text_size_changed() {
    int size = size_var.get().toInt();
    note_font.setPointSize(size);
    t_body->setFont(note_font);
    QJsonObject cfg = load_config();
    cfg["notes_text_size"] = size;
    save_config(cfg);
}

std::optional<Rec> NotesPanel::db_get(qint64 key) { return app->db->note_get(key); }
void NotesPanel::db_remove(qint64 key) { app->db->note_delete(key); }
void NotesPanel::db_set_locked(qint64 key, bool locked) { app->db->note_set_locked(key, locked); }

QString NotesPanel::body() const { return rstrip(t_body->toPlainText()); }

QPair<QString, QString> NotesPanel::note() const {
    QString title = title_var.get().trimmed();
    QString b = body();
    if (title.isEmpty()) {
        for (const auto &ln : splitlines(b))
            if (!ln.trimmed().isEmpty()) {
                title = ln.trimmed().left(40);
                break;
            }
    }
    return {title, b};
}

void NotesPanel::fill_form(const Rec &rec) {
    set_locked_widgets(false, false);
    loading = true;
    lock_var->set(rec.value("locked"));
    title_var.set(rec.value("title"));
    t_body->setPlainText(rec.value("body"));
    hang_indents();
    QString updated = rec.value("updated");
    lbl_saved->setText(updated.isEmpty() ? "Not yet saved" : "Saved " + stamp_iso(updated));
    loading = false;
    set_locked_widgets(is_locked());
    dirty = false;
    app->updateTitle();
}

bool NotesPanel::is_unsaved() {
    if (dirty) return true;
    return !current_id && (!title_var.get().trimmed().isEmpty() || !body().isEmpty());
}

void NotesPanel::focus_start() {
    e_title->setFocus(Qt::OtherFocusReason);
    e_title->setCursorPosition(e_title->text().size());
}

void NotesPanel::duplicate() {
    auto [title, b] = note();
    duplicate_rec(Rec{{"title", (title + " (copy)").trimmed()}, {"body", b}});
}

bool NotesPanel::save() {
    if (locked_save()) return true;
    auto [title, b] = note();
    if (title.isEmpty() && b.isEmpty()) {
        mb::showwarning("Empty note", "The note is empty.");
        return false;
    }
    current_id = app->db->note_store(title, b, current_id);
    fill_form(*app->db->note_get(*current_id));
    refresh_list(current_id);
    status("Saved note: " + title);
    return true;
}

void NotesPanel::refresh_list(std::optional<qint64> select_id) {
    fill_tree(
        app->db->note_list(search_var.get().trimmed()), "id", select_id,
        [](const Rec &r) { return r.value("locked").trimmed().isEmpty() ? QString() : ROW_RED; },
        [](const Rec &r) {
            return QStringList{r.value("title"), stamp_iso(r.value("updated")), split(r.value("body")).join(" ").left(80)};
        });
}

QString NotesPanel::file_stem(const QString &title) const {
    QString s = safe_name(title.isEmpty() ? QString("Note") : title).left(40).trimmed();
    return s.isEmpty() ? QString("Note") : s;
}

void NotesPanel::export_txt() {
    auto [title, raw] = note();
    QString b = out_body();
    export_text(app, file_stem(title) + ".txt", title + "\n\n" + b + "\n");
}

void NotesPanel::pdf() {
    auto [title, raw] = note();
    QString b = out_body();
    std::optional<Rec> stored;
    if (current_id) stored = app->db->note_get(*current_id);
    Rec rec{{"title", title.toUpper()}, {"body", b}, {"saved", stored ? stamp_iso(stored->value("updated")) : QString()}};
    quint32 crc = Database::crc32((title + QChar(0x1f) + b).toUtf8());
    FormPDF p = build_note_pdf(rec);
    make_pdf(app, p, QString("Note %1-%2.pdf").arg(file_stem(title)).arg(QString::number(crc, 16).toUpper().rightJustified(8, '0')));
}

void NotesPanel::send() {
    mb::showinfo("Send", "Send makes the voice text for the RadioGram and the ICS 213 form. Open one of those tabs to "
                         "use it.");
}

void NotesPanel::show_text() {
    auto [title, raw] = note();
    QString b = out_body();
    QStringList lines;
    if (!title.isEmpty()) lines << title << "";
    for (const auto &para : splitlines(b))
        lines << note_wrap(para, PREVIEW_WIDTH, [](const QString &s) { return double(s.size()); });
    new TextWindow(app, "Note Text", lines.join("\n") + "\n", PREVIEW_WIDTH);
}

void NotesPanel::winlink() {
    auto [title, raw] = note();
    QString b = out_body();
    b.replace(QString("• "), QString("- "));   // plain characters for WinLink
    QStringList lines;
    if (!title.isEmpty()) lines = wl_hang("", title) + QStringList{""};
    for (const auto &para : splitlines(b))
        lines << note_wrap(para, WINLINK_WIDTH, [](const QString &s) { return double(s.size()); });
    new TextWindow(app, "WinLink - Note", lines.join("\n") + "\n");
}

// ================================================================ Service Message tab
static const QMap<QString, QString> SERVICE_HINTS = {
    {"undeliverable", "Reason (e.g. PHONE INCORRECT X NO LISTING)"},
    {"delivered", "Delivered on / at (e.g. 12/2 1420Z; empty: from the DLVD record)"},
    {"relayed", "Net or method (e.g. MEPN or PHONE; empty: from the station log)"}};

ServicePanel::ServicePanel(RadiogramApp *a, QWidget *tab) : app(a) {
    auto *lay = new QVBoxLayout(tab);
    lay->setContentsMargins(6, 6, 6, 6);
    auto *t = new QLabel("Service Message");
    setFontRole(t, "bold");
    t->setFont(roleFont("bold", QFont()));
    lay->addWidget(t);
    lbl_about = new QLabel;
    lay->addSpacing(4);
    lay->addWidget(lbl_about);
    lay->addSpacing(8);
    QBoxLayout *kinds;
    lay->addWidget(group("What to report", &kinds, false, 6));
    for (const auto &[value, label] : SERVICE_KINDS) {
        auto *rb = new QRadioButton(label);
        kind.bind(rb, value, [this]() { kind_changed(); });
        kinds->addWidget(rb);
    }
    QBoxLayout *box;
    lay->addSpacing(8);
    lay->addWidget(group("Details", &box, false, 6));
    lbl_extra = new QLabel;
    box->addWidget(lbl_extra);
    auto *e1 = new QLineEdit;
    extra.bind(e1);
    box->addWidget(e1);
    box->addSpacing(8);
    box->addWidget(new QLabel("Text of the service message (can be changed)"));
    auto *e2 = new QLineEdit;
    text.bind(e2);
    box->addWidget(e2);
    auto *svc_cb = new QCheckBox("Put SVC in front of the number (you add your own number)");
    svc.bind(svc_cb, "1", "0");
    box->addSpacing(6);
    box->addWidget(svc_cb);
    btn = button("Start service message on the RadioGram", [this]() { start(); });
    lay->addSpacing(10);
    lay->addWidget(btn, 0, Qt::AlignRight);
    lay->addSpacing(10);
    lay->addWidget(dimLabel("The service message goes back to the station of origin of the radiogram, with the same "
                            "precedence, from My Station. Undeliverable: ARL SIXTY SEVEN. HXC: ARL FORTY SEVEN "
                            "(delivered on / at). HXD: ARL NINETY FOUR (received from, relayed or delivered to, with "
                            "dates and times, from the station log).",
                            nullptr, 640));
    lay->addStretch(1);
    extra.trace([this]() { fill_text(); });
}

void ServicePanel::kind_changed() {
    extra.set("");
    fill_text();
}

void ServicePanel::fill_text() {
    lbl_extra->setText(SERVICE_HINTS.value(kind.get()));
    if (rec) {
        QString e = extra.get();
        text.set(service_text(kind.get(), *rec, e, e, e));
    }
}

void ServicePanel::refresh() {
    Rec r = app->collect(true);
    bool ok = !r["number"].isEmpty() && !r["station_origin"].isEmpty();
    if (ok) rec = r;
    else rec.reset();
    if (ok) {
        setWrapped(lbl_about, QString("About radiogram %1 to %2, from station of origin %3 %4. Pick another radiogram in "
                                   "the list to service it instead.")
                               .arg(r["number"], r["to_name"].isEmpty() ? "(no name)" : r["to_name"],
                                    r["station_origin"], r["place_origin"]), 640);
        btn->setEnabled(true);
    } else {
        setWrapped(lbl_about, "Pick a radiogram in the RadioGrams list (it needs its number and station of origin).", 640);
        text.set("");
        btn->setEnabled(false);
    }
    fill_text();
}

void ServicePanel::start() {
    if (!rec || !app->confirm_discard("Do you want to save the current radiogram before starting the service "
                                      "message?"))
        return;
    Rec r = *rec;
    Rec my = app->my_station();
    auto [now_date, now_time] = app->now_parts();
    Rec nw = app->blank_record();
    nw["number"] = (svc.getBool() ? "SVC " : "") + app->next_number();
    nw["precedence"] = r["precedence"];
    nw["station_origin"] = my.value("rx_station");
    nw["place_origin"] = place_from_city(my.value("rx_city"));
    nw["time_filed"] = now_time;
    nw["date_filed"] = now_date;
    nw["to_name"] = r["station_origin"];
    nw["to_city"] = r["place_origin"];
    nw["body"] = split(text.get().toUpper()).join(" ");
    QStringList sig;
    for (const auto &x : {my.value("rx_name"), my.value("rx_station")})
        if (!x.isEmpty()) sig << x;
    nw["signature"] = sig.join(" ");
    app->show_tab("arrl");
    app->start_fresh(nw, "Service message for radiogram " + r["number"] +
                             " (not yet saved): check the message number, then Save",
                     true);
    app->focus("number");
}

// ================================================================ ICS 213 Radiogram tab
RadiogramICSPanel::RadiogramICSPanel(RadiogramApp *a, QWidget *tab) : app(a) {
    auto *lay = new QVBoxLayout(tab);
    lay->setContentsMargins(6, 6, 6, 6);
    auto *t0 = new QLabel("ICS 213 as a Radiogram (HXI)");
    setFontRole(t0, "bold");
    t0->setFont(roleFont("bold", QFont()));
    lay->addWidget(t0);
    lbl_about = new QLabel;
    lay->addSpacing(4);
    lay->addWidget(lbl_about);
    lay->addSpacing(8);
    t = readOnlyText(app->mono);
    setFontRole(t, "mono");
    QFontMetrics fm(app->mono);
    t->setMinimumSize(fm.horizontalAdvance('0') * 80 + 30, fm.lineSpacing() * 22 + 12);
    lay->addWidget(t, 1);
    auto *btns = new QHBoxLayout;
    btns->addStretch(1);
    btns->addWidget(button("Copy", [this]() { copy(); }));
    btn_open = button("Open as a new radiogram on the RadioGram", [this]() { open_on_form(); });
    btns->addWidget(btn_open);
    lay->addSpacing(8);
    lay->addLayout(btns);
    lay->addSpacing(8);
    lay->addWidget(dimLabel("One field per line, as sent digitally. By voice say NEXT FIELD after each field; on CW "
                            "send AA between fields. The check counts every group of the text. Station and place of "
                            "origin come from My Station.",
                            nullptr, 640));
}

void RadiogramICSPanel::refresh() {
    ICS213Panel *ics = app->ics;
    ics->update_checks();
    Rec rec = ics->collect(true);
    QString text;
    if (!rec["message"].isEmpty()) {
        auto [r, lines] = ics_radiogram(rec, app->my_station());
        rg = r;
        text = lines.join("\n") + "\n";
        setWrapped(lbl_about, QString("ICS 213 message %1: %2. Pick another message in the ICS 213 list to encode it "
                                   "instead.")
                               .arg(rec["number"].isEmpty() ? "(no number)" : rec["number"],
                                    rec["subject"].isEmpty() ? "(no subject)" : rec["subject"]), 640);
        btn_open->setEnabled(true);
    } else {
        rg.reset();
        setWrapped(lbl_about, "Pick an ICS 213 message in the list (it needs Message text).", 640);
        btn_open->setEnabled(false);
    }
    t->setPlainText(text);
}

void RadiogramICSPanel::copy() {
    QApplication::clipboard()->setText(t->toPlainText());
    app->setStatus("Radiogram text copied");
}

void RadiogramICSPanel::open_on_form() {
    if (!rg || !app->confirm_discard("Do you want to save the radiogram on the RadioGram before it is replaced by "
                                     "this ICS 213 radiogram?"))
        return;
    Rec r = *rg;
    app->show_tab("arrl");
    app->start_fresh(r, "ICS 213 encoded as a radiogram with HXI (not yet saved): check the preamble and address, then "
                        "Save",
                     true);
}
