#include "ui.h"
#include <cmath>
#include "db.h"
#include "pdf.h"
#include <QApplication>
#include <QClipboard>
#include <QCursor>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QKeyEvent>
#include <QMessageBox>
#include <QScreen>
#include <QScrollBar>
#include <QTextBrowser>
#include <QTextCursor>
#include <QTextDocument>
#include <QWheelEvent>
#include <algorithm>

using namespace py;

// ---------------------------------------------------------------- Var
void Var::set(const QString &v) {
    value = v;
    sync();
    if (firing) return;   // (Tk does not call a trace again for a change made inside it)
    firing = true;
    for (size_t i = 0; i < traces.size(); ++i) traces[i]();
    firing = false;
}

void Var::fromWidget(const QString &v) {
    value = v;
    sync();
    if (firing) return;
    firing = true;
    for (size_t i = 0; i < traces.size(); ++i) traces[i]();
    firing = false;
}

void Var::sync() {
    for (auto &e : entries)
        if (e && e->text() != value) e->setText(value);
    for (auto &c : checks)
        if (c.box) {
            QSignalBlocker b(c.box);
            c.box->setChecked(value == c.on);
        }
    for (auto &r : radios)
        if (r.button) {
            QSignalBlocker b(r.button);
            r.button->setChecked(value == r.value);
        }
    for (auto &c : combos)
        if (c && c->currentText() != value) {
            QSignalBlocker b(c);
            if (c->isEditable()) c->setEditText(value);
            else c->setCurrentText(value);
        }
}

void Var::bind(QLineEdit *e) {
    entries << e;
    e->setText(value);
    QObject::connect(e, &QLineEdit::textEdited, e, [this](const QString &t) { fromWidget(t); });
}

void Var::bind(QCheckBox *c, const QString &on, const QString &off, std::function<void()> command) {
    checks << Check{c, on, off};
    c->setChecked(value == on);
    QObject::connect(c, &QCheckBox::clicked, c, [this, on, off, command](bool checked) {
        fromWidget(checked ? on : off);
        if (command) command();
    });
}

void Var::bind(QRadioButton *r, const QString &v, std::function<void()> command) {
    radios << Radio{r, v};
    r->setChecked(value == v);
    QObject::connect(r, &QRadioButton::clicked, r, [this, v, command](bool) {
        fromWidget(v);
        if (command) command();
    });
}

void Var::bind(QComboBox *c) {
    combos << c;
    if (c->isEditable()) {
        c->setEditText(value);
        QObject::connect(c->lineEdit(), &QLineEdit::textEdited, c, [this](const QString &t) { fromWidget(t); });
        QObject::connect(c, &QComboBox::activated, c, [this, c](int i) { fromWidget(c->itemText(i)); });
    } else {
        c->setCurrentText(value);
        QObject::connect(c, &QComboBox::activated, c, [this, c](int i) { fromWidget(c->itemText(i)); });
    }
}

// ---------------------------------------------------------------- Hook
Hook *Hook::of(QObject *w) {
    for (QObject *ch : w->children())
        if (ch->objectName() == "__hook") return static_cast<Hook *>(ch);
    Hook *h = new Hook;
    h->setParent(w);
    h->setObjectName("__hook");
    w->installEventFilter(h);
    return h;
}

bool Hook::eventFilter(QObject *, QEvent *ev) {
    auto run = [](std::vector<std::function<void()>> &fs) {
        auto copy = fs;
        for (auto &f : copy) f();
    };
    switch (ev->type()) {
    case QEvent::FocusOut: run(focusOut); break;
    case QEvent::FocusIn: run(focusIn); break;
    case QEvent::Enter: run(enter); break;
    case QEvent::Leave: run(leave); break;
    case QEvent::MouseButtonPress: run(press); break;
    case QEvent::MouseButtonRelease: run(release); break;
    case QEvent::KeyPress: {
        auto *k = static_cast<QKeyEvent *>(ev);
        auto copy = keys;
        for (auto &f : copy)
            if (f(k)) return true;
        break;
    }
    case QEvent::Wheel:
        if (wheel && wheel(static_cast<QWheelEvent *>(ev))) return true;
        break;
    default: break;
    }
    return false;
}

void onFocusOut(QWidget *w, std::function<void()> f) { Hook::of(w)->focusOut.push_back(std::move(f)); }

void onKey(QWidget *w, int key, std::function<bool()> f, Qt::KeyboardModifiers mods, bool anyMods) {
    Hook::of(w)->keys.push_back([key, f, mods, anyMods](QKeyEvent *k) {
        int kk = k->key();
        if (key == Qt::Key_Return && kk == Qt::Key_Enter) kk = Qt::Key_Return;
        if (kk != key) return false;
        Qt::KeyboardModifiers m = k->modifiers() & ~Qt::KeypadModifier;
        if (!anyMods && m != mods) return false;
        return f();
    });
}

// ---------------------------------------------------------------- tool tips
void tip(QWidget *w, const QString &text, int wraplength) {
    QString esc = text.toHtmlEscaped();
    esc.replace("\n", "<br>");
    QFontMetrics fm(w->font());
    int longest = 0;
    for (const auto &line : text.split('\n')) longest = std::max(longest, fm.horizontalAdvance(line));
    if (longest > wraplength)
        w->setToolTip(QString("<table width=%1><tr><td>%2</td></tr></table>").arg(wraplength).arg(esc));
    else
        w->setToolTip("<span>" + esc + "</span>");
}

// ---------------------------------------------------------------- message boxes
namespace mb {
static QWidget *par(QWidget *p) { return p ? p : QApplication::activeWindow(); }
void showinfo(const QString &title, const QString &text, QWidget *p) { QMessageBox::information(par(p), title, text); }
void showwarning(const QString &title, const QString &text, QWidget *p) { QMessageBox::warning(par(p), title, text); }
void showerror(const QString &title, const QString &text, QWidget *p) { QMessageBox::critical(par(p), title, text); }
bool askyesno(const QString &title, const QString &text, QWidget *p) {
    return QMessageBox::question(par(p), title, text, QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes) ==
           QMessageBox::Yes;
}
int askyesnocancel(const QString &title, const QString &text, QWidget *p) {
    auto r = QMessageBox::question(par(p), title, text, QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel,
                                   QMessageBox::Yes);
    return r == QMessageBox::Yes ? 1 : r == QMessageBox::No ? 0 : -1;
}
} // namespace mb

// ---------------------------------------------------------------- windows
void claim_window(AppBase *app, const QString &key, QWidget *win) {
    QPointer<QWidget> old = app->windows.value(key);
    if (old && old != win) old->close();
    app->windows[key] = win;
}

bool raise_window(AppBase *app, const QString &key) {
    QPointer<QWidget> win = app->windows.value(key);
    if (win && win->isVisible()) {
        win->showNormal();
        win->raise();
        win->activateWindow();
        return true;
    }
    return false;
}

void showWindow(QWidget *w) {
    w->show();
    w->raise();
    w->activateWindow();
}

QDialog *popup(AppBase *app, const QString &key, const QString &title, QVBoxLayout **layout) {
    if (raise_window(app, key)) return nullptr;
    auto *win = new QDialog(app->mainWidget());
    win->setAttribute(Qt::WA_DeleteOnClose);
    win->setWindowTitle(title);
    auto *lay = new QVBoxLayout(win);
    lay->setContentsMargins(10, 10, 10, 10);
    claim_window(app, key, win);
    if (layout) *layout = lay;
    return win;
}

QString wrapText(const QString &text, const QFont &f, int px) {
    QFontMetrics fm(f);
    QStringList out;
    for (const QString &para : text.split('\n')) {
        QStringList words = para.split(' ');
        QString line;
        for (const QString &w : words) {
            QString cand = line.isEmpty() ? w : line + " " + w;
            if (!line.isEmpty() && fm.horizontalAdvance(cand) > px) {
                out << line;
                line = w;
            } else {
                line = cand;
            }
        }
        out << line;
    }
    return out.join('\n');
}

void setWrapped(QLabel *l, const QString &text, int px) {
    l->setProperty("wrapPx", px);
    l->setProperty("rawText", text);
    l->setWordWrap(false);
    l->setText(wrapText(text, l->font(), px));
}

void rewrap(QLabel *l) {
    int px = l->property("wrapPx").toInt();
    if (px > 0) l->setText(wrapText(l->property("rawText").toString(), l->font(), px));
}

QLabel *dimLabel(const QString &text, QWidget *parent, int wrap) {
    auto *l = new QLabel(parent);
    l->setProperty("dim", true);
    l->setStyleSheet("color: #666666;");
    if (wrap) setWrapped(l, text, wrap);
    else l->setText(text);
    return l;
}

QLabel *boldLabel(const QString &text, QWidget *parent) {
    auto *l = new QLabel(text, parent);
    QFont f = l->font();
    f.setBold(true);
    l->setFont(f);
    return l;
}

int charsWidth(const QFont &f, int chars) { return QFontMetrics(f).horizontalAdvance('0') * chars + 12; }
void setCharsWidth(QLineEdit *e, int chars) { e->setFixedWidth(charsWidth(e->font(), chars)); }

QLineEdit *labeled_entry(QBoxLayout *row, const QString &label, Var *var, int width_chars, QLabel **title_out) {
    auto *f = new QWidget;
    auto *v = new QVBoxLayout(f);
    v->setContentsMargins(4, 2, 4, 2);
    v->setSpacing(1);
    auto *title = new QLabel(label);
    auto *e = new QLineEdit;
    setCharsWidth(e, width_chars);
    var->bind(e);
    v->addWidget(title);
    v->addWidget(e);
    row->addWidget(f, 0, Qt::AlignBottom);
    if (title_out) *title_out = title;
    return e;
}

void place_cursor(QLineEdit *widget, int pos, const QString &text) {
    QPointer<QLineEdit> w = widget;
    QTimer::singleShot(0, widget, [w, pos, text]() {
        if (w && w->text() == text) w->setCursorPosition(pos);
    });
}

bool recase_entry(Var *var, QLineEdit *widget, const QString &mode, bool hold) {
    QString val = var->get();
    int pos = widget ? std::min<int>(widget->cursorPosition(), val.size()) : val.size();
    auto r = spell_at_cursor(val, val.left(pos), mode, hold);
    if (r.text == val) return false;
    var->set(r.text);
    if (widget) place_cursor(widget, r.pos, r.text);
    return true;
}

void arrl_box_rules(Var *var, QLineEdit *widget, const QString &key) {
    auto held = std::make_shared<QString>(var->get());
    var->trace([var, widget, key, held]() {
        recase_entry(var, widget, arrl_mode(key));
        QString val = var->get();
        if ((key == "precedence" && !precedence_typing_ok(val)) ||
            (key == "hx_code" && !val.isEmpty() && !hx_box_typing_ok(val))) {
            var->set(*held);
            widget->setCursorPosition(widget->text().size());
            return;
        }
        *held = val;
    });
    auto left = [var, key]() {
        QString tidy = arrl_tidy(key, var->get());
        if (tidy != var->get()) var->set(tidy);
    };
    onFocusOut(widget, left);
    if (key == "hx_code") onKey(widget, Qt::Key_Return, [left]() { left(); return false; });
}

void year_box(QLineEdit *box, Var *date, Var *year, std::function<bool()> loading, bool ics, const QString &help) {
    QPointer<QLineEdit> b(box);
    auto update_tip = [b, date, year, help]() {
        if (!b) return;
        QDate d = date_with_year(date->get(), year->get());
        QString full = d.isValid() ? d.toString("dddd, MMMM d, yyyy") : QString();
        QString t = full;
        if (!help.isEmpty()) t += (t.isEmpty() ? "" : "\n\n") + help;
        if (help.isEmpty()) b->setToolTip(full);   // plain text: one line
        else tip(b, t);
    };
    auto last = std::make_shared<QString>(month_day_key(date->get()));
    date->trace([b, date, year, loading, ics, last, update_tip]() {
        QString raw = date->get();
        QString md = month_day_key(raw);
        if (raw.trimmed().isEmpty()) {
            if (!loading()) year->set(QString());
        } else if (int y = year_in(raw)) {
            year->set(QString::number(y));
        } else if (!loading() && (md != *last || year->get().isEmpty())) {
            year->set(QString::number(QDate::currentDate().year()));
        }
        *last = md;
        if (ics && b && !b->hasFocus() && year_in(raw)) {
            QString shown = ics_md(raw);
            if (shown != raw) date->set(shown);
        }
        update_tip();
    });
    year->trace(update_tip);
    update_tip();
}

// ---------------------------------------------------------------- HoverPanel
HoverPanel::HoverPanel(QWidget *w, std::function<Content()> gc, int delay)
    : QObject(w), widget(w), get_content(std::move(gc)) {
    timer.setSingleShot(true);
    timer.setInterval(delay);
    QObject::connect(&timer, &QTimer::timeout, this, [this]() { open(); });
    watcher.setInterval(200);
    QObject::connect(&watcher, &QTimer::timeout, this, [this]() { watch(); });
    w->installEventFilter(this);
}

bool HoverPanel::eventFilter(QObject *, QEvent *ev) {
    if (ev->type() == QEvent::Enter) timer.start();
    else if (ev->type() == QEvent::Leave) timer.stop();
    else if (ev->type() == QEvent::MouseButtonPress) close();
    return false;
}

QString two_column_html(const HoverPanel::Content &c, const QFont &font) {
    QFont bold = font;
    bold.setBold(true);
    int col = QFontMetrics(bold).horizontalAdvance("00  SEVENTY THREE") + 28;
    QString h = "<table cellspacing=0 cellpadding=2>";
    h += QString("<tr><td width=%1 valign=top><b>%2</b></td><td valign=top><b>%3</b></td></tr>")
             .arg(col).arg(c.heads.first.toHtmlEscaped(), c.heads.second.toHtmlEscaped());
    for (const auto &r : c.rows)
        h += QString("<tr><td valign=top><b>%1</b></td><td valign=top>%2</td></tr>")
                 .arg(r.first.toHtmlEscaped(), r.second.toHtmlEscaped());
    return h + "</table>";
}

void HoverPanel::open() {
    if (win) return;
    Content c = get_content();
    auto *w = new QWidget(nullptr, Qt::ToolTip | Qt::FramelessWindowHint);
    w->setAttribute(Qt::WA_DeleteOnClose);
    w->setAttribute(Qt::WA_ShowWithoutActivating);
    w->setStyleSheet("QWidget#hp { background: #ffffe1; border: 1px solid black; } QLabel, QTextBrowser { background: #ffffe1; color: #000000; border: none; }");
    w->setObjectName("hp");
    auto *lay = new QVBoxLayout(w);
    lay->setContentsMargins(6, 4, 6, 6);
    auto *t = new QLabel(c.title);
    QFont tf = t->font();
    tf.setBold(true);
    tf.setPointSize(10);
    t->setFont(tf);
    lay->addWidget(t);
    auto *body = new QTextBrowser;
    body->setHtml(two_column_html(c, body->font()));
    QFontMetrics fm(body->font());
    body->setFixedSize(fm.horizontalAdvance('0') * 100, fm.lineSpacing() * 24);
    lay->addWidget(body);
    w->adjustSize();
    QPoint p = widget->mapToGlobal(QPoint(0, widget->height() + 4));
    QRect scr = (widget->screen() ? widget->screen()->availableGeometry() : QRect(0, 0, 1920, 1080));
    int x = std::max(scr.left(), std::min(p.x(), scr.right() - w->width() - 10));
    int y = p.y();
    if (y + w->height() > scr.bottom() - 40) y = std::max(scr.top(), widget->mapToGlobal(QPoint(0, 0)).y() - w->height() - 4);
    w->move(x, y);
    w->show();
    win = w;
    watcher.start();
}

void HoverPanel::watch() {
    if (!win) {
        watcher.stop();
        return;
    }
    QPoint pt = QCursor::pos();
    QRect a(widget->mapToGlobal(QPoint(0, 0)), widget->size());
    QRect b = win->frameGeometry();
    if (!a.adjusted(0, 0, 1, 1).contains(pt) && !b.adjusted(0, 0, 1, 1).contains(pt)) close();
}

void HoverPanel::close() {
    timer.stop();
    watcher.stop();
    if (win) win->close();
    win = nullptr;
}

// ---------------------------------------------------------------- WordGrid
WordGrid::WordGrid(QWidget *parent, std::function<void()> oc, const QFont &f, std::function<void()> ol,
                   std::function<void()> oe, std::function<void()> ox, const QString &k)
    : QWidget(parent), on_change(std::move(oc)), on_limit(std::move(ol)), on_enter(std::move(oe)),
      on_exit(std::move(ox)), keep(k), font(f) {
    auto *lay = new QHBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    scroll = new QScrollArea(this);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setWidgetResizable(false);
    inner = new QWidget;
    grid = new QGridLayout(inner);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setHorizontalSpacing(4);
    grid->setVerticalSpacing(4);
    grid->setSizeConstraint(QLayout::SetFixedSize);
    scroll->setWidget(inner);
    lay->addWidget(scroll);
    lay->addStretch(1);
    resize_rows(MIN_ROWS);
    setCellFont(font);
}

void WordGrid::setCellFont(const QFont &f) {
    font = f;
    const QList<QLineEdit *> cells = entries; // a font change can add rows while we go
    for (auto *e : cells) {
        e->setFont(f);
        e->setFixedWidth(charsWidth(f, CELL_CHARS));
    }
    inner->adjustSize();
    int h = entries.isEmpty() ? 24 : entries[0]->sizeHint().height();
    row_h = h + 4;
    scroll->setFixedSize(inner->sizeHint().width() + scroll->verticalScrollBar()->sizeHint().width() + 2,
                         int(std::round(row_h * MIN_ROWS * height_scale)));
    scroll->verticalScrollBar()->setSingleStep(row_h);
}

void WordGrid::setHeightScale(double scale) {
    height_scale = scale;
    scroll->setFixedHeight(int(std::round(row_h * MIN_ROWS * height_scale)));
}

QStringList WordGrid::get_words() const {
    QStringList out;
    for (const auto &v : vars) {
        QString s = v->get().trimmed();
        if (!s.isEmpty()) out << s;
    }
    return out;
}

QStringList text_words(const WordGrid *grid) { return text_words_of(grid->get_words()); }

void WordGrid::set_locked(bool l) {
    locked = l;
    for (auto *e : entries) e->setReadOnly(l);
}

void WordGrid::set_words(const QStringList &words) {
    busy = true;
    load(words);
    busy = false;
    scroll->verticalScrollBar()->setValue(0);
}

int WordGrid::needed(int last_filled) const {
    if (last_filled < 0) return MIN_ROWS;
    if (limited) return std::max(MIN_ROWS, last_filled / COLS + 1);
    return std::max(MIN_ROWS, last_filled / COLS + 2);
}

void WordGrid::set_limit(bool l) {
    if (l == limited) return;
    limited = l;
    if (l) {
        int last = -1;
        for (int j = 0; j < int(vars.size()); ++j) if (!vars[j]->get().trimmed().isEmpty()) last = j;
        int n = needed(last);
        if (n < entries.size() / COLS) resize_rows(n);
    } else {
        ensure_rows();
    }
}

static std::vector<std::unique_ptr<Var>> g_retired;   // removed blocks' variables (freed later)

void WordGrid::resize_rows(int rows) {
    int have = entries.size() / COLS;
    for (int r = have; r < rows; ++r)
        for (int c = 0; c < COLS; ++c) make_cell(r, c);
    bool removed = false;
    while (entries.size() > rows * COLS) {
        QLineEdit *e = entries.takeLast();
        grid->removeWidget(e);
        e->hide();
        e->deleteLater();
        g_retired.push_back(std::move(vars.back()));
        vars.pop_back();
        removed = true;
    }
    if (removed) QTimer::singleShot(0, []() { g_retired.clear(); });
    inner->adjustSize();
}

void WordGrid::make_cell(int r, int c) {
    int idx = r * COLS + c;
    auto var = std::make_unique<Var>();
    auto *e = new QLineEdit(inner);
    e->setAlignment(Qt::AlignCenter);
    e->setFont(font);
    e->setFixedWidth(charsWidth(font, CELL_CHARS));
    e->setReadOnly(locked);
    grid->addWidget(e, r, c);
    e->show();
    Var *vp = var.get();
    vp->bind(e);
    vp->trace([this, idx]() { cell_changed(idx); });
    vars.push_back(std::move(var));
    entries << e;
    Hook *h = Hook::of(e);
    h->focusOut.push_back([this]() { exited(); });
    h->keys.push_back([this, idx](QKeyEvent *k) {
        Qt::KeyboardModifiers m = k->modifiers() & ~Qt::KeypadModifier;
        switch (k->key()) {
        case Qt::Key_Space: return advance(idx);
        case Qt::Key_Return: case Qt::Key_Enter: return enter(idx);
        case Qt::Key_Tab: return (m == Qt::NoModifier) ? tab(idx, 1) : (m == Qt::ShiftModifier ? tab(idx, -1) : false);
        case Qt::Key_Backtab: return tab(idx, -1);
        case Qt::Key_Right: return m == Qt::NoModifier ? right(idx) : false;
        case Qt::Key_Left: return m == Qt::NoModifier ? left(idx) : false;
        case Qt::Key_Up: return jump(idx - COLS);
        case Qt::Key_Down: return jump(idx + COLS);
        case Qt::Key_Backspace: return backspace(idx);
        default: return false;
        }
    });
    h->wheel = [this](QWheelEvent *ev) {
        if (inner->height() <= scroll->viewport()->height()) return true;
        bool up = ev->angleDelta().y() > 0;
        auto *sb = scroll->verticalScrollBar();
        sb->setValue(sb->value() + (up ? -row_h : row_h));
        return true;
    };
}

void WordGrid::load(QStringList seq) {
    while (!seq.isEmpty() && seq.last().trimmed().isEmpty()) seq.removeLast();
    resize_rows(needed(seq.size() - 1));
    for (int j = 0; j < int(vars.size()); ++j) vars[j]->set(j < seq.size() ? seq[j] : QString());
}

void WordGrid::cell_changed(int i) {
    if (busy || i >= int(vars.size())) return;
    QString v = vars[i]->get();
    bool typed = !hasSpace(v);
    Spelled sp = spell_punct(upper_keep(v), "text", context(i), false, keep);
    QString up = sp.text;
    int end = sp.end;
    bool subst = sp.subst;
    bool tooLong = false;
    for (const auto &w : split(up)) if (w.size() > MAX_WORD_CHARS) tooLong = true;
    if (tooLong) up = subf("\\S+", up, [](const QRegularExpressionMatch &m) { return m.captured().left(MAX_WORD_CHARS); });
    QStringList words = split(up);
    int focus_to = -1;
    if (typed && subst && end >= 0) focus_to = i + split(up.left(end)).size();
    if (words.size() == 1 && up == up.trimmed()) {
        if (up != v) {
            int pos = end >= 0 ? up.size() : std::min<int>(entries[i]->cursorPosition(), up.size());
            busy = true;
            vars[i]->set(up);
            busy = false;
            place_cursor(entries[i], pos, up);
        }
    } else if (!v.isEmpty()) {
        busy = true;
        if (words.isEmpty()) {
            vars[i]->set("");
        } else {
            QStringList current;
            for (const auto &x : vars) current << x->get();
            QStringList seq = current.mid(0, i) + words + current.mid(i + 1);
            if (limited && seq.size() > entries.size()) {
                seq = seq.mid(0, entries.size());
                if (on_limit) on_limit();
            }
            load(seq);
        }
        busy = false;
        if (!words.isEmpty() && focus_to < 0) focus_to = i + words.size() - (up != rstrip(up) ? 0 : 1);
    }
    ensure_rows();
    if (focus_to >= 0) {
        if (focus_to >= entries.size() && limited && on_limit) on_limit();
        focus_cell(std::min<int>(focus_to, entries.size() - 1));
    }
    on_change();
}

void WordGrid::ensure_rows() {
    int last = -1;
    for (int j = 0; j < int(vars.size()); ++j) if (!vars[j]->get().trimmed().isEmpty()) last = j;
    int n = std::min(needed(last), MAX_ROWS);
    if (n > entries.size() / COLS) resize_rows(n);
}

void WordGrid::focus_cell(int i, int pos) {
    if (i < 0 || i >= entries.size()) return;
    QLineEdit *e = entries[i];
    e->setFocus(Qt::OtherFocusReason);
    e->setCursorPosition(pos < 0 ? e->text().size() : pos);
    e->deselect();
    see(i);
}

void WordGrid::see(int i) {
    inner->adjustSize();
    scroll->ensureWidgetVisible(entries[i], 0, 2);
}

QString WordGrid::context(int i) const {
    QStringList l;
    for (int j = 0; j < i && j < int(vars.size()); ++j) if (!vars[j]->get().trimmed().isEmpty()) l << vars[j]->get();
    return l.join(' ');
}

int WordGrid::settle(int i) {
    if (i < 0 || i >= int(vars.size())) return 0;
    QString v = vars[i]->get();
    if (v.size() > 1 && v.endsWith('.') && v[v.size() - 2].isDigit()) {
        QString word = spell_punct(v, "text", context(i), true, keep).text;
        vars[i]->set(word + " ");
        return 1;
    }
    QStringList before = split(context(i));
    if (!before.isEmpty() && before.last() == "ARL" && isdigit(v) && v.toInt() >= 1 && v.toInt() <= 99) {
        QString words = number_words(v.toInt());
        vars[i]->set(words + (words.contains(' ') ? " " : ""));
        return words.count(' ');
    }
    return phone_fix(i);
}

int WordGrid::phone_fix(int i) {
    QStringList cells;
    for (const auto &x : vars) cells << x->get().trimmed();
    auto m = fullmatch("(\\d{3})R(\\d{3})R(\\d{4})", i < cells.size() ? cells[i] : QString());
    if (m.hasMatch()) {
        busy = true;
        load(cells.mid(0, i) + QStringList{m.captured(1), m.captured(2), m.captured(3)} + cells.mid(i + 1));
        busy = false;
        on_change();
        return 2;
    }
    static const QList<QStringList> patterns = {{"3", "DASH", "3", "DASH", "4"},
                                                {"OPENPAREN", "3", "CLOSEPAREN", "3", "DASH", "4"},
                                                {"3", "DASH", "4"}};
    for (const auto &pat : patterns) {
        int start = i - pat.size() + 1;
        if (start < 0) continue;
        QStringList seg = cells.mid(start, i + 1 - start);
        bool ok = true;
        for (int k = 0; k < std::min(pat.size(), seg.size()); ++k) {
            const QString &p = pat[k], &c = seg[k];
            if (!((isdigit(p) && isdigit(c) && c.size() == p.toInt()) || c == p)) { ok = false; break; }
        }
        if (ok) {
            QStringList digits;
            for (const auto &c : seg) if (isdigit(c)) digits << c;
            busy = true;
            load(cells.mid(0, start) + digits + cells.mid(i + 1));
            busy = false;
            on_change();
            return digits.size() - seg.size();
        }
    }
    return 0;
}

void WordGrid::settle_all() {
    int i = 0;
    while (i < int(vars.size())) i = std::max(0, i + 1 + settle(i));
}

bool WordGrid::advance(int i) {
    if (!vars[i]->get().trimmed().isEmpty()) {
        int extra = settle(i);
        ensure_rows();
        if (i + 1 + extra >= entries.size() && limited && on_limit) on_limit();
        focus_cell(i + 1 + extra);
    }
    return true;
}

void WordGrid::exited() {
    if (on_exit && !busy) on_exit();
}

bool WordGrid::enter(int i) {
    if (on_enter) {
        settle(i);
        on_enter();
        return true;
    }
    return advance(i);
}

bool WordGrid::tab(int i, int step) {
    int j = i + step + (step > 0 ? settle(i) : 0);
    if (j >= 0 && j < entries.size()) {
        focus_cell(j);
        return true;
    }
    return false;
}

bool WordGrid::right(int i) {
    if (entries[i]->cursorPosition() >= vars[i]->get().size() && i + 1 < entries.size()) {
        focus_cell(i + 1 + settle(i), 0);
        return true;
    }
    return false;
}

bool WordGrid::left(int i) {
    if (entries[i]->cursorPosition() == 0 && i > 0) {
        focus_cell(i - 1, -1);
        return true;
    }
    return false;
}

bool WordGrid::jump(int j) {
    if (j >= 0 && j < entries.size()) focus_cell(j);
    return true;
}

bool WordGrid::backspace(int i) {
    if (vars[i]->get().isEmpty() && i > 0) {
        focus_cell(i - 1, -1);
        return true;
    }
    return false;
}

// ---------------------------------------------------------------- CheckLink
void CheckLink::update() {
    QStringList words = text_words(grid);
    bool has_arl = false;
    for (const auto &w : grid->get_words()) if (w.toUpper() == "ARL") has_arl = true;
    if (has_arl && !arl->getBool()) {
        arl->setBool(true);
        arl_auto = true;
    } else if (!has_arl) {
        if (arl_auto && arl->getBool()) arl->setBool(false);
        arl_auto = false;
    }
    if (count_label) count_label->setText(QString("Words: %1").arg(words.size()));
    if (auto_->getBool()) {
        int n = words.size();
        QString computed = n ? (arl->getBool() ? QString("ARL %1").arg(n) : QString::number(n)) : QString();
        if (check->get() != computed) check->set(computed);
    }
}

// ---------------------------------------------------------------- text windows
TextWindow::TextWindow(AppBase *a, const QString &title, const QString &t, int limit, const QString &note)
    : QDialog(a->mainWidget()), app(a) {
    setAttribute(Qt::WA_DeleteOnClose);
    claim_window(app, title, this);
    setWindowTitle(title);
    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(8, 8, 8, 8);
    auto *bar = new QHBoxLayout;
    auto *copyb = new QPushButton("Copy");
    auto *closeb = new QPushButton("Close");
    copyb->setAutoDefault(false);
    closeb->setAutoDefault(false);
    info = dimLabel("");
    bar->addWidget(copyb);
    bar->addSpacing(6);
    bar->addWidget(closeb);
    bar->addSpacing(8);
    bar->addWidget(info);
    bar->addStretch(1);
    lay->addLayout(bar);
    connect(copyb, &QPushButton::clicked, this, [this]() { copy(); });
    connect(closeb, &QPushButton::clicked, this, &QWidget::close);
    if (!note.isEmpty()) {
        auto *box = new QPlainTextEdit;
        box->setPlainText(note);
        box->setReadOnly(true);
        box->setFrameShape(QFrame::NoFrame);
        box->setFont(app->bold);
        box->setStyleSheet("background: transparent;");
        box->setFixedHeight(QFontMetrics(app->bold).lineSpacing() * (note.count('\n') + 1) + 12);
        lay->addWidget(box);
    }
    text = new QPlainTextEdit;
    text->setFont(app->outFont());
    text->setLineWrapMode(QPlainTextEdit::NoWrap);
    text->setPlainText(t);
    QFontMetrics fm(app->outFont());
    text->setMinimumSize(fm.horizontalAdvance('0') * (limit + 2) + 30, fm.lineSpacing() * 26 + 12);
    lay->addWidget(text, 1);
    int longest = 0;
    for (const auto &l : splitlines(t)) longest = std::max<int>(longest, l.size());
    info->setText(QString("Longest line: %1 characters (limit %2)").arg(longest).arg(limit));
    text->setFocus();
    showWindow(this);
}

void TextWindow::copy() {
    QApplication::clipboard()->setText(text->toPlainText());
    info->setText("Copied to the clipboard");
    app->setStatus("Text copied to the clipboard");
}

VoiceWindow::VoiceWindow(AppBase *a, const Rec &r, Build b, const QString &title)
    : QDialog(a->mainWidget()), app(a), rec(r), build(b ? b : Build([](const Rec &x, const QString &e) {
                                                     return voice_radiogram_text(x, e);
                                                 })) {
    setAttribute(Qt::WA_DeleteOnClose);
    claim_window(app, title, this);
    setWindowTitle(title);
    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(8, 8, 8, 8);
    auto *bar = new QHBoxLayout;
    auto *copyb = new QPushButton("Copy");
    auto *closeb = new QPushButton("Close");
    copyb->setAutoDefault(false);
    closeb->setAutoDefault(false);
    bar->addWidget(copyb);
    bar->addSpacing(6);
    bar->addWidget(closeb);
    bar->addSpacing(14);
    bar->addWidget(new QLabel("Ending:"));
    ending = VOICE_ENDINGS[0].first;
    for (const auto &e : VOICE_ENDINGS) {
        auto *rb = new QRadioButton(e.second);
        rb->setChecked(e.first == ending);
        QString value = e.first;
        connect(rb, &QRadioButton::clicked, this, [this, value]() { ending = value; refresh(); });
        bar->addWidget(rb);
    }
    bar->addStretch(1);
    lay->addLayout(bar);
    connect(copyb, &QPushButton::clicked, this, [this]() { copy(); });
    connect(closeb, &QPushButton::clicked, this, &QWidget::close);
    lay->addWidget(dimLabel("Read each line in order. Lines in [ ] are reminders, not spoken. Proper names, unusual "
                            "words and sound-alikes in the text should also be followed by I SPELL.",
                            nullptr, 640));
    text = new QTextEdit;
    text->setFont(app->outFont());
    text->setReadOnly(true);
    text->setLineWrapMode(QTextEdit::WidgetWidth);
    lay->addWidget(text, 1);
    refresh();
    text->setFocus();
    showWindow(this);
}

void VoiceWindow::refresh() {
    QStringList lines = splitlines(build(rec, ending));
    QString html;
    for (const auto &line : lines) {
        QString esc = line.toHtmlEscaped();
        if (line.startsWith("[")) html += "<span style='color:#888888'>" + esc + "</span><br>";
        else html += esc + "<br>";
    }
    text->setHtml("<div style='white-space:pre-wrap'>" + html + "</div>");
    QFontMetrics fm(app->mono);
    QRect scr = screen() ? screen()->availableGeometry() : QRect(0, 0, 1600, 1000);
    int char_w = std::max(1, fm.horizontalAdvance('0')), line_h = std::max(1, fm.lineSpacing());
    int most_w = std::max(40, (scr.width() - 80) / char_w), most_h = std::max(10, (scr.height() - 220) / line_h);
    int longest = 0;
    for (const auto &l : lines) longest = std::max<int>(longest, l.size());
    int wc = std::min(std::max(80, longest + 2), most_w), hc = std::min(std::max(20, int(lines.size()) + 1), most_h);
    text->setMinimumSize(wc * char_w + 30, hc * line_h + 12);
    adjustSize();
    text->setMinimumSize(200, 100);
}

void VoiceWindow::copy() {
    QApplication::clipboard()->setText(text->toPlainText());
    app->setStatus("Voice text copied to the clipboard");
}

void export_text(AppBase *app, const QString &initialfile, const QString &text) {
    QString path = QFileDialog::getSaveFileName(app->mainWidget(), "Save As", initialfile,
                                                "Text files (*.txt);;All files (*.*)");
    if (path.isEmpty()) return;
    if (QFileInfo(path).suffix().isEmpty()) path += ".txt";
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        mb::showerror("Export", "Could not write the file:\n" + f.errorString());
        return;
    }
    f.write(text.toUtf8());
    app->setStatus("Exported to " + QDir::toNativeSeparators(path));
}

void make_pdf(AppBase *app, SimplePDF &pdf, const QString &name) {
    QString err;
    auto [path, opened] = create_form_pdf(pdf, app->database()->path, name, &err);
    if (path.isEmpty()) {
        mb::showerror("PDF", "The PDF could not be made:\n" + err);
        return;
    }
    app->setStatus("PDF saved to " + path);
    if (!opened) mb::showinfo("PDF", "The PDF was saved, but could not be opened automatically:\n" + path);
}
