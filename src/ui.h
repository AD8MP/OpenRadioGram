// GUI building blocks shared by the forms: Tk-style variables bound to Qt widgets, event
// hooks, tool tips, pop-up windows, the word-block grid. (Qt without moc: callbacks are
// std::function and lambdas.)
#pragma once
#include "core.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QFont>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMap>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollArea>
#include <QTextEdit>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>
#include <functional>
#include <memory>
#include <vector>

class Database;
class SimplePDF;

// ---- a Tk StringVar: a value with "write" traces, kept in step with the widgets bound to it
class Var {
public:
    explicit Var(const QString &v = QString()) : value(v) {}
    QString get() const { return value; }
    void set(const QString &v);                 // fires the traces (not from inside one)
    void trace(std::function<void()> f) { traces.push_back(std::move(f)); }
    void bind(QLineEdit *e);
    void bind(QCheckBox *c, const QString &on = "X", const QString &off = "",
              std::function<void()> command = nullptr);
    void bind(QRadioButton *r, const QString &value, std::function<void()> command = nullptr);
    void bind(QComboBox *c);
    bool getBool() const { return !value.isEmpty() && value != "0"; }
    void setBool(bool b) { set(b ? "1" : "0"); }
private:
    void fromWidget(const QString &v);
    void sync();
    QString value;
    std::vector<std::function<void()>> traces;
    QList<QPointer<QLineEdit>> entries;
    struct Check { QPointer<QCheckBox> box; QString on, off; };
    QList<Check> checks;
    struct Radio { QPointer<QRadioButton> button; QString value; };
    QList<Radio> radios;
    QList<QPointer<QComboBox>> combos;
    bool firing = false;
};

// ---- event bindings (Tk's widget.bind), run before the widget's own handling
class Hook : public QObject {
public:
    using KeyFn = std::function<bool(QKeyEvent *)>;   // true = "break" (the key is used up)
    std::vector<std::function<void()>> focusOut, focusIn, enter, leave, press, release;
    std::vector<KeyFn> keys;
    std::function<bool(QWheelEvent *)> wheel;
    static Hook *of(QObject *w);
protected:
    bool eventFilter(QObject *obj, QEvent *ev) override;
};
void onFocusOut(QWidget *w, std::function<void()> f);
void onKey(QWidget *w, int key, std::function<bool()> f, Qt::KeyboardModifiers mods = Qt::NoModifier,
           bool anyMods = false);

// ---- tool tips (the yellow pop-up with the help text)
void tip(QWidget *w, const QString &text, int wraplength = 480);

// ---- message boxes (tkinter.messagebox)
namespace mb {
void showinfo(const QString &title, const QString &text, QWidget *parent = nullptr);
void showwarning(const QString &title, const QString &text, QWidget *parent = nullptr);
void showerror(const QString &title, const QString &text, QWidget *parent = nullptr);
bool askyesno(const QString &title, const QString &text, QWidget *parent = nullptr);
// 1 yes, 0 no, -1 cancel
int askyesnocancel(const QString &title, const QString &text, QWidget *parent = nullptr);
}

// ---- what the forms need from the main window
class AppBase {
public:
    virtual ~AppBase() = default;
    virtual void setStatus(const QString &text) = 0;
    virtual Database *database() = 0;
    virtual QWidget *mainWidget() = 0;
    virtual void updateTitle() = 0;
    virtual void refreshToolTab() = 0;
    virtual Rec myStation() = 0;
    virtual QPair<QDateTime, QString> nowTime() = 0;          // (time, Z / L / zone letters)
    virtual bool okToReplace(const QString &what, const QString &old, const QString &now) = 0;
    QFont mono, bold;
    QFont out_font; // Text, WinLink and Send windows: the open tab's Fields font (else mono)
    QFont outFont() const { return out_font.family().isEmpty() ? mono : out_font; }
    QMap<QString, QPointer<QWidget>> windows;               // open pop-ups by kind
};

// Keep one pop-up of each kind: an older one with the same key is closed.
void claim_window(AppBase *app, const QString &key, QWidget *win);
bool raise_window(AppBase *app, const QString &key);

QLabel *dimLabel(const QString &text, QWidget *parent = nullptr, int wrap = 0);
// Tk's wraplength: the text broken into lines at most px wide (exact sizes for the layouts);
// kept with the label so it is wrapped again when the font changes
void setWrapped(QLabel *l, const QString &text, int px);
void rewrap(QLabel *l);
QString wrapText(const QString &text, const QFont &f, int px);
QLabel *boldLabel(const QString &text, QWidget *parent = nullptr);
// a small title over an entry box, added to a horizontal layout
QLineEdit *labeled_entry(QBoxLayout *row, const QString &label, Var *var, int width_chars,
                         QLabel **title_out = nullptr);
int charsWidth(const QFont &f, int chars);
void setCharsWidth(QLineEdit *e, int chars);

// capitalise / spell out what was typed in an entry box (see spell_punct)
bool recase_entry(Var *var, QLineEdit *widget, const QString &mode = "at", bool hold = true);
void place_cursor(QLineEdit *widget, int pos, const QString &text);
void arrl_box_rules(Var *var, QLineEdit *widget, const QString &key);
// A date box that shows the month and day only. year keeps the year: the one typed with the date,
// else this year whenever a different day is put in. Hovering over the box shows the whole date.
// ics: the date is mm/dd (a year typed or set is taken off the box once it is not being typed in).
void year_box(QLineEdit *box, Var *date, Var *year, std::function<bool()> loading, bool ics = false,
              const QString &help = QString());

// ---- pop-up with two columns (ARL texts, HX codes) shown while the mouse rests on a widget
class HoverPanel : public QObject {
public:
    struct Content { QString title; QPair<QString, QString> heads; QList<QPair<QString, QString>> rows; };
    HoverPanel(QWidget *widget, std::function<Content()> get_content, int delay = 350);
protected:
    bool eventFilter(QObject *obj, QEvent *ev) override;
private:
    void open();
    void watch();
    void close();
    QWidget *widget;
    std::function<Content()> get_content;
    QPointer<QWidget> win;
    QTimer timer, watcher;
};
QString two_column_html(const HoverPanel::Content &c, const QFont &font);

// ---- the message text as a grid of word blocks, five across
class WordGrid : public QWidget {
public:
    static constexpr int COLS = 5, MIN_ROWS = 5, MAX_ROWS = 40, CELL_CHARS = 20, MAX_WORD_CHARS = 20;
    WordGrid(QWidget *parent, std::function<void()> on_change, const QFont &font,
             std::function<void()> on_limit = nullptr, std::function<void()> on_enter = nullptr,
             std::function<void()> on_exit = nullptr, const QString &keep = QString());
    QStringList get_words() const;
    int count() const { return get_words().size(); }
    void set_locked(bool locked);
    void set_words(const QStringList &words);
    void set_limit(bool limited);
    void focus_cell(int i, int pos = -1);
    void settle_all();
    void setCellFont(const QFont &f);
    // Makes the visible block area taller (1.07 = 7% taller); rows stay the same size.
    void setHeightScale(double scale);
    bool limited = true;
    bool locked = false;
private:
    double height_scale = 1.0;
    int needed(int last_filled) const;
    void resize_rows(int rows);
    void make_cell(int r, int c);
    void load(QStringList seq);
    void cell_changed(int i);
    void ensure_rows();
    void see(int i);
    QString context(int i) const;
    int settle(int i);
    int phone_fix(int i);
    bool advance(int i);
    void exited();
    bool enter(int i);
    bool tab(int i, int step);
    bool right(int i);
    bool left(int i);
    bool jump(int j);
    bool backspace(int i);
    std::function<void()> on_change, on_limit, on_enter, on_exit;
    QString keep;
    QFont font;
    std::vector<std::unique_ptr<Var>> vars;
    QList<QLineEdit *> entries;
    bool busy = false;
    QScrollArea *scroll;
    QWidget *inner;
    QGridLayout *grid;
    int row_h = 24;
};
QStringList text_words(const WordGrid *grid);

// ---- a Check box tied to word blocks with Auto Check and ARL
class CheckLink {
public:
    CheckLink(Var *check, WordGrid *grid, Var *auto_, Var *arl, QLabel *count_label = nullptr)
        : check(check), grid(grid), auto_(auto_), arl(arl), count_label(count_label) {}
    void arl_clicked() { arl_auto = false; update(); }
    void update();
    Var *check;
    WordGrid *grid;
    Var *auto_, *arl;
    QLabel *count_label;
    bool arl_auto = false;
};

// ---- windows with a text and a Copy button
class TextWindow : public QDialog {
public:
    TextWindow(AppBase *app, const QString &title, const QString &text, int limit = WINLINK_WIDTH,
               const QString &note = QString());
    void copy();
    AppBase *app;
    QPlainTextEdit *text;
    QLabel *info;
};

class VoiceWindow : public QDialog {
public:
    using Build = std::function<QString(const Rec &, const QString &)>;
    VoiceWindow(AppBase *app, const Rec &rec, Build build = nullptr,
                const QString &title = "Send by Voice - ARRL Radiogram");
    void refresh();
    void copy();
    AppBase *app;
    Rec rec;
    Build build;
    QString ending;
    QTextEdit *text;
};

void export_text(AppBase *app, const QString &initialfile, const QString &text);
void make_pdf(AppBase *app, SimplePDF &pdf, const QString &name);
QDialog *popup(AppBase *app, const QString &key, const QString &title, QVBoxLayout **layout = nullptr);
void showWindow(QWidget *w);
