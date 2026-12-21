// The main window, second half: data files and backups, pop-up windows (ICS 309, Records,
// My Station, Auto Backup, help), and books.
#include "app.h"
#include "consts.h"
#include "pdf.h"
#include <QApplication>
#include <QDate>
#include <QDateEdit>
#include <QDialog>
#include <QButtonGroup>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QRadioButton>
#include <QVBoxLayout>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QJsonArray>
#include <QScrollArea>
#include <QSpinBox>
#include <QTabWidget>
#include <QTextBrowser>
#include <QTextBlock>
#include <QHeaderView>
#include <QTreeWidget>
#include <algorithm>

using namespace py;

namespace {
QString hex8(qint64 v) { return QString::number(v, 16).toUpper().rightJustified(8, '0'); }
QString abs_path(const QString &p) { return QDir::cleanPath(QFileInfo(p).absoluteFilePath()); }
bool same_path(const QString &a, const QString &b) {
#ifdef Q_OS_WIN
    return abs_path(a).compare(abs_path(b), Qt::CaseInsensitive) == 0;
#else
    return abs_path(a) == abs_path(b);
#endif
}
QString native(const QString &p) { return QDir::toNativeSeparators(p); }
QHBoxLayout *buttonRow(QBoxLayout *parent, bool right = true) {
    auto *r = new QHBoxLayout;
    if (right) r->addStretch(1);
    parent->addLayout(r);
    return r;
}
QPushButton *pbutton(const QString &text, std::function<void()> f) {
    auto *b = new QPushButton(text);
    b->setAutoDefault(false);
    QObject::connect(b, &QPushButton::clicked, b, [f]() { f(); });
    return b;
}
QTextBrowser *browser(const QFont &f, int w_chars, int h_lines) {
    auto *t = new QTextBrowser;
    t->setFont(f);
    t->setOpenLinks(false);
    QFontMetrics fm(f);
    t->setMinimumSize(fm.horizontalAdvance('0') * w_chars + 30, fm.lineSpacing() * h_lines + 12);
    return t;
}
QString esc(const QString &s) { return s.toHtmlEscaped(); }
} // namespace

// ================================================================ data files
bool RadiogramApp::use_database(const QString &path, const QString &title, std::function<void()> prepare) {
    std::unique_ptr<Database> nw;
    try {
        if (prepare) prepare();
        nw = std::make_unique<Database>(path);
    } catch (const std::exception &exc) {
        mb::showerror(title, "Could not use that data file:\n" + QString::fromUtf8(exc.what()));
        return false;
    }
    db = std::move(nw);   // the old file is closed
    QJsonObject cfg = load_config();
    cfg["db_path"] = path;
    save_config(cfg);
    for (FormPanel *f : forms()) f->after_db_change();
    if (nets_refresh) nets_refresh();
    announce_migration();
    return true;
}

void RadiogramApp::open_database() {
    if (!confirm_discard_all("Save the current message before opening another data file?")) return;
    QString path = QFileDialog::getOpenFileName(this, "Open a radiogram data file", QFileInfo(db->path).absolutePath(),
                                                "Database files (*.db);;All files (*.*)");
    if (path.isEmpty()) return;
    path = abs_path(path);
    if (same_path(path, db->path)) {
        mb::showinfo("Open Database", "That data file is already open:\n" + native(path));
        return;
    }
    if (!is_radiogram_db(path)) {
        mb::showerror("Open Database", "That file is not a radiogram data file, so it was not opened:\n" + native(path));
        return;
    }
    if (use_database(path, "Open Database")) setStatus("Opened data file: " + native(path));
}

void RadiogramApp::new_database() {
    if (!confirm_discard_all("Save the current message before creating a new data file?")) return;
    QString path = QFileDialog::getSaveFileName(this, "Create a new radiogram data file",
                                                QDir(QFileInfo(db->path).absolutePath()).filePath("New_Radiograms.db"),
                                                "Database files (*.db);;All files (*.*)", nullptr,
                                                QFileDialog::DontConfirmOverwrite);
    if (path.isEmpty()) return;
    if (QFileInfo(path).suffix().isEmpty()) path += ".db";
    path = abs_path(path);
    if (QFileInfo::exists(path)) {
        mb::showerror("New Database", "A file with that name already exists, so nothing was created:\n" + native(path) +
                                          "\n\nChoose a different name, or use Files > Open Database to open it.");
        return;
    }
    QString previous = db->path;
    if (use_database(path, "New Database")) {
        setStatus("Created new data file: " + native(path));
        mb::showinfo("New Database", "A new, empty data file was created and is now in use:\n" + native(path) +
                                         "\n\nYour other data file was left as it was:\n" + native(previous));
    }
}

void RadiogramApp::choose_file_location() {
    QString current = abs_path(db->path);
    if (!mb::askyesno("File Location", "The data file is currently:\n" + native(current) +
                                           "\n\nDo you want to choose a different folder for it?"))
        return;
    if (!confirm_discard_all("Save the current message before changing the data file location?")) return;
    QString folder = QFileDialog::getExistingDirectory(this, "Choose the folder to store the data file",
                                                       QFileInfo(current).absolutePath());
    if (folder.isEmpty()) return;
    QString target = abs_path(QDir(folder).filePath(QFileInfo(current).fileName()));
    if (same_path(target, current)) {
        mb::showinfo("File Location", "The data file is already in:\n" + native(folder));
        return;
    }
    bool use_existing = false;
    if (QFileInfo::exists(target)) {
        int ans = mb::askyesnocancel("Data file already there", "A data file already exists in:\n" + native(folder) +
                                                                    "\n\nYes = use that file\nNo = replace it with "
                                                                    "your current data\nCancel = keep the current "
                                                                    "location");
        if (ans < 0) return;
        use_existing = ans == 1;
    }
    std::function<void()> copy;
    if (!use_existing) copy = [this, target]() { db->backup_to(target); };
    if (!use_database(target, "File Location", copy)) return;
    setStatus("Data file location: " + native(target));
    mb::showinfo("File Location", "The data file is now:\n" + native(target) + "\n\nThe previous file was left in "
                                                                               "place:\n" + native(current));
}

void RadiogramApp::backup_data() {
    if (!confirm_discard_all("Save the current message so it is included in the backup?")) return;
    QJsonObject cfg = load_config();
    QString initial = cfg.value("backup_dir").toString();
    if (initial.isEmpty() || !QFileInfo(initial).isDir()) initial = QFileInfo(db->path).absolutePath();
    QString stamp = QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss");
    QString path = QFileDialog::getSaveFileName(this, "Backup the data file",
                                                QDir(initial).filePath("arrl_radiograms_backup_" + stamp + ".db"),
                                                "Database files (*.db);;All files (*.*)");
    if (path.isEmpty()) return;
    if (QFileInfo(path).suffix().isEmpty()) path += ".db";
    if (same_path(path, db->path)) {
        mb::showerror("Backup", "Choose a different file for the backup.");
        return;
    }
    try {
        db->backup_to(path);
    } catch (const std::exception &exc) {
        mb::showerror("Backup", "The backup could not be made:\n" + QString::fromUtf8(exc.what()));
        return;
    }
    cfg["backup_dir"] = QFileInfo(path).absolutePath();
    save_config(cfg);
    setStatus("Backup saved to " + native(path));
    mb::showinfo("Backup", "Backup saved to:\n" + native(path));
}

// Files > Restore Backup: pick one of the backups found in the Auto Backup folder and the
// folder of the last manual Backup (or Browse for any other), then it replaces the data in the
// data file now in use. A copy of the current data is saved first, so a restore can be undone.
namespace {
struct BackupInfo {
    QString path;
    QDateTime when;
    QString kind;
    Database::Counts counts;
};

BackupInfo backup_info(const QString &path) {
    BackupInfo b;
    b.path = abs_path(path);
    QString name = QFileInfo(path).completeBaseName();
    static const QRegularExpression stamp_re("(\\d{8}_\\d{6})");
    auto m = stamp_re.match(name);
    if (m.hasMatch()) b.when = QDateTime::fromString(m.captured(1), "yyyyMMdd_HHmmss");
    if (!b.when.isValid()) b.when = QFileInfo(path).lastModified();
    if (name.contains("_before_restore_")) b.kind = "Before restore";
    else if (name.contains("_auto_")) {
        if (name.endsWith("_open")) b.kind = "Auto at open";
        else if (name.endsWith("_close")) b.kind = "Auto at close";
        else if (name.endsWith("_now")) b.kind = "Auto (Back up now)";
        else b.kind = "Auto";
    } else {
        b.kind = "Manual";
    }
    Database::count_records(path, b.counts);
    return b;
}

QString counts_text(const Database::Counts &c) {
    return QString("%1 RadioGram%2, %3 ICS 213 message%4, %5 note%6")
        .arg(c.radiograms).arg(c.radiograms == 1 ? "" : "s")
        .arg(c.ics213).arg(c.ics213 == 1 ? "" : "s")
        .arg(c.notes).arg(c.notes == 1 ? "" : "s");
}
} // namespace

void RadiogramApp::restore_backup() {
    if (!confirm_discard_all("Save the current message before restoring a backup?")) return;
    QJsonObject cfg = load_config();
    QStringList folders;
    for (const QString &key : {QString("auto_backup_dir"), QString("backup_dir")}) {
        QString f = cfg.value(key).toString().trimmed();
        if (f.isEmpty() || !QFileInfo(f).isDir()) continue;
        bool dup = false;
        for (const QString &g : folders) dup = dup || same_path(f, g);
        if (!dup) folders << abs_path(f);
    }
    QList<BackupInfo> found;
    for (const QString &f : folders)
        for (const QString &name : QDir(f).entryList({"*.db"}, QDir::Files)) {
            QString p = QDir(f).filePath(name);
            if (same_path(p, db->path) || !is_radiogram_db(p)) continue;
            found << backup_info(p);
        }
    std::sort(found.begin(), found.end(), [](const BackupInfo &a, const BackupInfo &b) { return a.when > b.when; });

    QVBoxLayout *frm;
    QDialog *win = popup(this, "restore", "Restore Backup", &frm);
    if (!win) return;
    win->setModal(true);
    frm->addWidget(dimLabel("Choose the backup to restore. Everything in the data file now in use is replaced by "
                            "what is in that backup. A copy of your current data is saved first, so you can restore "
                            "it again if you pick the wrong one.",
                            nullptr, 640));
    frm->addSpacing(6);
    auto *tree = new QTreeWidget;
    tree->setRootIsDecorated(false);
    tree->setUniformRowHeights(true);
    tree->setAlternatingRowColors(true);
    tree->setSelectionMode(QAbstractItemView::SingleSelection);
    tree->setHeaderLabels({"Date and time", "Kind", "RadioGrams", "ICS 213", "Notes", "File"});
    tree->setMinimumSize(820, 300);
    frm->addWidget(tree, 1);
    auto add_row = [tree](const BackupInfo &b) {
        auto *it = new QTreeWidgetItem(tree);
        it->setText(0, b.when.toString("MMM d yyyy  HH:mm:ss").toUpper());
        it->setText(1, b.kind);
        it->setText(2, QString::number(b.counts.radiograms));
        it->setText(3, QString::number(b.counts.ics213));
        it->setText(4, QString::number(b.counts.notes));
        it->setText(5, native(b.path));
        it->setToolTip(5, native(b.path));
        for (int c = 2; c <= 4; ++c) it->setTextAlignment(c, Qt::AlignRight | Qt::AlignVCenter);
        it->setData(0, Qt::UserRole, b.path);
        return it;
    };
    for (const auto &b : found) add_row(b);
    for (int c = 0; c < 5; ++c) tree->resizeColumnToContents(c);
    if (tree->topLevelItemCount()) tree->setCurrentItem(tree->topLevelItem(0));

    QString where = folders.isEmpty() ? QString("No backup folder is set yet (Files > Backup, or Options > Auto Backup).")
                                      : "Looked in: " + [&]() {
                                            QStringList n;
                                            for (const auto &f : folders) n << native(f);
                                            return n.join("   ");
                                        }();
    if (!folders.isEmpty() && found.isEmpty()) where += "\nNo backups were found there. Use Browse to pick one.";
    frm->addWidget(dimLabel(where + "\nData file in use: " + native(db->path) + "  (" + [this]() {
                                Database::Counts c;
                                Database::count_records(db->path, c);
                                return counts_text(c);
                            }() + ")",
                            nullptr, 820));

    auto *btns = buttonRow(frm, false);
    btns->addWidget(pbutton("Browse...", [this, win, tree, add_row, folders]() {
        QString start = folders.isEmpty() ? QFileInfo(db->path).absolutePath() : folders.first();
        QString p = QFileDialog::getOpenFileName(win, "Choose a backup to restore", start,
                                                 "Database files (*.db);;All files (*.*)");
        if (p.isEmpty()) return;
        if (same_path(p, db->path)) {
            mb::showerror("Restore Backup", "That is the data file in use; choose a backup.", win);
            return;
        }
        if (!is_radiogram_db(p)) {
            mb::showerror("Restore Backup", "That file is not an OpenRadioGram data file:\n" + native(p), win);
            return;
        }
        for (int i = 0; i < tree->topLevelItemCount(); ++i)
            if (same_path(tree->topLevelItem(i)->data(0, Qt::UserRole).toString(), p)) {
                tree->setCurrentItem(tree->topLevelItem(i));
                return;
            }
        QTreeWidgetItem *it = add_row(backup_info(p));
        tree->takeTopLevelItem(tree->indexOfTopLevelItem(it));
        tree->insertTopLevelItem(0, it);
        tree->setCurrentItem(it);
    }));
    btns->addStretch(1);
    auto do_restore = [this, win, tree]() {
        QTreeWidgetItem *it = tree->currentItem();
        if (!it) {
            mb::showerror("Restore Backup", "Choose a backup in the list first.", win);
            return;
        }
        QString src = it->data(0, Qt::UserRole).toString();
        BackupInfo b = backup_info(src);
        if (!mb::askyesno("Restore Backup",
                          "Replace everything in the data file now in use with this backup?\n\n" + b.kind + " backup of " +
                              b.when.toString("MMM d yyyy  HH:mm:ss").toUpper() + "\n" + counts_text(b.counts) + "\n" +
                              native(src) + "\n\nYour current data is saved as a backup first.",
                          win))
            return;
        // safety copy of the current data, kept apart from the auto backups so it is not pruned
        QJsonObject c = load_config();
        QString folder = c.value("auto_backup_dir").toString().trimmed();
        if (folder.isEmpty() || !QDir().mkpath(folder)) folder = c.value("backup_dir").toString().trimmed();
        if (folder.isEmpty() || !QFileInfo(folder).isDir()) folder = QFileInfo(db->path).absolutePath();
        QString safety = QDir(folder).filePath(QFileInfo(db->path).completeBaseName() + "_before_restore_" +
                                               QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss") + ".db");
        try {
            db->backup_to(safety);
        } catch (const std::exception &exc) {
            mb::showerror("Restore Backup", "Your current data could not be saved first, so nothing was restored:\n" +
                                                QString::fromUtf8(exc.what()),
                          win);
            return;
        }
        QString data_path = db->path;
        try {
            db->restore_from(src);
        } catch (const std::exception &exc) {
            mb::showerror("Restore Backup", "The backup could not be restored:\n" + QString::fromUtf8(exc.what()) +
                                                "\n\nYour data before the restore was saved to:\n" + native(safety),
                          win);
            return;
        }
        win->close();
        // open the file again, so an older backup is brought up to date and every tab reloads
        if (!use_database(data_path, "Restore Backup")) return;
        setStatus("Restored backup " + native(src));
        mb::showinfo("Restore Backup", "The backup was restored:\n" + native(src) + "\n" + counts_text(b.counts) +
                                           "\n\nYour data from before the restore was saved to:\n" + native(safety) +
                                           "\n(it shows in this list as \"Before restore\").");
    };
    auto *restore = pbutton("Restore", do_restore);
    btns->addWidget(restore);
    btns->addWidget(pbutton("Cancel", [win]() { win->close(); }));
    QObject::connect(tree, &QTreeWidget::itemDoubleClicked, win, [do_restore]() { do_restore(); });
    win->show();
}

// ---------------------------------------------------------------- import / export
static QString table_title(const QString &table) {
    return table == "notes" ? "Notes" : table == "ics213" ? "ICS 213 Messages" : "RadioGrams";
}
static QString count_of(int n, const QString &table) {
    QString one = table == "notes" ? "note" : table == "ics213" ? "ICS 213 message" : "radiogram";
    return QString("%1 %2%3").arg(n).arg(one, n == 1 ? "" : "s");
}

void RadiogramApp::export_records(const QString &table) {
    QString what = table_title(table);
    if (!confirm_discard_all("Save the current message so it is included in the export?")) return;
    QJsonObject cfg = load_config();
    QString initial = cfg.value("export_dir").toString();
    if (initial.isEmpty() || !QFileInfo(initial).isDir()) initial = QFileInfo(db->path).absolutePath();
    // which records: all, or those whose chosen date is from one date to another
    QString from, to;
    std::optional<QList<qint64>> only;   // radiograms / ICS 213: the records picked by their date
    QString basis_label;
    {
        // the dates the records can be picked by (Notes: the date each was saved)
        QList<QPair<QString, QString>> bases;
        if (table == "radiograms")
            bases = {{"preamble", "Preamble Date"}, {"rcvd", "Station Log Rec'd Date"}, {"sent", "Sent to Date"}};
        else if (table == "ics213")
            bases = {{"preamble", "Preamble Date"}, {"replied", "Replied by Date"}};
        QList<Rec> rows = table == "radiograms" ? db->list("") : table == "ics213" ? db->ics_list("") : QList<Rec>();
        auto date_of = [table](const Rec &r, const QString &basis) -> QDate {
            if (table == "radiograms") {
                QString date, year;
                if (basis == "preamble") { date = r.value("date_filed"); year = r.value("date_filed_year"); }
                else if (basis == "rcvd") { date = split_log_date_time(r.value("rcvd_dt")).first; year = r.value("rcvd_year"); }
                else { date = split_log_date_time(r.value("sent_dt")).first; year = r.value("sent_year"); }
                if (date.trimmed().isEmpty()) return QDate();
                if (year.isEmpty()) year = guess_year(date, r.value("created"));
                return date_with_year(date, year);
            }
            QString date = basis == "preamble" ? r.value("date_filed") : split_ics_date_time(r.value("replied_dt")).first;
            return date.trimmed().isEmpty() ? QDate() : date_with_year(date, QString());
        };

        QDialog dlg(this);
        dlg.setWindowTitle("Export " + what);
        auto *lay = new QVBoxLayout(&dlg);
        lay->addWidget(new QLabel("Export which " + what + "?"));
        auto *all = new QRadioButton("All");
        auto *range = new QRadioButton(bases.isEmpty() ? "By date (the date each was saved):" : "By date:");
        all->setChecked(true);
        lay->addWidget(all);
        lay->addWidget(range);
        QList<QPair<QString, QRadioButton *>> basis_buttons;
        auto *basis_box = new QWidget;
        auto *bl = new QVBoxLayout(basis_box);
        bl->setContentsMargins(24, 0, 0, 0);
        bl->setSpacing(2);
        auto *grp = new QButtonGroup(basis_box);
        for (const auto &[key, label] : bases) {
            auto *rb = new QRadioButton(label);
            grp->addButton(rb);
            bl->addWidget(rb);
            basis_buttons << qMakePair(key, rb);
        }
        if (!basis_buttons.isEmpty()) basis_buttons[0].second->setChecked(true);   // Preamble Date
        basis_box->setEnabled(false);
        if (!bases.isEmpty()) lay->addWidget(basis_box);

        auto *row = new QHBoxLayout;
        QDate today = QDate::currentDate();
        auto make = [&](const QString &label, QDate d) {
            row->addWidget(new QLabel(label));
            auto *e = new QDateEdit(d);
            e->setCalendarPopup(true);
            e->setDisplayFormat("dd MMM yyyy");
            e->setEnabled(false);
            // two characters wider than it needs
            e->setMinimumWidth(e->sizeHint().width() + 2 * e->fontMetrics().horizontalAdvance('0'));
            row->addWidget(e);
            return e;
        };
        QDateEdit *from_e = make("From", today);
        QDateEdit *to_e = make("To", today);
        row->addStretch(1);
        row->setContentsMargins(24, 0, 0, 0);
        lay->addLayout(row);
        auto basis = [&basis_buttons]() {
            for (const auto &[k, b] : basis_buttons)
                if (b->isChecked()) return k;
            return QString();
        };
        // From starts at the oldest date of the kind chosen
        auto set_first = [&]() {
            QDate first;
            if (bases.isEmpty()) {
                first = QDate::fromString(db->first_date(table), "yyyy-MM-dd");
            } else {
                QString b = basis();
                for (const auto &r : rows) {
                    QDate d = date_of(r, b);
                    if (d.isValid() && (!first.isValid() || d < first)) first = d;
                }
            }
            if (!first.isValid() || first > today) first = today;
            from_e->setDate(first);
        };
        set_first();
        for (const auto &[k, b] : basis_buttons)
            QObject::connect(b, &QRadioButton::toggled, &dlg, [&set_first](bool on) {
                if (on) set_first();
            });
        QObject::connect(range, &QRadioButton::toggled, &dlg, [from_e, to_e, basis_box](bool on) {
            from_e->setEnabled(on);
            to_e->setEnabled(on);
            basis_box->setEnabled(on);
        });
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        buttons->button(QDialogButtonBox::Ok)->setText("Export...");
        QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, [&dlg, from_e, to_e]() {
            if (from_e->isEnabled() && from_e->date() > to_e->date()) {
                mb::showerror("Export", "The From date is after the To date.");
                return;
            }
            dlg.accept();
        });
        QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
        lay->addWidget(buttons);
        if (dlg.exec() != QDialog::Accepted) return;
        if (range->isChecked()) {
            from = from_e->date().toString("yyyy-MM-dd");
            to = to_e->date().toString("yyyy-MM-dd");
            if (!bases.isEmpty()) {
                QString b = basis();
                for (const auto &[k, lbl] : bases)
                    if (k == b) basis_label = lbl;
                QList<qint64> keys;
                for (const auto &r : rows) {
                    QDate d = date_of(r, b);
                    if (d.isValid() && from_e->date() <= d && d <= to_e->date()) keys << r.value("crc").toLongLong();
                }
                only = keys;
            }
        }
    }
    QString name = what.split(' ').join("") + " export " +
                   (from.isEmpty() ? QDate::currentDate().toString("yyyy-MM-dd") : from + " to " + to) + ".db";
    QString path = QFileDialog::getSaveFileName(this, "Export " + what, QDir(initial).filePath(name),
                                                "Database files (*.db);;All files (*.*)");
    if (path.isEmpty()) return;
    if (QFileInfo(path).suffix().isEmpty()) path += ".db";
    if (same_path(path, db->path)) {
        mb::showerror("Export " + what, "Choose a different file; that is the data file in use.");
        return;
    }
    int n = 0;
    try {
        n = only ? db->export_table(table, path, QString(), QString(), &*only) : db->export_table(table, path, from, to);
    } catch (const std::exception &exc) {
        mb::showerror("Export " + what, "The export could not be made:\n" + QString::fromUtf8(exc.what()));
        return;
    }
    cfg["export_dir"] = QFileInfo(path).absolutePath();
    save_config(cfg);
    QString msg = count_of(n, table) +
                  (from.isEmpty() ? QString()
                                  : QString(" (%1 %2 to %3)").arg(basis_label.isEmpty() ? QString("saved") : basis_label, from, to)) +
                  " exported to:\n" + native(path);
    setStatus(msg.split('\n').join(' '));
    mb::showinfo("Export " + what, msg);
}

void RadiogramApp::import_records(const QString &table) {
    QString what = table_title(table);
    if (!confirm_discard_all("Save the current message before importing?")) return;
    QJsonObject cfg = load_config();
    QString initial = cfg.value("export_dir").toString();
    if (initial.isEmpty() || !QFileInfo(initial).isDir()) initial = QFileInfo(db->path).absolutePath();
    QString path = QFileDialog::getOpenFileName(this, "Import " + what + " from", initial,
                                                "Database files (*.db);;All files (*.*)");
    if (path.isEmpty()) return;
    if (same_path(path, db->path)) {
        mb::showerror("Import " + what, "That is the data file in use; choose another file.");
        return;
    }
    Database::ImportResult res;
    try {
        res = db->import_table(table, path);
    } catch (const std::exception &exc) {
        mb::showerror("Import " + what, "Nothing was imported:\n" + QString::fromUtf8(exc.what()));
        return;
    }
    cfg["export_dir"] = QFileInfo(path).absolutePath();
    save_config(cfg);
    for (FormPanel *f : forms())
        if (f) f->refresh_list(f->current_id);
    QString msg = count_of(res.added, table) + " imported from:\n" + native(path);
    if (res.already)
        msg += "\n\n" + count_of(res.already, table) + (res.already == 1 ? " was" : " were") +
               " already in this data file and skipped.";
    setStatus(msg.split('\n').join(' '));
    mb::showinfo("Import " + what, msg);
}

// ---------------------------------------------------------------- auto backup
QString RadiogramApp::auto_backup_prefix() { return QFileInfo(db->path).completeBaseName() + "_auto_"; }

QString RadiogramApp::auto_backup(const QString &when) {
    QJsonObject cfg = load_config();
    QString folder = cfg.value("auto_backup_dir").toString();
    if (folder.isEmpty()) throw DbError("No auto backup folder has been chosen (Options > Auto Backup).");
    if (!QDir().mkpath(folder)) throw DbError(("Could not make the folder " + native(folder)).toStdString());
    QString prefix = auto_backup_prefix();
    QString stamp = QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss");
    QString path = QDir(folder).filePath(prefix + stamp + "_" + when + ".db");
    if (same_path(path, db->path)) throw DbError("The backup would replace the data file itself.");
    db->backup_to(path);
    int keep = std::max(1, cfg.value("auto_backup_keep").toInt(AUTO_BACKUP_KEEP));
    QStringList mine;
    for (const auto &f : QDir(folder).entryList(QDir::Files, QDir::Name))
        if (f.startsWith(prefix) && f.endsWith(".db")) mine << f;
    std::sort(mine.begin(), mine.end());
    for (int i = 0; i + keep < mine.size(); ++i) QFile::remove(QDir(folder).filePath(mine[i]));
    return native(path);
}

void RadiogramApp::auto_backup_at_start() {
    if (!load_config().value("auto_backup_open").toBool()) return;
    QString path;
    try {
        path = auto_backup("open");
    } catch (const std::exception &exc) {
        mb::showwarning("Auto Backup", "The backup when opening could not be made:\n" + QString::fromUtf8(exc.what()),
                        this);
        return;
    }
    setStatus("Auto backup saved to " + path);
}

void RadiogramApp::edit_auto_backup() {
    QVBoxLayout *frm;
    QDialog *win = popup(this, "autobackup", "Auto Backup", &frm);
    if (!win) return;
    QJsonObject cfg = load_config();
    Var *on_open = ownedVar(win, cfg.value("auto_backup_open").toBool() ? "1" : "0");
    Var *on_close = ownedVar(win, cfg.value("auto_backup_close").toBool() ? "1" : "0");
    Var *folder = ownedVar(win, cfg.value("auto_backup_dir").toString());
    frm->addWidget(dimLabel("A copy of the data file is made by itself, in a folder of its own (best on another drive "
                            "or a USB stick, apart from the data file). Only the newest copies are kept.",
                            nullptr, 460));
    frm->addSpacing(8);
    auto *c1 = new QCheckBox("Back up when the program opens");
    on_open->bind(c1, "1", "0");
    frm->addWidget(c1);
    auto *c2 = new QCheckBox("Back up when the program closes");
    on_close->bind(c2, "1", "0");
    frm->addWidget(c2);
    auto *g = new QGridLayout;
    frm->addSpacing(8);
    frm->addLayout(g);
    g->addWidget(new QLabel("Backup folder"), 0, 0);
    auto *fe = new QLineEdit;
    setCharsWidth(fe, 46);
    folder->bind(fe);
    g->addWidget(fe, 0, 1);
    g->addWidget(pbutton("Browse...", [win, folder]() {
                     QString start = QFileInfo(folder->get()).isDir() ? folder->get() : QDir::homePath();
                     QString chosen = QFileDialog::getExistingDirectory(win, "Auto backup folder", start);
                     if (!chosen.isEmpty()) folder->set(native(QDir::cleanPath(chosen)));
                 }),
                 0, 2);
    g->addWidget(new QLabel("Copies to keep"), 1, 0);
    auto *keep = new QSpinBox;
    keep->setRange(1, 999);
    keep->setValue(std::max(1, cfg.value("auto_backup_keep").toInt(AUTO_BACKUP_KEEP)));
    g->addWidget(keep, 1, 1, Qt::AlignLeft);
    frm->addSpacing(8);
    frm->addWidget(dimLabel("Data file: " + native(db->path), nullptr, 460));

    auto store = [this, win, on_open, on_close, folder, keep]() {
        QString path = folder->get().trimmed();
        int n = keep->value();
        if (n < 1) {
            mb::showerror("Auto Backup", "Copies to keep must be 1 or more.", win);
            return false;
        }
        if ((on_open->getBool() || on_close->getBool()) && path.isEmpty()) {
            mb::showerror("Auto Backup", "Choose a backup folder.", win);
            return false;
        }
        if (!path.isEmpty() && same_path(path, QFileInfo(db->path).absolutePath()) &&
            !mb::askyesno("Auto Backup", "This is the folder the data file is in. A backup there is lost with the data "
                                         "file if the drive fails.\n\nUse it anyway?",
                          win))
            return false;
        QJsonObject c = load_config();
        c["auto_backup_open"] = on_open->getBool();
        c["auto_backup_close"] = on_close->getBool();
        c["auto_backup_dir"] = path;
        c["auto_backup_keep"] = n;
        save_config(c);
        return true;
    };
    auto *btns = buttonRow(frm);
    btns->addWidget(pbutton("Back up now", [this, win, folder, store]() {
        if (folder->get().trimmed().isEmpty()) {
            mb::showerror("Auto Backup", "Choose a backup folder.", win);
            return;
        }
        if (!store()) return;
        QString path;
        try {
            path = auto_backup("now");
        } catch (const std::exception &exc) {
            mb::showerror("Auto Backup", "The backup could not be made:\n" + QString::fromUtf8(exc.what()), win);
            return;
        }
        setStatus("Backup saved to " + path);
        mb::showinfo("Auto Backup", "Backup saved to:\n" + path, win);
    }));
    btns->addWidget(pbutton("Save", [this, win, store]() {
        if (store()) {
            setStatus("Auto backup settings saved");
            win->close();
        }
    }));
    btns->addWidget(pbutton("Cancel", [win]() { win->close(); }));
    showWindow(win);
}

// ================================================================ ICS 309
void RadiogramApp::comm_log() {
    QVBoxLayout *frm;
    QDialog *win = popup(this, "ics309", "ICS 309 Communications Log", &frm);
    if (!win) return;
    Rec my = my_station();
    QDate today = QDate::currentDate();
    QString last_incident;
    for (const auto &r : db->ics_list(""))
        if (!r.value("incident_name").isEmpty()) {
            last_incident = r.value("incident_name");
            break;
        }
    QStringList op;
    for (const auto &x : {my.value("rx_name"), my.value("rx_station")})
        if (!x.isEmpty()) op << x;
    struct F { QString label, key, def; };
    QList<F> fields = {{"Incident name", "incident", last_incident},
                       {"From date (mm/dd/yyyy)", "from", today.toString("MM/dd/yyyy")},
                       {"To date (mm/dd/yyyy)", "to", today.toString("MM/dd/yyyy")},
                       {"Radio net name or position / tactical call", "net", ""},
                       {"Radio operator (name, call sign)", "operator", op.join(" ")}};
    auto vars = std::make_shared<QMap<QString, Var *>>();
    auto *g = new QGridLayout;
    frm->addLayout(g);
    for (int r = 0; r < fields.size(); ++r) {
        g->addWidget(new QLabel(fields[r].label), r, 0);
        Var *var = ownedVar(win, fields[r].def);
        auto *e = new QLineEdit;
        setCharsWidth(e, 40);
        var->bind(e);
        g->addWidget(e, r, 1);
        if (fields[r].key == "from" || fields[r].key == "to") onFocusOut(e, [var]() { var->set(ics_date(var->get())); });
        (*vars)[fields[r].key] = var;
    }
    frm->addSpacing(6);
    frm->addWidget(dimLabel("Lists radiograms received (Rec'd from) and sent (Sent to) by their station-log date and "
                            "time, and ICS 213 messages by their Date and Time (replies too), between the two dates.",
                            nullptr, 460));
    auto gather = [this, win, vars, my]() -> std::optional<QPair<Ics309Info, QList<LogEntry>>> {
        QList<QDate> dates;
        for (const QString key : {"from", "to"}) {
            QString d = ics_date((*vars)[key]->get());
            auto m = fullmatch("(\\d{2})/(\\d{2})/(\\d{4})", d);
            if (!m.hasMatch()) {
                mb::showerror("ICS 309", "The " + key + " date must be mm/dd/yyyy.", win);
                return std::nullopt;
            }
            QDate dt(m.captured(3).toInt(), m.captured(1).toInt(), m.captured(2).toInt());
            if (!dt.isValid()) {
                mb::showerror("ICS 309", "The " + key + " date is not a real date.", win);
                return std::nullopt;
            }
            dates << dt;
        }
        std::sort(dates.begin(), dates.end());
        Ics309Info info;
        info.incident = (*vars)["incident"]->get().trimmed().toUpper();
        info.net = (*vars)["net"]->get().trimmed().toUpper();
        info.operator_ = (*vars)["operator"]->get().trimmed().toUpper();
        info.from = dates[0].toString("MM/dd/yyyy") + " 0000";
        info.to = dates[1].toString("MM/dd/yyyy") + " 2359";
        info.prepared = QDateTime::currentDateTime().toString("MM/dd/yyyy HHmm") + "L";
        auto entries = comm_log_entries(db->list(""), db->ics_list(""), dates[0], dates[1], my.value("rx_station"));
        return qMakePair(info, entries);
    };
    auto *btns = buttonRow(frm);
    btns->addWidget(pbutton("Show log", [this, gather]() {
        auto got = gather();
        if (got) new TextWindow(this, "ICS 309 Communications Log", format_ics309(got->first, got->second), 110);
    }));
    btns->addWidget(pbutton("Create PDF", [this, gather]() {
        auto got = gather();
        if (!got) return;
        FormPDF p = build_ics309_pdf(got->first, got->second);
        make_pdf(this, p,
                 "ICS 309 " + got->first.from.left(10).replace('/', '-') + " to " +
                     got->first.to.left(10).replace('/', '-') + ".pdf");
    }));
    btns->addWidget(pbutton("Close", [win]() { win->close(); }));
    showWindow(win);
}

// ================================================================ Records (ORIG / DLVD)
void RadiogramApp::open_records() {
    QVBoxLayout *frm;
    QDialog *win = popup(this, "records", "Records - ORIG and DLVD", &frm);
    if (!win) return;
    auto *cols = new QHBoxLayout;
    frm->addLayout(cols);
    QStringList keys;
    for (const auto &[prefix, title] : QList<QPair<QString, QString>>{
             {"orig", "ORIG - the person the message was taken from"}, {"dlvd", "DLVD - delivered to"}}) {
        QBoxLayout *inner;
        cols->addWidget(group(title, &inner, false, 6), 0, Qt::AlignTop);
        auto *g = new QGridLayout;
        g->setVerticalSpacing(2);
        inner->addLayout(g);
        int r = 0;
        for (const auto &[fld, label] : RECORD_FIELDS) {
            QString key = prefix + "_" + fld;
            g->addWidget(new QLabel(label), r, 0);
            auto *e = new QLineEdit;
            setCharsWidth(e, 34);
            v[key]->bind(e);
            g->addWidget(e, r, 1);
            widgets[key] = e;
            keys << key;
            if (ARRL_ADDR_KEYS.contains(key) || ARRL_PHONE_KEYS.contains(key)) onFocusOut(e, [this, key]() { tidy_entry(key); });
            ++r;
        }
        if (prefix == "dlvd") {
            g->addWidget(new QLabel("Method"), r, 0);
            auto *cb = new QComboBox;
            cb->addItem("");
            cb->addItems(DELIVERY_METHODS);
            v["dlvd_method"]->bind(cb);
            g->addWidget(cb, r, 1);
            QStringList rules;
            for (const char *p : {"EMERGENCY", "P", "W", "C", "R"}) rules << delivery_rules(p);
            tip(cb, "How it was delivered. Allowed by precedence (NTS 2.0 delivery standard):\n\n" + rules.join("\n"));
            g->addWidget(new QLabel("Confirmed by"), r + 1, 0);
            auto *e = new QLineEdit;
            setCharsWidth(e, 34);
            v["dlvd_confirmed"]->bind(e);
            g->addWidget(e, r + 1, 1);
            tip(e, "Who confirmed receipt: the addressee, or a designee such as an EOC or ICS message router (needed "
                   "for Priority and EMERGENCY)");
            widgets["dlvd_method"] = cb;
            widgets["dlvd_confirmed"] = e;
            keys << "dlvd_method" << "dlvd_confirmed";
        }
    }
    frm->addSpacing(6);
    frm->addWidget(dimLabel("Kept with the radiogram (Save), shown on the PDF and text file; not sent over the air."));
    auto *btns = buttonRow(frm);
    btns->addWidget(pbutton("Close", [win]() { win->close(); }));
    QObject::connect(win, &QObject::destroyed, this, [this, keys]() {
        for (const auto &k : keys) widgets.remove(k);
    });
    if (is_locked())
        for (const auto &k : keys) {
            if (auto *e = qobject_cast<QLineEdit *>(widgets[k].data())) e->setReadOnly(true);
            else if (widgets[k]) widgets[k]->setEnabled(false);
        }
    showWindow(win);
}

// ================================================================ My Station
void RadiogramApp::edit_my_station() {
    QVBoxLayout *frm;
    QDialog *win = popup(this, "mystation", "My Station", &frm);
    if (!win) return;
    frm->addWidget(dimLabel("My station: fills the 'This radio message was received at' box (Use my station, and "
                            "every new radiogram).",
                            nullptr, 440));
    frm->addSpacing(8);
    Rec mine = my_station();
    QList<QPair<QString, QString>> fields = {{"rx_station", "Amateur station"}, {"rx_phone", "Phone"},
                                             {"rx_name", "Name"},               {"rx_email", "Email"},
                                             {"rx_street", "Street"},           {"rx_city", "City, State, ZIP"}};
    auto vars = std::make_shared<QList<QPair<QString, Var *>>>();
    auto *g = new QGridLayout;
    frm->addLayout(g);
    int r = 0;
    for (const auto &[key, label] : fields) {
        g->addWidget(new QLabel(label), r, 0);
        Var *var = ownedVar(win, mine.value(key));
        auto *e = new QLineEdit;
        setCharsWidth(e, 44);
        var->bind(e);
        g->addWidget(e, r, 1);
        *vars << qMakePair(key, var);
        ++r;
    }
    auto tidy = [](const QString &key, QString value) {
        value = spell_at_cursor(value, value, arrl_mode(key), false).text;
        if (ARRL_STATE_KEYS.contains(key)) value = states_to_codes(value);
        if (ARRL_PHONE_KEYS.contains(key)) value = phone_groups(value);
        return split(value).join(" ");
    };
    auto save = [this, win, vars, tidy](bool fill) {
        QJsonObject cfg = load_config();
        QJsonObject m;
        for (const auto &[k, var] : *vars) m[k] = tidy(k, var->get().toUpper());
        cfg["my_station"] = m;
        save_config(cfg);
        if (fill) use_my_station();
        setStatus("My station saved; new radiograms will start with it");
        win->close();
    };
    auto *btns = buttonRow(frm);
    btns->addWidget(pbutton("Save", [save]() { save(false); }));
    btns->addWidget(pbutton("Save and fill this radiogram", [save]() { save(true); }));
    btns->addWidget(pbutton("Cancel", [win]() { win->close(); }));
    showWindow(win);
}

// ================================================================ help windows
void RadiogramApp::show_arl() {
    QVBoxLayout *frm;
    QDialog *win = popup(this, "arl", "ARL Numbered Texts", &frm);
    if (!win) return;
    auto *head = new QLabel("ARL Numbered Radiogram Texts");
    setFontRole(head, "big");
    head->setFont(roleFont("big", mono));
    frm->addWidget(head);
    frm->addWidget(dimLabel("In the message text write ARL, then the number spelled out (ARL SIXTY FOUR), then any "
                            "words for the blanks; the Check starts with ARL (ARL 9). The delivering station reads the "
                            "full text to the addressee. Source: ARRL NTS, ARL Numbered Radiogram Texts v3.0 (October "
                            "7, 2025).",
                            nullptr, 640));
    frm->addSpacing(6);
    auto *bar = new QHBoxLayout;
    frm->addLayout(bar);
    bar->addWidget(new QLabel("Search"));
    Var *term = ownedVar(win);
    auto *search = new QLineEdit;
    setCharsWidth(search, 40);
    term->bind(search);
    bar->addWidget(search);
    QLabel *count = dimLabel("");
    bar->addWidget(count);
    bar->addStretch(1);
    QTextBrowser *text = browser(QApplication::font(), 100, 28);
    frm->addWidget(text, 1);
    auto rows = arl_rows();
    auto show = [text, term, count, rows]() {
        QString want = term->get().trimmed();
        QString html = "<table cellspacing=0 cellpadding=2><tr><td><b>ARL number</b></td><td><b>Message</b></td></tr>";
        int shown = 0;
        for (const auto &[left, right] : rows) {
            if (!wild_contains(left + " " + right, want)) continue;
            ++shown;
            bool reserved = right.startsWith("(Reserved");
            QString style = reserved ? " style='color:#888888'" : "";
            html += QString("<tr><td valign=top style='padding-right:14px; white-space:nowrap'%1><b>%2</b></td>"
                            "<td valign=top%1>%3</td></tr>")
                        .arg(style, esc(left), esc(right));
        }
        html += "</table>";
        text->setHtml(html);
        count->setText(QString("%1 shown").arg(shown));
    };
    term->trace(show);
    show();
    auto *btns = buttonRow(frm);
    btns->addWidget(pbutton("Close", [win]() { win->close(); }));
    showWindow(win);
    search->setFocus();
}

void RadiogramApp::show_notes(const QString &key, const QString &title, const QString &intro, const QStringList &items) {
    QVBoxLayout *frm;
    QDialog *win = popup(this, key, title, &frm);
    if (!win) return;
    QTextBrowser *text = browser(QApplication::font(), 86, 22);
    QFont big = roleFont("big", mono);
    QString html = QString("<p style='font-size:%1pt; font-weight:bold; margin-bottom:8px'>%2</p>")
                       .arg(big.pointSizeF())
                       .arg(esc(title));
    if (!intro.isEmpty()) html += "<p style='margin-bottom:8px'>" + esc(intro).replace("\n", "<br>") + "</p>";
    for (const auto &item : items) {
        static const QRegularExpression re("^(.+?)(:| - )(.*)$", QRegularExpression::DotMatchesEverythingOption);
        auto m = re.match(item);
        QString body = m.hasMatch() ? "<b>" + esc(m.captured(1)) + "</b>" + esc(m.captured(2) + m.captured(3)) : esc(item);
        html += "<p style='margin-left:8px; margin-bottom:6px'>• " + body.replace("\n", "<br>") + "</p>";
    }
    text->setHtml(html);
    frm->addWidget(text, 1);
    auto *btns = buttonRow(frm);
    btns->addWidget(pbutton("Close", [win]() { win->close(); }));
    showWindow(win);
}

void RadiogramApp::show_precedence() {
    QStringList items;
    for (const auto &p : BASE_PRECEDENCES) items << precedence_info(p);
    items << consts::str("PRECEDENCE_TEST_NOTE");
    show_notes("precedence", "Precedence", "", items);
}

void RadiogramApp::show_future() {
    show_notes("future", "Future", consts::str("FUTURE_INTRO"), consts::strList("FUTURE_ITEMS"));
}

void RadiogramApp::show_hx_codes() {
    QStringList items;
    for (const auto &[code, desc] : hx_codes_table())
        if (!code.isEmpty()) items << desc;
    show_notes("hxcodes", "HX Codes", hx_tip_intro(), items);
}

void RadiogramApp::show_prowords() {
    QVBoxLayout *frm;
    QDialog *win = popup(this, "prowords", "ProWords", &frm);
    if (!win) return;
    QTextBrowser *text = browser(QApplication::font(), 84, 30);
    QFont big = roleFont("big", mono);
    QString html = QString("<p style='font-size:%1pt; font-weight:bold; margin-bottom:8px'>%2</p>")
                       .arg(big.pointSizeF())
                       .arg(esc(consts::str("PROWORDS_TITLE")));
    for (const auto &pw : consts::get("PROWORDS").toArray()) {
        auto a = pw.toArray();
        html += "<p style='margin-top:2px; margin-bottom:0px'><b>" + esc(a[0].toString()) + "</b></p>";
        html += "<p style='margin-left:18px; margin-top:0px; margin-bottom:2px'>" + esc(a[1].toString()) + "</p>";
        for (const auto &sub : a[2].toArray())
            html += "<p style='margin-left:30px; margin-top:0px; margin-bottom:2px'>• " + esc(sub.toString()) + "</p>";
        html += "<p style='font-size:4pt; margin:0px'>&nbsp;</p>";
    }
    text->setHtml(html);
    frm->addWidget(text, 1);
    auto *btns = buttonRow(frm);
    btns->addWidget(pbutton("Close", [win]() { win->close(); }));
    showWindow(win);
}

// one line of the guide with **bold** and `code` parts, as HTML
static QString help_inline(const QString &line, bool dark) {
    static const QRegularExpression re("(\\*\\*.+?\\*\\*|`[^`]+`)");
    QString out;
    int last = 0;
    auto it = re.globalMatch(line);
    auto plain = [](const QString &s) { return esc(s); };
    while (it.hasNext()) {
        auto m = it.next();
        out += plain(line.mid(last, m.capturedStart() - last));
        QString part = m.captured(1);
        if (part.startsWith("**") && part.size() > 4) out += "<b>" + esc(part.mid(2, part.size() - 4)) + "</b>";
        else if (part.startsWith("`") && part.size() > 2)
            out += QString("<code style='color:%1'>").arg(dark ? "#8cc4ff" : "#1a4a7a") + esc(part.mid(1, part.size() - 2)) +
                   "</code>";
        else out += plain(part);
        last = m.capturedEnd();
    }
    out += plain(line.mid(last));
    return out;
}

static QString help_body_html(const QString &body, bool dark, const QString &credit) {
    QStringList lines = body.split('\n');
    QString h;
    static const QRegularExpression numbered("^\\d+\\. ");
    for (int i = 0; i < lines.size(); ++i) {
        const QString &line = lines[i];
        if (line.startsWith("```")) {
            ++i;
            QStringList block;
            while (i < lines.size() && !lines[i].startsWith("```")) block << lines[i++];
            h += QString("<pre style='background:%1; margin-left:16px'>").arg(dark ? "#3a3a3a" : "#f2f2f2") +
                 esc(block.join("\n")) + "</pre>";
        } else if (line.startsWith("|")) {
            QList<QStringList> rows;
            while (i < lines.size() && lines[i].startsWith("|")) {
                QString s = lines[i].trimmed();
                while (s.startsWith('|')) s.remove(0, 1);
                while (s.endsWith('|')) s.chop(1);
                QStringList cells;
                for (const auto &c : s.split('|')) cells << c.trimmed();
                rows << cells;
                ++i;
            }
            --i;
            QStringList head = rows.value(0);
            for (int r = 1; r < rows.size(); ++r) {
                const QStringList &row = rows[r];
                if (head.size() == 2) {
                    h += "<p style='margin-left:12px; margin-top:0px; margin-bottom:3px'>• " +
                         help_inline("**" + row.value(0) + "**" + (row.value(1).isEmpty() ? QString() : "  —  " + row.value(1)), dark) +
                         "</p>";
                } else {
                    h += "<p style='margin-left:12px; margin-top:0px; margin-bottom:3px'>• " +
                         help_inline("**" + row.value(0) + "**", dark) + "</p>";
                    for (int c = 1; c < head.size() && c < row.size(); ++c)
                        if (!row[c].isEmpty())
                            h += "<p style='margin-left:40px; margin-top:0px; margin-bottom:1px'>" +
                                 help_inline(head[c] + ": " + row[c], dark) + "</p>";
                }
            }
            h += "<p style='margin:0px'>&nbsp;</p>";
        } else if (line.startsWith("- ")) {
            h += "<p style='margin-left:12px; margin-top:0px; margin-bottom:3px'>" + help_inline("• " + line.mid(2), dark) + "</p>";
        } else if (numbered.match(line).hasMatch()) {
            h += "<p style='margin-left:12px; margin-top:0px; margin-bottom:3px'>" + help_inline(line, dark) + "</p>";
        } else if (line.trimmed().isEmpty()) {
            h += "<p style='margin:0px'>&nbsp;</p>";
        } else if (line == credit) {
            h += "<p style='margin-top:10px'><i>" + esc(line) + "</i></p>";
        } else {
            h += "<p style='margin-top:0px; margin-bottom:6px'>" + help_inline(line, dark) + "</p>";
        }
    }
    return h;
}

void RadiogramApp::show_help(const QString &topic) {
    QVBoxLayout *frm;
    QDialog *win = popup(this, "help", "User Guide - " + APP_TITLE, &frm);
    if (!win) {
        if (!topic.isEmpty() && help_goto) help_goto(topic);
        return;
    }
    frm->setContentsMargins(8, 8, 8, 8);
    win->resize(1000, 660);
    auto guide = consts::get("HELP_GUIDE").toArray();
    QString credit = consts::str("HELP_CREDIT");

    auto *bar = new QHBoxLayout;
    frm->addLayout(bar);
    bar->addWidget(new QLabel("Search"));
    Var *term = ownedVar(win);
    auto *search = new QLineEdit;
    setCharsWidth(search, 36);
    term->bind(search);
    bar->addWidget(search);
    bar->addWidget(pbutton("Clear", [term]() { term->set(""); }));
    QLabel *count = dimLabel("");
    bar->addSpacing(10);
    bar->addWidget(count);
    bar->addStretch(1);

    auto *split_ = new QSplitter(Qt::Horizontal);
    frm->addWidget(split_, 1);
    auto *tree = new QTreeWidget;
    tree->setHeaderHidden(true);
    tree->setRootIsDecorated(true);
    auto *text = new QTextBrowser;
    text->setOpenLinks(false);
    split_->addWidget(tree);
    split_->addWidget(text);
    split_->setStretchFactor(0, 1);
    split_->setStretchFactor(1, 3);
    split_->setSizes({250, 750});
    bool dk = dark();
    QFont big = roleFont("big", mono);

    auto show = [=](const QString &iid) {
        QStringList parts = iid.split(':');
        int s_i = parts[0].toInt(), t_i = parts.size() > 1 ? parts[1].toInt() : -1;
        auto sec = guide[s_i].toArray();
        QString html = QString("<p style='font-size:%1pt; font-weight:bold; margin-top:4px; margin-bottom:8px'>%2</p>")
                           .arg(big.pointSizeF())
                           .arg(esc(sec[0].toString()));
        auto topics = sec[1].toArray();
        for (int j = 0; j < topics.size(); ++j)
            if (t_i == -1 || t_i == j) {
                auto t = topics[j].toArray();
                html += "<p style='font-weight:bold; margin-top:10px; margin-bottom:4px'>" + esc(t[0].toString()) + "</p>";
                html += help_body_html(t[1].toString(), dk, credit);
            }
        html += "<p style='margin-top:10px'><i>" + esc(credit) + "</i></p>";
        text->setHtml(html);
        QString want = term->get().trimmed();
        QList<QTextEdit::ExtraSelection> hits;
        QTextCursor first;
        if (!want.isEmpty()) {
            QTextCursor c(text->document());
            QRegularExpression rx = wildcard_regex(want);
            while (true) {
                c = text->document()->find(rx, c);
                if (c.isNull() || !c.hasSelection()) break;
                QTextEdit::ExtraSelection sel;
                sel.cursor = c;
                sel.format.setBackground(QColor("#ffe066"));
                sel.format.setForeground(QColor("#000000"));
                hits << sel;
                if (first.isNull()) first = c;
            }
        }
        text->setExtraSelections(hits);
        if (!first.isNull()) {
            text->setTextCursor(first);
            text->ensureCursorVisible();
        } else {
            text->moveCursor(QTextCursor::Start);
        }
    };
    auto showing = std::make_shared<bool>(false);
    QObject::connect(tree, &QTreeWidget::itemSelectionChanged, win, [tree, show]() {
        auto sel = tree->selectedItems();
        if (!sel.isEmpty()) show(sel[0]->data(0, Qt::UserRole).toString());
    });
    auto matches = [](const QString &want, const QStringList &parts) {
        if (want.isEmpty()) return true;
        for (const auto &p : parts)
            if (wild_contains(p, want)) return true;
        return false;
    };
    auto fill = [=]() {
        QString want = term->get().trimmed();
        tree->clear();
        int found = 0;
        QTreeWidgetItem *first = nullptr;
        for (int s_i = 0; s_i < guide.size(); ++s_i) {
            auto sec = guide[s_i].toArray();
            QString section = sec[0].toString();
            auto topics = sec[1].toArray();
            QList<int> hits;
            for (int j = 0; j < topics.size(); ++j) {
                auto t = topics[j].toArray();
                if (matches(want, {section, t[0].toString(), t[1].toString()})) hits << j;
            }
            if (hits.isEmpty()) continue;
            auto *top = new QTreeWidgetItem(QStringList{section});
            top->setData(0, Qt::UserRole, QString::number(s_i));
            tree->addTopLevelItem(top);
            for (int j : hits) {
                auto *ch = new QTreeWidgetItem(QStringList{"   " + topics[j].toArray()[0].toString()});
                ch->setData(0, Qt::UserRole, QString("%1:%2").arg(s_i).arg(j));
                top->addChild(ch);
                if (!first) first = ch;
            }
            top->setExpanded(!want.isEmpty());
            found += hits.size();
        }
        count->setText(want.isEmpty() ? QString() : QString("%1 topic(s) found").arg(found));
        if (first) {
            tree->scrollToItem(first);
            tree->setCurrentItem(first);
        } else {
            text->setExtraSelections({});
            text->setHtml("<p>Nothing found. Try another word.</p>");
        }
    };
    term->trace(fill);
    fill();
    if (tree->topLevelItemCount()) tree->topLevelItem(0)->setExpanded(true);

    auto go = [=](const QString &title) {
        if (!term->get().isEmpty()) term->set("");
        for (int s_i = 0; s_i < guide.size(); ++s_i) {
            auto sec = guide[s_i].toArray();
            QString iid;
            if (sec[0].toString() == title) iid = QString::number(s_i);
            else {
                auto topics = sec[1].toArray();
                for (int j = 0; j < topics.size(); ++j)
                    if (topics[j].toArray()[0].toString() == title) {
                        iid = QString("%1:%2").arg(s_i).arg(j);
                        break;
                    }
            }
            if (iid.isEmpty()) continue;
            for (int i = 0; i < tree->topLevelItemCount(); ++i) {
                auto *top = tree->topLevelItem(i);
                QList<QTreeWidgetItem *> cands{top};
                for (int c = 0; c < top->childCount(); ++c) cands << top->child(c);
                for (auto *it : cands)
                    if (it->data(0, Qt::UserRole).toString() == iid) {
                        top->setExpanded(true);
                        tree->setCurrentItem(it);
                        tree->scrollToItem(it);
                        show(iid);
                        win->raise();
                        win->activateWindow();
                        return;
                    }
            }
        }
    };
    help_goto = go;
    QObject::connect(win, &QObject::destroyed, this, [this]() { help_goto = nullptr; });
    if (!topic.isEmpty()) go(topic);

    auto *foot = new QHBoxLayout;
    frm->addLayout(foot);
    auto *cl = new QLabel(credit);
    QFont cf = cl->font();
    cf.setItalic(true);
    cf.setPointSizeF(std::max(7.0, cf.pointSizeF() - 1));
    cl->setFont(cf);
    foot->addWidget(cl);
    foot->addStretch(1);
    foot->addWidget(pbutton("Close", [win]() { win->close(); }));
    showWindow(win);
    search->setFocus();
}

// ================================================================ books (MPG 2.3.4)
QList<Rec> RadiogramApp::book_rows(const QString &book_id) {
    if (book_id.isEmpty()) return {};
    return book_sorted(db->book_members(book_id));
}

bool RadiogramApp::ready_for_book() {
    if (current_id && !dirty) return true;
    if (!mb::askyesno("Book", "Only saved radiograms can go in a book. Save this radiogram now?")) return false;
    return save() && current_id && !dirty;
}

void RadiogramApp::set_book(qint64 key, const QString &book_id) {
    db->set_book(key, book_id);
    if (current_id && key == *current_id) var("book_id").set(book_id);
}

void RadiogramApp::book_changed() {
    refresh_list(current_id);
    if (book_refresh) book_refresh();
}

QString RadiogramApp::start_book() {
    if (!ready_for_book()) return QString();
    QString bid = val("book_id").trimmed();
    if (bid.isEmpty()) {
        bid = db->new_book_id();
        set_book(*current_id, bid);
        book_changed();
        setStatus("Started book " + bid + " with radiogram #" + val("number"));
    }
    return bid;
}

void RadiogramApp::add_to_book() {
    QString bid = start_book();
    if (bid.isEmpty()) return;
    Rec rec = collect(true);
    for (const auto &k : COLUMNS)
        for (const char *p : {"to_", "rcvd_", "sent_", "orig_", "dlvd_"})
            if (k.startsWith(p)) rec[k] = "";
    rec["handling"] = rec["locked"] = "";
    QList<int> figures;
    static const QRegularExpression num_re("^(SVC ?)?(\\d+)$");
    for (const auto &r : book_rows(bid)) {
        auto m = num_re.match(r.value("number"));
        if (m.hasMatch()) figures << m.captured(2).toInt();
    }
    auto m = num_re.match(rec["number"]);
    if (m.hasMatch()) {
        figures << m.captured(2).toInt();
        rec["number"] = m.captured(1) + QString::number(*std::max_element(figures.begin(), figures.end()) + 1);
    } else {
        rec["number"] = "";
    }
    rec["book_id"] = bid;
    start_fresh(rec, "New radiogram for book " + bid + ": fill in the address, then Save", true);
    if (auto *w = entry("to_name")) w->setFocus();
    book_changed();
}

void RadiogramApp::book_window() {
    QVBoxLayout *frm;
    QDialog *win = popup(this, "book", "Book", &frm);
    if (!win) return;
    auto *head = new QLabel;
    setFontRole(head, "big");
    head->setFont(roleFont("big", mono));
    frm->addWidget(head);
    frm->addWidget(dimLabel("A book is two or more radiograms with parts in common, sent together so the common (fixed) "
                            "parts are sent once (MPG 2.3.4): BOOK OF (#), the fixed parts, then each message's own "
                            "parts starting with NUMBER, and END BOOK. Shown here: the book of the radiogram on the "
                            "form. Booking is optional; send singles when the receiving station asks.",
                            nullptr, 640));
    frm->addSpacing(6);
    QTreeWidget *tree_ = simpleTree({{"No.", 70}, {"To", 220}, {"Check", 70}, {"Date", 80}});
    tree_->setMinimumHeight(QFontMetrics(tree_->font()).lineSpacing() * 10);
    frm->addWidget(tree_, 1);
    auto *plan = new QLabel;
    frm->addSpacing(6);
    frm->addWidget(plan);
    auto *warn = new QLabel;
    warn->setStyleSheet("color: #b00000;");
    frm->addWidget(warn);

    struct State { QString bid; QList<Rec> recs; };
    auto state = std::make_shared<State>();
    auto member_btns = std::make_shared<QList<QPointer<QPushButton>>>();

    // after sending the book: the station log's Sent to for all its radiograms
    QBoxLayout *sent_l;
    frm->addSpacing(8);
    frm->addWidget(group("Sent (after the book is sent)", &sent_l, true));
    auto sv = std::make_shared<QMap<QString, Var *>>();
    for (const auto &[label, key, width] : QList<std::tuple<QString, QString, int>>{
             {"Sent to", "sent_to", 22}, {"Net", "sent_net", 8}, {"Time", "sent_time", 6}, {"Date", "sent_date", 7}}) {
        Var *var = ownedVar(win);
        QLineEdit *w = labeled_entry(sent_l, label, var, width);
        arrl_box_rules(var, w, key);
        (*sv)[key] = var;
        if (key == "sent_date") {
            Var *year = ownedVar(win);
            year_box(w, var, year, []() { return false; });
            (*sv)["sent_year"] = year;
        }
    }
    std::shared_ptr<std::function<void()>> refresh = std::make_shared<std::function<void()>>();
    auto sent_now = [this, sv]() {
        auto [date, hhmm] = now_parts();
        (*sv)["sent_date"]->set(date);
        (*sv)["sent_time"]->set(hhmm);
    };
    auto save_sent = [this, win, sv, state, refresh]() {
        QList<Rec> recs = state->recs;
        if (recs.isEmpty()) return;
        QMap<QString, QString> got;
        for (auto it = sv->begin(); it != sv->end(); ++it) got[it.key()] = arrl_tidy(it.key(), it.value()->get());
        if (got["sent_to"].isEmpty()) {
            mb::showwarning("Book", "Fill in Sent to (the station the book was sent to).", win);
            return;
        }
        bool has_current = false;
        for (const auto &r : recs)
            if (current_id && r.value("crc").toLongLong() == *current_id) has_current = true;
        if (dirty && has_current) {
            if (!mb::askyesno("Book", "The radiogram on the form has unsaved changes. Save it first?", win)) return;
            if (!save()) return;
            recs = book_rows(state->bid);
        }
        QStringList locked, had;
        for (const auto &r : recs) {
            bool lk = !r.value("locked").trimmed().isEmpty();
            if (lk) locked << r.value("number");
            else if (!r.value("sent_to").trimmed().isEmpty()) had << r.value("number");
        }
        if (!had.isEmpty() && !mb::askyesno("Book", "Number(s) " + had.join(", ") +
                                                        " already have Sent to filled in. Replace it?",
                                            win))
            return;
        QStringList dtp;
        for (const auto &x : {got["sent_date"], got["sent_time"]})
            if (!x.isEmpty()) dtp << x;
        int done = 0;
        std::optional<qint64> current = current_id;
        for (const auto &r : recs) {
            if (!r.value("locked").trimmed().isEmpty()) continue;
            Rec rec;
            for (const auto &c : COLUMNS) rec[c] = r.value(c);
            rec["sent_to"] = got["sent_to"];
            rec["sent_net"] = got["sent_net"];
            rec["sent_dt"] = dtp.join(" ");
            rec["sent_year"] = got["sent_date"].isEmpty() ? QString() : got["sent_year"];
            qint64 old = r.value("crc").toLongLong();
            qint64 key = db->store(rec, old);
            if (current && old == *current) {
                current_id = key;
                fill_form(*db->get(key));
            }
            ++done;
        }
        refresh_list(current_id);
        (*refresh)();
        QString note = locked.isEmpty() ? QString() : "\n\nLocked, left as they were: " + locked.join(", ");
        mb::showinfo("Book", QString("Sent to %1 saved on %2 radiogram(s) of book %3.%4")
                                 .arg(got["sent_to"])
                                 .arg(done)
                                 .arg(state->bid, note),
                     win);
    };
    {
        QPushButton *b1, *b2;
        nowBox(sent_l, "Now", sent_now, &b1);
        nowBox(sent_l, "Save", save_sent, &b2);
        *member_btns << b1 << b2;
        sent_l->addStretch(1);
    }

    *refresh = [this, win, tree_, head, plan, warn, state, member_btns]() {
        QString bid = val("book_id").trimmed();
        QList<Rec> recs = book_rows(bid);
        state->bid = bid;
        state->recs = recs;
        tree_->clear();
        for (const auto &r : recs) {
            auto *it = new QTreeWidgetItem(QStringList{r.value("number"), r.value("to_name"), r.value("check_text"),
                                                       r.value("date_filed")});
            it->setData(0, Qt::UserRole, r.value("crc").toLongLong());
            tree_->addTopLevelItem(it);
            if (current_id && r.value("crc").toLongLong() == *current_id) {
                tree_->setCurrentItem(it);
                it->setSelected(true);
            }
        }
        if (!bid.isEmpty()) {
            QString note = dirty ? "   (save the form to include its changes)" : "";
            head->setText(QString("Book %1: %2 radiogram(s)%3").arg(bid).arg(recs.size()).arg(note));
            setWrapped(plan, recs.isEmpty() ? QString() : book_summary(recs), 640);
            QStringList ps;
            for (const auto &p : book_problems(recs)) ps << "- " + p;
            setWrapped(warn, ps.join("\n"), 640);
        } else {
            head->setText("This radiogram is not in a book");
            setWrapped(plan, "Start Book puts it in a new book; Add to Book also starts the next message of the book "
                          "(same preamble, text and signature, next number, empty address).", 640);
            setWrapped(warn, "", 640);
        }
        for (auto &b : *member_btns)
            if (b) b->setEnabled(!bid.isEmpty());
    };
    auto selected = [tree_]() -> std::optional<qint64> {
        auto sel = tree_->selectedItems();
        if (sel.isEmpty()) return std::nullopt;
        return sel[0]->data(0, Qt::UserRole).toLongLong();
    };
    auto add_existing = [this, state, win]() {
        if (!state->bid.isEmpty()) pick_for_book(state->bid, win);
    };
    auto remove = [this, selected, win]() {
        auto key = selected();
        if (!key) {
            mb::showinfo("Book", "Select a radiogram of the book first.", win);
            return;
        }
        set_book(*key, "");
        book_changed();
    };
    auto open_selected = [this, selected]() {
        auto key = selected();
        if (key && (!current_id || *key != *current_id) && confirm_discard()) {
            load(*key);
            if (tree_has(*key)) select_row(*key);
        }
    };
    auto unbook = [this, state, win]() {
        if (!state->bid.isEmpty() &&
            mb::askyesno("Book", QString("Take all %1 radiograms out of book %2? (The radiograms are kept.)")
                                     .arg(state->recs.size())
                                     .arg(state->bid),
                         win)) {
            for (const auto &r : state->recs) set_book(r.value("crc").toLongLong(), "");
            book_changed();
        }
    };
    auto ready = [state, win]() -> std::optional<QList<Rec>> {
        if (state->recs.size() < 2) {
            mb::showinfo("Book", "A book needs two or more saved radiograms.", win);
            return std::nullopt;
        }
        QStringList problems = book_problems(state->recs);
        if (!problems.isEmpty() && !mb::askyesno("Book", problems.join("\n\n") + "\n\nUse the book anyway?", win))
            return std::nullopt;
        return state->recs;
    };
    auto as_text = [this, ready, state]() {
        auto recs = ready();
        if (recs) new TextWindow(this, "Book " + state->bid + " Text", book_text(*recs, state->bid), PREVIEW_WIDTH);
    };
    auto as_voice = [this, ready, state]() {
        auto recs = ready();
        if (!recs) return;
        QList<Rec> rs = *recs;
        new VoiceWindow(this, Rec(), [rs](const Rec &, const QString &e) { return voice_book_text(rs, e); },
                        "Send by Voice - Book " + state->bid);
    };
    QHBoxLayout *rows[2] = {new QHBoxLayout, new QHBoxLayout};
    frm->addSpacing(6);
    frm->addLayout(rows[0]);
    frm->addSpacing(6);
    frm->addLayout(rows[1]);
    struct B { QString text; std::function<void()> cmd; bool member; int where; };
    QList<B> bs = {{"Start Book", [this, refresh]() {
                        start_book();
                        (*refresh)();
                    },
                    false, 0},
                   {"Add to Book", [this]() { add_to_book(); }, false, 0},
                   {"Add Radiograms...", add_existing, true, 0},
                   {"Remove from Book", remove, true, 0},
                   {"Open", open_selected, true, 0},
                   {"Book Text", as_text, true, 1},
                   {"Send Book by Voice", as_voice, true, 1},
                   {"Unbook All", unbook, true, 1},
                   {"Instructions", [this]() { show_help("10. Books"); }, false, 1},
                   {"Close", [win]() { win->close(); }, false, 1}};
    for (const auto &b : bs) {
        auto *pb = pbutton(b.text, b.cmd);
        rows[b.where]->addWidget(pb);
        if (b.member) *member_btns << pb;
    }
    rows[0]->addStretch(1);
    rows[1]->addStretch(1);
    QObject::connect(tree_, &QTreeWidget::itemDoubleClicked, win, [open_selected](QTreeWidgetItem *, int) { open_selected(); });
    book_refresh = [refresh]() { (*refresh)(); };
    QObject::connect(win, &QObject::destroyed, this, [this]() { book_refresh = nullptr; });
    (*refresh)();
    showWindow(win);
}

void RadiogramApp::pick_for_book(const QString &bid, QWidget *parent) {
    auto *win = new QDialog(parent);
    win->setAttribute(Qt::WA_DeleteOnClose);
    win->setWindowTitle("Add Radiograms to Book " + bid);
    auto *frm = new QVBoxLayout(win);
    frm->setContentsMargins(10, 10, 10, 10);
    frm->addWidget(dimLabel("Radiograms not in a book. Ctrl+click or Shift+click to choose several, then Add."));
    frm->addSpacing(6);
    QTreeWidget *t = simpleTree({{"No.", 70}, {"To", 200}, {"Check", 60}, {"Place", 140}, {"Date", 70}}, true);
    t->setMinimumHeight(QFontMetrics(t->font()).lineSpacing() * 14);
    frm->addWidget(t, 1);
    QList<Rec> free;
    for (const auto &x : db->list(""))
        if (x.value("book_id").isEmpty()) free << x;
    for (const auto &r : book_sorted(free)) {
        auto *it = new QTreeWidgetItem(QStringList{r.value("number"), r.value("to_name"), r.value("check_text"),
                                                   r.value("place_origin"), r.value("date_filed")});
        it->setData(0, Qt::UserRole, r.value("crc").toLongLong());
        t->addTopLevelItem(it);
    }
    auto *btns = new QHBoxLayout;
    frm->addSpacing(8);
    frm->addLayout(btns);
    btns->addWidget(pbutton("Add", [this, t, bid, win]() {
        for (auto *it : t->selectedItems()) set_book(it->data(0, Qt::UserRole).toLongLong(), bid);
        win->close();
        book_changed();
    }));
    btns->addWidget(pbutton("Cancel", [win]() { win->close(); }));
    btns->addStretch(1);
    showWindow(win);
}

// ---------------------------------------------------------------- Receive Book
void RadiogramApp::receive_book() {
    QVBoxLayout *outer;
    QDialog *win = popup(this, "receive_book", "Receive Book", &outer);
    if (!win) return;
    outer->setContentsMargins(0, 0, 0, 0);
    auto *sa = new QScrollArea;
    sa->setWidgetResizable(true);
    sa->setFrameShape(QFrame::NoFrame);
    outer->addWidget(sa);
    auto *body = new QWidget;
    sa->setWidget(body);
    auto *frm = new QVBoxLayout(body);
    frm->setContentsMargins(10, 10, 10, 10);
    frm->setSpacing(6);
    auto *title = new QLabel("Receive Book");
    setFontRole(title, "big");
    title->setFont(roleFont("big", mono));
    frm->addWidget(title);

    auto fv = std::make_shared<QMap<QString, Var *>>();   // the fixed boxes and the station log
    auto entry_ = [win](QBoxLayout *row, const QString &label, const QString &key, int width, QMap<QString, Var *> &store) {
        Var *var = ownedVar(win);
        QLineEdit *w = labeled_entry(row, label, var, width);
        arrl_box_rules(var, w, key);
        store[key] = var;
        QString yk = key == "date_filed" ? "date_filed_year" : key == "rcvd_date" ? "rcvd_year" : QString();
        if (!yk.isEmpty()) {
            Var *year = ownedVar(win);
            year_box(w, var, year, []() { return false; });
            store[yk] = year;
        }
        return w;
    };
    auto to_box = [](QLineEdit *w) {
        w->setFocus();
        w->setCursorPosition(w->text().size());
    };
    struct Opts { QWidget *frame; Var *auto_, *arl_; QCheckBox *a_cb, *r_cb; QVBoxLayout *lay; };
    auto check_opts = [this, win](QBoxLayout *parent) {
        auto *opts = new QWidget;
        auto *ol = new QVBoxLayout(opts);
        ol->setContentsMargins(6, 2, 4, 2);
        ol->setSpacing(0);
        Var *auto_ = ownedVar(win, "0"), *arl_ = ownedVar(win, "0");
        auto *a_cb = new QCheckBox("Auto Check");
        a_cb->setFocusPolicy(Qt::NoFocus);
        auto *r_cb = new QCheckBox("ARL");
        r_cb->setFocusPolicy(Qt::NoFocus);
        ol->addWidget(a_cb);
        ol->addWidget(r_cb);
        new HoverPanel(r_cb, [this]() { return arl_panel_content(); });
        parent->addWidget(opts, 0, Qt::AlignBottom);
        return Opts{opts, auto_, arl_, a_cb, r_cb, ol};
    };

    // ---- fixed parts
    QBoxLayout *fixed;
    frm->addWidget(group("Fixed parts (sent once)", &fixed));
    auto *row1 = hrow(fixed);
    QLineEdit *prec_w = entry_(row1, "Precedence", "precedence", 18, *fv);
    tip(prec_w, precedence_tip());
    QLineEdit *hx_w = entry_(row1, "HX code", "hx_code", 21, *fv);
    tip(hx_w, hx_tip());
    entry_(row1, "Station of origin", "station_origin", 10, *fv);
    entry_(row1, "Check", "check_text", 7, *fv);
    entry_(row1, "Place of origin", "place_origin", 24, *fv);
    entry_(row1, "Time filed", "time_filed", 7, *fv);
    entry_(row1, "Date", "date_filed", 6, *fv);
    auto fill_now_ = [this, fv](const QString &dk, const QString &tk) {
        auto [date, hhmm] = now_parts();
        (*fv)[dk]->set(date);
        (*fv)[tk]->set(hhmm);
    };
    nowBox(row1, "Now", [fill_now_]() { fill_now_("date_filed", "time_filed"); });
    Opts f = check_opts(row1);
    row1->addStretch(1);

    QBoxLayout *txt_l;
    QGroupBox *txt = group("Message text (fixed)", &txt_l);
    fixed->addWidget(txt);
    Var *fixed_msg = ownedVar(win, "1");
    Var *exc = ownedVar(win, "");
    auto *f_count = new QLabel("Words: 0");
    auto fixed_link = std::make_shared<CheckLink *>(nullptr);
    auto fixed_sig = std::make_shared<QLineEdit *>(nullptr);
    struct Msg { QWidget *frame; QMap<QString, Var *> v; WordGrid *grid; CheckLink *link; std::function<void()> show_own; };
    auto messages = std::make_shared<QList<std::shared_ptr<Msg>>>();
    auto set_limits = std::make_shared<std::function<void()>>();
    auto *f_grid = new WordGrid(
        nullptr, [fixed_link]() { (*fixed_link)->update(); }, mono,
        [win]() {
            mb::showinfo("Receive Book", QString("A message text is limited to %1 words unless Precedence is EMERGENCY "
                                                 "or Exception is ticked.")
                                             .arg(WORD_LIMIT),
                         win);
        },
        [fixed_sig, to_box]() { to_box(*fixed_sig); }, [fixed_link]() { (*fixed_link)->update(); });
    txt_l->addWidget(f_grid, 0, Qt::AlignHCenter);
    *fixed_link = new CheckLink((*fv)["check_text"], f_grid, f.auto_, f.arl_, f_count);
    QObject::connect(win, &QObject::destroyed, [fixed_link]() { delete *fixed_link; });
    f.auto_->bind(f.a_cb, "1", "0", [fixed_link]() { (*fixed_link)->update(); });
    f.arl_->bind(f.r_cb, "1", "0", [fixed_link]() { (*fixed_link)->arl_clicked(); });
    {
        auto *tools = hrow(txt_l);
        tools->addWidget(f_count);
        tools->addStretch(1);
        auto *ecb = new QCheckBox("Exception");
        ecb->setFocusPolicy(Qt::NoFocus);
        exc->bind(ecb, "X", "", [set_limits]() { (*set_limits)(); });
        tools->addWidget(ecb);
    }
    auto *sig = hrow(fixed);
    *fixed_sig = entry_(sig, "Signature", "signature", 40, *fv);
    entry_(sig, "Op Note (reply, optional)", "sig_op_note", 30, *fv);
    sig->addStretch(1);

    // ---- station log
    QBoxLayout *log;
    frm->addWidget(group("Station log (all the messages)", &log));
    auto *lrow = hrow(log);
    entry_(lrow, "Rec'd from", "rcvd_from", 22, *fv);
    entry_(lrow, "Net", "rcvd_net", 8, *fv);
    entry_(lrow, "Time", "rcvd_time", 6, *fv);
    entry_(lrow, "Date", "rcvd_date", 7, *fv);
    nowBox(lrow, "Now", [fill_now_]() { fill_now_("rcvd_date", "rcvd_time"); });
    lrow->addStretch(1);

    // ---- the messages: one tab each
    QBoxLayout *msgs;
    frm->addWidget(group("Messages (one tab each, in the order sent)", &msgs));
    auto *top = hrow(msgs);
    top->addWidget(new QLabel("Book of"));
    auto *count = new QSpinBox;
    count->setRange(2, 30);
    count->setValue(3);
    top->addSpacing(4);
    top->addWidget(count);
    top->addSpacing(4);
    auto *nb_ = new QTabWidget;
    msgs->addSpacing(4);
    msgs->addWidget(nb_);

    auto show_fixed_text = [txt, fixed_msg, messages, sa]() {
        txt->setVisible(fixed_msg->getBool());
        for (auto &m : *messages) m->show_own();
    };
    auto tab_title = [nb_, messages](Msg *m) {
        QString num = m->v["number"]->get().trimmed();
        int i = nb_->indexOf(m->frame);
        int pos = 0;
        for (int k = 0; k < messages->size(); ++k)
            if ((*messages)[k].get() == m) pos = k;
        if (i >= 0) nb_->setTabText(i, num.isEmpty() ? QString("Message %1").arg(pos + 1) : "No. " + num);
    };
    *set_limits = [fv, exc, f_grid, messages]() {
        bool limited = !is_emergency(norm_precedence((*fv)["precedence"]->get())) && exc->get().isEmpty();
        f_grid->set_limit(limited);
        for (auto &m : *messages) m->grid->set_limit(limited);
    };
    auto add_message = [=]() {
        auto m = std::make_shared<Msg>();
        auto *page = new QWidget;
        m->frame = page;
        auto *pl = new QVBoxLayout(page);
        pl->setContentsMargins(4, 4, 4, 4);
        auto *r1 = hrow(pl);
        entry_(r1, "Number", "number", 7, m->v);
        entry_(r1, "Check (blank = fixed)", "check_text", 7, m->v);
        Opts o = check_opts(r1);
        r1->addSpacing(6);
        r1->addWidget(dimLabel("  NUMBER and the parts sent with this message"), 0, Qt::AlignBottom);
        r1->addStretch(1);
        QBoxLayout *addr_l;
        pl->addWidget(group("To (address)", &addr_l));
        auto *g = new QGridLayout;
        g->setVerticalSpacing(2);
        g->setColumnStretch(2, 1); // keep each box right beside its label
        addr_l->addLayout(g);
        int r = 0;
        for (const auto &[lbl, key, w] : QList<std::tuple<QString, QString, int>>{{"Name", "to_name", 40},
                                                                                  {"Street", "to_street", 40},
                                                                                  {"City, State, ZIP", "to_city", 40},
                                                                                  {"Telephone", "to_phone", 16},
                                                                                  {"Email", "to_email", 40}}) {
            auto *l = new QLabel(lbl);
            l->setMinimumWidth(QFontMetrics(l->font()).horizontalAdvance('0') * 16);
            g->addWidget(l, r, 0);
            Var *var = ownedVar(win);
            auto *ent = new QLineEdit;
            setCharsWidth(ent, w);
            var->bind(ent);
            g->addWidget(ent, r, 1, Qt::AlignLeft);
            arrl_box_rules(var, ent, key);
            m->v[key] = var;
            if (key == "to_city") {
                auto *zl = new QLabel;
                zl->setStyleSheet("color: #c00000;");
                g->addWidget(zl, r, 2);
                onFocusOut(ent, [var, zl]() { zl->setText(zip_problem(var->get())); });
            }
            ++r;
        }
        auto *hnd = hrow(pl);
        entry_(hnd, "Op Note (delivery, optional)", "handling", 40, m->v);
        hnd->addStretch(1);
        QBoxLayout *mt_l;
        QGroupBox *mt = group("Message text (leave blank for the fixed text)", &mt_l);
        pl->addWidget(mt);
        auto *m_count = new QLabel("Words: 0");
        Msg *mp = m.get();
        auto sigp = std::make_shared<QLineEdit *>(nullptr);
        auto *grid = new WordGrid(
            nullptr, [mp]() { mp->link->update(); }, mono, nullptr, [sigp, to_box]() { to_box(*sigp); },
            [mp]() { mp->link->update(); });
        mt_l->addWidget(grid, 0, Qt::AlignHCenter);
        mt_l->addWidget(m_count);
        m->grid = grid;
        m->link = new CheckLink(m->v["check_text"], grid, o.auto_, o.arl_, m_count);
        o.auto_->bind(o.a_cb, "1", "0", [mp]() { mp->link->update(); });
        o.arl_->bind(o.r_cb, "1", "0", [mp]() { mp->link->arl_clicked(); });
        auto *sgw = new QWidget;
        auto *sg = new QHBoxLayout(sgw);
        sg->setContentsMargins(0, 0, 0, 0);
        *sigp = entry_(sg, "Signature (blank = fixed)", "signature", 40, m->v);
        sg->addStretch(1);
        pl->addWidget(sgw);
        pl->addStretch(1);
        m->show_own = [mt, sgw, fixed_msg]() {
            mt->setVisible(!fixed_msg->getBool());
            sgw->setVisible(!fixed_msg->getBool());
        };
        m->show_own();
        nb_->addTab(page, "");
        *messages << m;
        m->v["number"]->trace([tab_title, mp]() { tab_title(mp); });
        tab_title(mp);
        (*set_limits)();
    };
    QObject::connect(win, &QObject::destroyed, [messages]() {
        for (auto &m : *messages) delete m->link;
    });
    auto building = std::make_shared<bool>(false);
    auto build = [=]() {
        if (*building) return;
        *building = true;
        int n = std::max(2, std::min(30, count->value()));
        while (messages->size() < n) add_message();
        while (messages->size() > n) {
            auto m = messages->last();
            bool any = m->grid->count() > 0;
            for (auto *vv : m->v)
                if (!vv->get().trimmed().isEmpty()) any = true;
            if (any && !mb::askyesno("Receive Book", "The last message has something in it. Remove it?", win)) {
                QSignalBlocker b(count);
                count->setValue(messages->size());
                break;
            }
            messages->removeLast();
            nb_->removeTab(nb_->indexOf(m->frame));
            delete m->link;
            m->link = nullptr;
            m->frame->deleteLater();
        }
        show_fixed_text();
        *building = false;
    };
    (*fv)["precedence"]->trace([set_limits]() { (*set_limits)(); });
    QObject::connect(count, &QSpinBox::valueChanged, win, [build](int) { build(); });
    top->addWidget(pbutton("Set", build));
    top->addStretch(1);
    auto *f_cb = new QCheckBox("Fixed Message");
    f_cb->setFocusPolicy(Qt::NoFocus);
    fixed_msg->bind(f_cb, "1", "0", show_fixed_text);
    f.lay->addWidget(f_cb);
    tip(f_cb, "Ticked: every message has the fixed text and signature (Message text (fixed) is open). Untick to copy a "
              "text and signature for each message in its own tab.");
    build();
    show_fixed_text();

    auto save_ = [=]() {
        f_grid->settle_all();
        for (auto &m : *messages) m->grid->settle_all();
        QMap<QString, QString> fixed_rec;
        for (auto it = fv->begin(); it != fv->end(); ++it) fixed_rec[it.key()] = arrl_tidy(it.key(), it.value()->get());
        QString fixed_body = text_words(f_grid).join(" ");
        QString prec = fixed_rec["precedence"];
        if (!PRECEDENCES.contains(prec)) {
            mb::showwarning("Receive Book", "Precedence must be R, C, W, P or EMERGENCY (TEST in front for an "
                                            "exercise).",
                            win);
            return;
        }
        auto [codes, values] = hx_box_store(fixed_rec["hx_code"]);
        QStringList dtp;
        for (const auto &x : {fixed_rec["rcvd_date"], fixed_rec["rcvd_time"]})
            if (!x.isEmpty()) dtp << x;
        QList<Rec> recs;
        QStringList missing;
        int i = 0;
        for (auto &m : *messages) {
            ++i;
            QMap<QString, QString> own;
            for (auto it = m->v.begin(); it != m->v.end(); ++it) own[it.key()] = arrl_tidy(it.key(), it.value()->get());
            QString bodyt = text_words(m->grid).join(" ");
            if (fixed_msg->getBool()) {
                bodyt = "";
                own["signature"] = "";
            }
            bool any = !bodyt.isEmpty();
            for (const auto &x : own)
                if (!x.isEmpty()) any = true;
            if (!any) continue;
            Rec rec = blank_record();
            rec["precedence"] = prec;
            rec["hx_code"] = codes;
            rec["hx_value"] = values;
            for (const char *k : {"station_origin", "place_origin", "time_filed", "date_filed", "sig_op_note",
                                  "rcvd_from", "rcvd_net", "date_filed_year", "rcvd_year"})
                rec[k] = fixed_rec[k];
            rec["exception"] = exc->get();
            rec["rcvd_dt"] = dtp.join(" ");
            for (auto it = own.begin(); it != own.end(); ++it) rec[it.key()] = it.value();
            rec["body"] = fixed_msg->getBool() ? fixed_body : bodyt;
            rec["signature"] = !own["signature"].isEmpty() ? own["signature"] : fixed_rec["signature"];
            QStringList words = split(rec["body"]);
            rec["check_text"] = !own["check_text"].isEmpty()       ? own["check_text"]
                                : !fixed_rec["check_text"].isEmpty() ? fixed_rec["check_text"]
                                                                     : expected_check(rec["body"], words.contains("ARL") ? "ARL" : "");
            QStringList lack;
            for (const auto &[k, t] : QList<QPair<QString, QString>>{{"number", "Number"}, {"to_name", "To name"}, {"body", "Text"}})
                if (rec[k].isEmpty()) lack << t;
            if (!lack.isEmpty()) missing << QString("Message %1: no %2").arg(i).arg(lack.join(", "));
            recs << rec;
        }
        if (!missing.isEmpty()) {
            mb::showwarning("Receive Book", missing.join("\n"), win);
            return;
        }
        if (recs.size() < 2) {
            mb::showwarning("Receive Book", "A book needs two or more messages.", win);
            return;
        }
        QStringList problems = book_problems(recs);
        if (!problems.isEmpty() && !mb::askyesno("Receive Book", problems.join("\n\n") + "\n\nSave anyway?", win)) return;
        QString bid = db->new_book_id();
        std::optional<qint64> first;
        int same = 0;
        for (auto &rec : recs) {
            rec["book_id"] = bid;
            qint64 key = Database::crc_of(rec);
            if (db->get(key)) {
                ++same;
                db->set_book(key, bid);
            } else {
                key = db->store(rec);
            }
            if (!first) first = key;
        }
        win->close();
        refresh_list(current_id);
        QString note = same ? QString(" (%1 were already saved)").arg(same) : QString();
        mb::showinfo("Receive Book", QString("Saved %1 radiograms as book %2%3.").arg(recs.size()).arg(bid, note));
        if (confirm_discard()) {
            load(*first);
            if (tree_has(*first)) select_row(*first);
        }
    };
    auto *btns = new QHBoxLayout;
    frm->addSpacing(8);
    frm->addLayout(btns);
    btns->addWidget(pbutton("Save", save_));
    btns->addWidget(pbutton("Cancel", [win]() { win->close(); }));
    btns->addSpacing(14);
    btns->addWidget(pbutton("Instructions", [this]() { show_help("Receive a book"); }));
    btns->addStretch(1);
    frm->addStretch(1);
    QRect scr = screen() ? screen()->availableGeometry() : QRect(0, 0, 1600, 1000);
    QSize want = body->sizeHint() + QSize(30, 20);
    win->resize(std::min(want.width(), scr.width() - 40), std::min(want.height(), scr.height() - 160));
    showWindow(win);
}
