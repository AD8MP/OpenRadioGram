// Nets tab: see nets.h.
#include "nets.h"
#include "app.h"
#include "consts.h"
#include "core.h"
#include "pdf.h"
#include "map.h"
#include <QApplication>
#include <QCompleter>
#include <QDateEdit>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QMessageBox>
#include <QSpinBox>
#include <QStringListModel>
#include <QUrl>
#include <QJsonDocument>
#include <QProcess>
#include <QStandardPaths>
#include <QTextBrowser>
#ifdef Q_OS_WIN
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <urlmon.h>
#endif
#include <QCheckBox>
#include <QComboBox>
#include <QDate>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QActionGroup>
#include <QMenu>
#include <climits>
#include <QPageLayout>
#include <QPageSize>
#include <QPdfWriter>
#include <QPainter>
#include <QTextDocument>
#include <QTextStream>
#include <QDateTime>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSplitter>
#include <QTableWidget>
#include <QTimeZone>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>
#include <memory>

namespace nets {
static const QStringList DAY_NAMES = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
// short names for the Zone box, and the Options > Time Zone entry each stands for
static const QList<QPair<QString, QString>> ZONES = {
    {"UTC", "UTC"},
    {"Atlantic", "Atlantic (UTC-4)"},
    {"Eastern", "Eastern (UTC-5)"},
    {"Central", "Central (UTC-6)"},
    {"Mountain", "Mountain (UTC-7)"},
    {"Arizona", "Arizona (UTC-7, no daylight time)"},
    {"Pacific", "Pacific (UTC-8)"},
    {"Alaska", "Alaska (UTC-9)"},
    {"Hawaii", "Hawaii (UTC-10, no daylight time)"},
};
// a region and what it covers, for the Region box: NTS region number first, then its area
static const QList<QPair<QString, QString>> REGIONS = {
    {"1RN / EAN", "First Region: CT MA ME NH RI VT"},
    {"2RN / EAN", "Second Region: NJ NY (also takes Eastern Canada traffic since ECN closed)"},
    {"3RN / EAN", "Third Region: DE DC MD PA"},
    {"4RN / EAN", "Fourth Region: FL GA NC PR SC VA VI"},
    {"5RN / CAN", "Fifth Region: AL AR LA MS OK TN TX"},
    {"6RN / WAN", "Sixth Region: CA HI NV"},
    {"7RN / WAN", "Seventh Region: AK ID MT OR WA AB BC"},
    {"8RN / EAN", "Eighth Region: MI OH WV"},
    {"9RN / CAN", "Ninth Region: IL IN KY WI"},
    {"10RN / CAN", "Tenth Region (TEN): IA KS MN MO ND NE SD MB SK"},
    {"11RN / EAN", "Eleventh Region, Eastern Canada (ECN): ON QC NB NS PE NL. ECN no longer meets; "
                   "its section nets connect through 2RN"},
    {"12RN / WAN", "Twelfth Region (TWN): AZ CO NM UT WY"},
    {"EAN", "Eastern Area Net"},
    {"CAN", "Central Area Net"},
    {"WAN", "Western Area Net"},
    {"IATN", "International / interarea traffic network"},
    {"Independent", "Not part of a region"},
};

// older region names (1.65 - 1.67) and the NTS short names, to today's "xRN / Area"
static QString canon_region(const QString &r) {
    static const QMap<QString, QString> old = {
        {"EAN/1RN", "1RN / EAN"}, {"EAN/2RN", "2RN / EAN"},  {"EAN/3RN", "3RN / EAN"}, {"EAN/4RN", "4RN / EAN"},
        {"CAN/5RN", "5RN / CAN"}, {"WAN/6RN", "6RN / WAN"},  {"WAN/7RN", "7RN / WAN"}, {"EAN/8RN", "8RN / EAN"},
        {"CAN/9RN", "9RN / CAN"}, {"CAN/TEN", "10RN / CAN"}, {"TEN", "10RN / CAN"},   {"EAN/ECN", "11RN / EAN"},
        {"ECN", "11RN / EAN"},    {"WAN/TWN", "12RN / WAN"}, {"TWN", "12RN / WAN"},
    };
    QString t = r.trimmed();
    if (old.contains(t.toUpper())) return old.value(t.toUpper());
    static const QRegularExpression rn("^(\\d{1,2})RN$", QRegularExpression::CaseInsensitiveOption);
    if (auto m = rn.match(t); m.hasMatch())
        for (const auto &x : REGIONS)
            if (x.first.startsWith(m.captured(1) + "RN ")) return x.first;
    return t;
}

// sort order: regions 1-12 by number, then the area nets, then anything else
static int region_key(const QString &r) {
    static const QRegularExpression rn("^(\\d{1,2})RN\\b");
    if (auto m = rn.match(r); m.hasMatch()) return m.captured(1).toInt();
    for (int i = 0; i < REGIONS.size(); ++i)
        if (REGIONS[i].first.compare(r, Qt::CaseInsensitive) == 0) return 100 + i;
    return r.isEmpty() ? 1000 : 500;
}

int days_mask(const QString &text) {
    QString t = text.trimmed().toUpper();
    if (t.isEmpty()) return 0;
    if (t.contains("DAILY") || t.contains("EVERY DAY")) return 127;
    auto idx = [](const QString &w) -> int {
        static const QStringList full = {"SUNDAY", "MONDAY", "TUESDAY", "WEDNESDAY", "THURSDAY", "FRIDAY", "SATURDAY"};
        for (int i = 0; i < 7; ++i)
            if (w == DAY_NAMES[i].toUpper() || w == full[i] || (w.size() >= 3 && full[i].startsWith(w))) return i;
        return -1;
    };
    int mask = 0;
    static const QRegularExpression sep("[\\s,/;&]+");
    for (const QString &part : t.split(sep, Qt::SkipEmptyParts)) {
        QStringList ends = part.split('-');
        if (ends.size() == 2) {
            int a = idx(ends[0]), b = idx(ends[1]);
            if (a < 0 || b < 0) continue;
            for (int i = a;; i = (i + 1) % 7) {
                mask |= 1 << i;
                if (i == b) break;
            }
        } else if (int i = idx(part); i >= 0) {
            mask |= 1 << i;
        }
    }
    return mask;
}

QString days_text(int mask) {
    if (mask == 127) return "Daily";
    if (mask == 0b0111110) return "Mon-Fri";
    if (mask == 0b1111110) return "Mon-Sat";
    if (mask == 0b1000001) return "Sat Sun";
    QStringList l;
    for (int i = 0; i < 7; ++i)
        if (mask & (1 << i)) l << DAY_NAMES[i];
    return l.join(' ');
}

static QString full_zone(const QString &label) {
    for (const auto &z : ZONES)
        if (z.first == label) return z.second;
    return QString();
}

// The zone of the computer's "local" time, as a short name (for times saved as 1915L).
static QString local_label(const QString &opt_zone) {
    for (const auto &z : ZONES)
        if (z.second == opt_zone) return z.first;
    int h = QTimeZone::systemTimeZone().standardTimeOffset(QDateTime::currentDateTime()) / 3600;
    static const QMap<int, QString> by_hours = {{0, "UTC"},     {-4, "Atlantic"}, {-5, "Eastern"}, {-6, "Central"},
                                                {-7, "Mountain"}, {-8, "Pacific"}, {-9, "Alaska"},  {-10, "Hawaii"}};
    return by_hours.value(h, "Eastern");
}

QString zone_label(const QString &stored) {
    QString s = stored.trimmed();
    for (const auto &z : ZONES)
        if (s.compare(z.first, Qt::CaseInsensitive) == 0 || s == z.second) return z.first;
    static const QMap<QString, QString> abbr = {{"Z", "UTC"},       {"ET", "Eastern"},  {"EST", "Eastern"}, {"EDT", "Eastern"},
                                                {"CT", "Central"},  {"CST", "Central"}, {"CDT", "Central"}, {"MT", "Mountain"},
                                                {"MST", "Mountain"}, {"MDT", "Mountain"}, {"PT", "Pacific"}, {"PST", "Pacific"},
                                                {"PDT", "Pacific"}, {"AKT", "Alaska"}, {"HT", "Hawaii"},  {"HST", "Hawaii"}};
    return abbr.value(s.toUpper());
}

// seconds to add to UTC to get the time in `label` today
static int offset_secs(const QString &label) {
    if (label == "UTC") return 0;
    QString full = full_zone(label);
    QDateTime u = QDateTime::currentDateTimeUtc();
    if (full.isEmpty()) return QDateTime::currentDateTime().offsetFromUtc();
    QDateTime local = zone_now(full, u).first;
    QDateTime naive_u(u.date(), u.time(), QTimeZone::utc());
    return int(naive_u.secsTo(local) / 60) * 60;
}

int utc_minutes(const QString &hhmm, const QString &zone) {
    static const QRegularExpression re("^(\\d{2})(\\d{2})$");
    auto m = re.match(hhmm);
    if (!m.hasMatch() || zone.isEmpty()) return -1;
    int mins = m.captured(1).toInt() * 60 + m.captured(2).toInt();
    return ((mins - offset_secs(zone) / 60) % 1440 + 1440) % 1440;
}

// "7:30 pm", "1930", "19:30", "730" -> "1930"; "" when it can't be read
static QString parse_time(const QString &text) {
    QString t = text.trimmed().toUpper().remove(' ');
    if (t.isEmpty()) return QString();
    static const QRegularExpression re("^(\\d{1,2}):?(\\d{2})(AM|PM|A|P)?$");
    auto m = re.match(t);
    if (!m.hasMatch()) return QString();
    int h = m.captured(1).toInt(), mi = m.captured(2).toInt();
    QString ap = m.captured(3);
    if (!ap.isEmpty()) {
        if (h < 1 || h > 12) return QString();
        if (ap.startsWith('P') && h != 12) h += 12;
        if (ap.startsWith('A') && h == 12) h = 0;
    }
    if (h > 23 || mi > 59) return QString();
    return QString("%1%2").arg(h, 2, 10, QChar('0')).arg(mi, 2, 10, QChar('0'));
}

static double first_freq(const QString &f) {
    static const QRegularExpression re("(\\d+(?:\\.\\d+)?)");
    auto m = re.match(f);
    return m.hasMatch() ? m.captured(1).toDouble() : 0;
}
} // namespace nets

using namespace nets;

namespace {
// sorts by a number kept with the cell rather than by its text
class NumItem : public QTableWidgetItem {
public:
    NumItem(const QString &text, double v) : QTableWidgetItem(text) { setData(Qt::UserRole, v); }
    bool operator<(const QTableWidgetItem &o) const override {
        return data(Qt::UserRole).toDouble() < o.data(Qt::UserRole).toDouble();
    }
};

struct NetsTab {
    RadiogramApp *app;
    QTableWidget *table = nullptr;
    QLineEdit *find = nullptr;
    QComboBox *f_region = nullptr, *f_mode = nullptr, *f_day = nullptr, *f_when = nullptr;
    QCheckBox *f_star = nullptr;
    QLabel *count = nullptr, *legend = nullptr;
    QMap<qint64, QDateTime> reminded;   // net id -> when its last reminder was shown
    QStringListModel *net_names = nullptr;   // Station log Net boxes offer these
    QTimer timer;
    // the form
    QComboBox *region = nullptr, *state = nullptr, *mode = nullptr, *zone = nullptr, *status = nullptr;
    QLineEdit *name = nullptr, *abbrev = nullptr, *freq = nullptr, *time = nullptr, *contacted = nullptr,
              *source = nullptr, *link = nullptr;
    QLabel *your_time = nullptr, *log_info = nullptr;
    QCheckBox *star = nullptr;
    QPushButton *b_log = nullptr, *b_history = nullptr;
    QCheckBox *daily = nullptr;
    QList<QCheckBox *> day_boxes;
    QPlainTextEdit *notes = nullptr;
    std::optional<qint64> current;
    QList<Rec> rows;
    bool loading = false, dirty = false;

    Database *db() { return app->db.get(); }

    QString user_zone_abbrev() { return zone_now(app->time_zone_setting()).second; }
    int user_offset_secs() {
        QString z = app->time_zone_setting();
        for (const auto &p : ZONES)
            if (p.second == z) return offset_secs(p.first);
        return QDateTime::currentDateTime().offsetFromUtc();
    }
    // "1915 EST", with a note when it falls on another day than the net's own
    QString your_time_text(const Rec &r, int *sort_key = nullptr) {
        QString hhmm = r.value("times"), z = r.value("zone");
        int u = utc_minutes(hhmm, z);
        if (sort_key) *sort_key = u < 0 ? 99999 : 0;
        if (u < 0) return QString();
        int net_local = hhmm.left(2).toInt() * 60 + hhmm.mid(2).toInt();
        // minutes from the net's own midnight to the start, in my time; < 0 or >= 1440 means another day
        int mine_abs = net_local - offset_secs(z) / 60 + user_offset_secs() / 60;
        int day_shift = mine_abs < 0 ? -1 : mine_abs >= 1440 ? 1 : 0;
        int mine = (mine_abs % 1440 + 1440) % 1440;
        if (sort_key) *sort_key = mine;
        QString t = QString("%1%2 %3").arg(mine / 60, 2, 10, QChar('0')).arg(mine % 60, 2, 10, QChar('0')).arg(user_zone_abbrev());
        if (day_shift > 0) t += " (next day)";
        if (day_shift < 0) t += " (day before)";
        return t;
    }

    // ---- data
    void migrate_legacy() {
        // nets saved by the older program: times such as "22:15L" or "1030Z", no zone
        for (const Rec &r : db()->net_list()) {
            if (!r.value("zone").isEmpty() || r.value("times").isEmpty()) continue;
            QString t = r.value("times").trimmed().toUpper();
            QString z = t.endsWith('Z') ? "UTC" : local_label(app->time_zone_setting());
            QString hhmm = parse_time(t.remove(QRegularExpression("[ZL]$")));
            if (hhmm.isEmpty()) continue;
            Rec nr = r;
            nr["times"] = hhmm;
            nr["zone"] = z;
            int m = days_mask(nr.value("days"));
            if (m) nr["days"] = days_text(m);
            db()->net_store(nr, r.value("id").toLongLong());
        }
    }

    // Rec from one NETS_SEED entry
    static Rec seed_rec(const QJsonObject &o) {
        Rec s;
        s["region"] = canon_region(o.value("region").toString());
        s["state"] = o.value("state").toString();
        s["name"] = o.value("name").toString();
        s["abbrev"] = o.value("abbrev").toString();
        s["freq"] = o.value("freq").toString();
        s["mode"] = o.value("mode").toString();
        s["times"] = o.value("time").toString();
        s["zone"] = o.value("zone").toString();
        s["days"] = o.value("days").toString();
        s["remarks"] = o.value("notes").toString();
        s["source"] = o.value("source").toString();
        s["status"] = o.value("status").toString();
        s["seed"] = QString::number(o.value("seed").toInt());
        return s;
    }

    // Add the NETS_SEED nets not yet in the list. A net already in the list (typed in by hand, or kept
    // from an older list) gets its empty boxes filled instead of a second row.
    int add_seed_nets() {
        QJsonArray seed_list = consts::get("NETS_SEED").toArray();
        QSet<QString> current_seeds;
        for (const QJsonValue &v : seed_list) current_seeds << QString::number(v.toObject().value("seed").toInt());
        QList<Rec> have = db()->net_list();
        QSet<QString> seeded;
        for (const Rec &r : have)
            if (current_seeds.contains(r.value("seed"))) seeded << r.value("seed");
        int added = 0;
        for (const QJsonValue &v : seed_list) {
            Rec s = seed_rec(v.toObject());
            if (seeded.contains(s["seed"])) continue;
            int su = utc_minutes(s["times"], s["zone"]);
            double sf = first_freq(s["freq"]);
            bool merged = false;
            for (Rec &r : have) {
                if (current_seeds.contains(r.value("seed"))) continue;
                if (su < 0 || utc_minutes(r.value("times"), r.value("zone")) != su) continue;
                if (sf <= 0 || std::abs(first_freq(r.value("freq")) - sf) > 0.0005) continue;
                if (!r.value("state").isEmpty() && !s["state"].isEmpty() && r.value("state") != s["state"]) continue;
                int rd = days_mask(r.value("days")), sd = days_mask(s["days"]);
                if (rd && sd && !(rd & sd)) continue;
                for (const char *k : {"region", "state", "abbrev", "mode", "days", "source", "status"})
                    if (r.value(k).isEmpty()) r[k] = s[k];
                if (r.value("remarks").isEmpty()) r["remarks"] = s["remarks"];
                if (r.value("source").startsWith("RRI ")) r["source"] = s["source"];   // now from the newer list
                r["seed"] = s["seed"];
                db()->net_store(r, r.value("id").toLongLong());
                merged = true;
                break;
            }
            if (!merged) {
                db()->net_store(s);
                ++added;
            }
        }
        return added;
    }

    void seed() {
        // 1: first list (RRI Oct 2024 + David's note). 2: Status from the note's C / NH marks.
        // 3: regions renamed "xRN / Area"; RRI list of Nov 6 2026 replaces the 2024 one; Region 11
        //    (Eastern Canada) and other Canadian nets added.
        static const int SEED_VERSION = 3;
        int done = db()->meta("nets_seed").toInt();
        if (done >= SEED_VERSION) return;
        // (a list still at step 1 gets its Status marks from the newer list, which carries them)
        int added = 0, dropped = 0;
        if (done == 0) {
            added = add_seed_nets();
        } else {
            // nets from the 2024 list that were never changed give way to the 2026 list
            for (const Rec &r : db()->net_list()) {
                int sn = r.value("seed").toInt();
                if (sn >= 1 && sn <= 348 && r.value("created") == r.value("updated") && r.value("status").isEmpty() &&
                    r.value("contacted").isEmpty()) {
                    db()->net_delete(r.value("id").toLongLong());
                    ++dropped;
                }
            }
            added = add_seed_nets();
        }
        for (Rec r : db()->net_list()) {
            QString c = canon_region(r.value("region"));
            if (c != r.value("region")) {
                r["region"] = c;
                db()->net_store(r, r.value("id").toLongLong());
            }
        }
        db()->set_meta("nets_seed", QString::number(SEED_VERSION));
        if (added && done == 0) app->setStatus(QString("Nets tab: added %1 traffic nets to this data file").arg(added));
        else if (added || dropped)
            app->setStatus(QString("Nets tab: net list updated to the Nov 2026 RRI list plus Canadian nets "
                                   "(%1 added, %2 old entries replaced)").arg(added).arg(dropped));
    }

    void reload() {
        if (!db()) return;
        migrate_legacy();
        seed();
        rows = db()->net_list();
        // filters offer what is in the list
        auto fill = [](QComboBox *c, const QString &all, QStringList items) {
            QString keep = c->currentText();
            items.removeDuplicates();
            items.removeAll(QString());
            items.sort(Qt::CaseInsensitive);
            QSignalBlocker b(c);
            c->clear();
            c->addItem(all);
            c->addItems(items);
            int i = c->findText(keep);
            c->setCurrentIndex(i < 0 ? 0 : i);
        };
        QStringList regs, modes;
        for (const Rec &r : rows) {
            regs << r.value("region");
            modes << r.value("mode");
        }
        {
            QString keep = f_region->currentText();
            regs.removeDuplicates();
            regs.removeAll(QString());
            std::sort(regs.begin(), regs.end(), [](const QString &a, const QString &b) {
                int ka = region_key(a), kb = region_key(b);
                return ka != kb ? ka < kb : a.compare(b, Qt::CaseInsensitive) < 0;
            });
            QSignalBlocker b(f_region);
            f_region->clear();
            f_region->addItem("All regions");
            for (const QString &r : regs) {
                f_region->addItem(r);
                for (const auto &x : REGIONS)
                    if (x.first == r) f_region->setItemData(f_region->count() - 1, x.second, Qt::ToolTipRole);
            }
            int i = f_region->findText(keep);
            f_region->setCurrentIndex(i < 0 ? 0 : i);
        }
        fill(f_mode, "All modes", modes);
        update_net_names();
        show_rows();
        size_fields();
    }

    bool matches(const Rec &r) {
        if (f_region->currentIndex() > 0 && r.value("region") != f_region->currentText()) return false;
        if (f_mode->currentIndex() > 0 && r.value("mode") != f_mode->currentText()) return false;
        if (f_star->isChecked() && r.value("favorite") != "1") return false;
        if (int w = f_when->currentIndex(); w > 0) {
            int m = minutes_to_start(r);   // > -30 whenever it is not 100000
            if (w == 1 && m > 0) return false;     // on now: started up to 30 minutes ago
            if (w == 2 && m > 120) return false;   // on now or starting within 2 hours
        }
        if (int d = f_day->currentIndex(); d > 0) {
            int want = d == 1 ? QDate::currentDate().dayOfWeek() % 7 : d - 2;   // Qt: Mon 1 .. Sun 7
            int m = days_mask(r.value("days"));
            if (m && !(m & (1 << want))) return false;
        }
        QString term = find->text().trimmed();
        if (term.isEmpty()) return true;
        for (const char *k : {"region", "state", "name", "abbrev", "freq", "mode", "days", "status", "remarks", "source",
                              "link"})
            if (r.value(k).contains(term, Qt::CaseInsensitive)) return true;
        return false;
    }

    void show_rows() {
        QSignalBlocker b(table);
        table->setSortingEnabled(false);
        table->setRowCount(0);
        int shown = 0;
        for (const Rec &r : rows) {
            if (!matches(r)) continue;
            int row = table->rowCount();
            table->insertRow(row);
            auto put = [&](int col, QTableWidgetItem *it) {
                it->setFlags(it->flags() & ~Qt::ItemIsEditable);
                table->setItem(row, col, it);
            };
            bool fav = r.value("favorite") == "1";
            auto *first = new NumItem(fav ? "\u2605" : "\u2606", fav ? 0 : 1);
            first->setTextAlignment(Qt::AlignCenter);
            first->setToolTip("Click to star or unstar this net");
            first->setData(Qt::UserRole + 1, r.value("id").toLongLong());
            put(0, first);
            put(1, new NumItem(r.value("region"), region_key(r.value("region")) * 100.0 +
                                                      (r.value("state").isEmpty() ? 0 : 1)));
            put(2, new QTableWidgetItem(r.value("state")));
            put(3, new QTableWidgetItem(r.value("name")));
            put(4, new QTableWidgetItem(r.value("abbrev")));
            put(5, new NumItem(r.value("freq"), first_freq(r.value("freq"))));
            put(6, new QTableWidgetItem(r.value("mode")));
            put(7, new QTableWidgetItem(r.value("times")));
            put(8, new QTableWidgetItem(r.value("zone")));
            int key = 0;
            QString yt = your_time_text(r, &key);
            put(9, new NumItem(yt, key));
            int dm = days_mask(r.value("days"));
            put(10, new QTableWidgetItem(dm ? days_text(dm) : r.value("days")));
            put(11, new QTableWidgetItem(r.value("status")));
            put(12, new QTableWidgetItem(r.value("contacted")));
            QString nt = r.value("remarks");
            auto *ni = new QTableWidgetItem(nt.section('\n', 0, 0));
            ni->setToolTip(nt + (r.value("source").isEmpty() ? QString() : "\n\nSource: " + r.value("source")));
            put(13, ni);
            ++shown;
        }
        table->setSortingEnabled(true);
        count->setText(QString("%1 of %2 nets").arg(shown).arg(rows.size()));
        recolor();
        if (current) select_id(*current);
    }

    // Minutes from now to the net's nearest start (negative once it has started), or a large number
    // when it has no time. Looks at yesterday, today and tomorrow in the net's own zone, so a net
    // that started before midnight, or starts after it, is found too.
    int minutes_to_start(const Rec &r) {
        static const QRegularExpression re("^(\\d{2})(\\d{2})$");
        auto m = re.match(r.value("times"));
        QString z = r.value("zone");
        if (!m.hasMatch() || z.isEmpty()) return 100000;
        int off = offset_secs(z);
        QDateTime now = QDateTime::currentDateTimeUtc();
        QDate local_today = now.addSecs(off).date();
        int mask = days_mask(r.value("days"));
        int best = 100000;
        for (int d = -1; d <= 1; ++d) {
            QDate day = local_today.addDays(d);
            if (mask && !(mask & (1 << (day.dayOfWeek() % 7)))) continue;   // Qt: Mon 1 .. Sun 7
            QDateTime start(day, QTime(m.captured(1).toInt(), m.captured(2).toInt()), QTimeZone::utc());
            start = start.addSecs(-off);   // the net's local time -> UTC
            int delta = int(now.secsTo(start) / 60);
            if (delta > -30 && std::abs(delta) < std::abs(best)) best = delta;
        }
        return best;
    }

    // green: met in the last 30 minutes (on now); blue: starts within the hour
    void recolor() {
        static const QColor green("#b9ecb9"), blue("#bcd8ff");
        QMap<qint64, const Rec *> by_id;
        for (const Rec &r : rows) by_id[r.value("id").toLongLong()] = &r;
        int on = 0, soon = 0;
        for (int i = 0; i < table->rowCount(); ++i) {
            QTableWidgetItem *first = table->item(i, 0);
            if (!first) continue;
            const Rec *r = by_id.value(first->data(Qt::UserRole + 1).toLongLong());
            int mins = r ? minutes_to_start(*r) : 100000;
            bool active = mins <= 0 && mins > -30, coming = mins > 0 && mins <= 60;
            on += active;
            soon += coming;
            QString tip = active ? QString("On now: started %1 min ago").arg(-mins)
                        : coming ? QString("Starts in %1 min").arg(mins) : QString();
            for (int c = 0; c < table->columnCount(); ++c) {
                QTableWidgetItem *it = table->item(i, c);
                if (!it) continue;
                if (active || coming) {
                    it->setBackground(active ? green : blue);
                    it->setForeground(QColor(Qt::black));
                } else {
                    it->setData(Qt::BackgroundRole, QVariant());
                    it->setData(Qt::ForegroundRole, QVariant());
                }
                if (c != 13 && c != 0) it->setToolTip(tip);
            }
        }
        legend->setText(QString("<span style='background:#b9ecb9;color:black'>&nbsp;On now: %1&nbsp;</span> "
                                "<span style='background:#bcd8ff;color:black'>&nbsp;Within the hour: %2&nbsp;</span>")
                            .arg(on).arg(soon));
    }

    void select_id(qint64 id) {
        for (int i = 0; i < table->rowCount(); ++i)
            if (table->item(i, 0)->data(Qt::UserRole + 1).toLongLong() == id) {
                QSignalBlocker b(table);
                table->selectRow(i);
                table->scrollToItem(table->item(i, 0));
                return;
            }
    }

    // ---- the form
    void set_days(int mask) {
        loading = true;
        daily->setChecked(mask == 127);
        for (int i = 0; i < 7; ++i) day_boxes[i]->setChecked(mask & (1 << i));
        loading = false;
    }
    int get_days() {
        int m = 0;
        for (int i = 0; i < 7; ++i)
            if (day_boxes[i]->isChecked()) m |= 1 << i;
        return m;
    }

    void fill(const Rec &r) {
        loading = true;
        region->setCurrentText(r.value("region"));
        state->setCurrentText(r.value("state"));
        name->setText(r.value("name"));
        abbrev->setText(r.value("abbrev"));
        freq->setText(r.value("freq"));
        mode->setCurrentText(r.value("mode"));
        time->setText(r.value("times"));
        int zi = zone->findText(r.value("zone").isEmpty() ? local_label(app->time_zone_setting()) : r.value("zone"));
        zone->setCurrentIndex(zi < 0 ? 0 : zi);
        status->setCurrentText(r.value("status"));
        contacted->setText(r.value("contacted"));
        notes->setPlainText(r.value("remarks"));
        source->setText(r.value("source"));
        link->setText(r.value("link"));
        star->setChecked(r.value("favorite") == "1");
        loading = false;
        int dm = days_mask(r.value("days"));
        set_days(dm);
        if (!dm && !r.value("days").isEmpty() && notes->toPlainText().indexOf(r.value("days")) < 0) {
            // days the boxes can't show (e.g. "1st Mon") stay in the notes
            loading = true;
            notes->setPlainText((r.value("remarks") + "\nDays: " + r.value("days")).trimmed());
            loading = false;
        }
        update_your_time();
        update_log_info();
        dirty = false;
    }

    Rec collect() {
        Rec r;
        if (current)
            for (const Rec &x : rows)
                if (x.value("id").toLongLong() == *current) r = x;
        r["region"] = canon_region(region->currentText());
        r["state"] = state->currentText().trimmed().toUpper();
        r["name"] = name->text().trimmed();
        r["abbrev"] = abbrev->text().trimmed().toUpper();
        r["freq"] = freq->text().trimmed();
        r["mode"] = mode->currentText().trimmed();
        r["times"] = parse_time(time->text());
        r["zone"] = zone->currentText();
        r["days"] = days_text(get_days());
        r["status"] = status->currentText().trimmed();
        r["contacted"] = contacted->text().trimmed();
        r["remarks"] = notes->toPlainText().trimmed();
        r["source"] = source->text().trimmed();
        r["link"] = link->text().trimmed();
        r["favorite"] = star->isChecked() ? "1" : "";
        return r;
    }

    void update_your_time() {
        Rec r;
        r["times"] = parse_time(time->text());
        r["zone"] = zone->currentText();
        QString t = your_time_text(r);
        your_time->setText(time->text().trimmed().isEmpty() ? QString()
                           : t.isEmpty()                    ? "Type the time as HHMM, e.g. 1930"
                                                            : "Your time: " + t);
    }

    void changed() {
        if (loading) return;
        dirty = true;
        update_your_time();
    }

    bool ok_to_leave() {
        if (!dirty) return true;
        int a = mb::askyesnocancel("Nets", "Save the changes to this net first?", app);
        if (a < 0) return false;
        if (a > 0) return save();
        dirty = false;
        return true;
    }

    void new_net() {
        if (!ok_to_leave()) return;
        current.reset();
        Rec r;
        r["zone"] = local_label(app->time_zone_setting());
        if (f_region->currentIndex() > 0) r["region"] = f_region->currentText();
        table->clearSelection();
        fill(r);
        name->setFocus();
        app->setStatus("New net (not yet saved): fill in the boxes, then Save");
    }

    bool save() {
        Rec r = collect();
        if (r["name"].isEmpty()) {
            mb::showwarning("Nets", "Please enter the net's name.", app);
            name->setFocus();
            return false;
        }
        if (!time->text().trimmed().isEmpty() && r["times"].isEmpty()) {
            mb::showwarning("Nets", "The start time '" + time->text() +
                                        "' could not be read. Type it as HHMM (24-hour), e.g. 1930, or as 7:30 PM.", app);
            time->setFocus();
            return false;
        }
        current = db()->net_store(r, current);
        dirty = false;
        rows = db()->net_list();
        update_net_names();
        show_rows();
        fill(collect_saved());
        app->setStatus("Saved net: " + r["name"]);
        return true;
    }
    Rec collect_saved() {
        for (const Rec &x : rows)
            if (current && x.value("id").toLongLong() == *current) return x;
        return Rec();
    }

    void delete_net() {
        if (!current) return;
        Rec r = collect_saved();
        if (!mb::askyesno("Delete net", "Delete " + r.value("name") + " " + r.value("times") + " " + r.value("zone") +
                                            " from the list?", app))
            return;
        db()->net_delete(*current);
        current.reset();
        dirty = false;
        rows = db()->net_list();
        show_rows();
        fill(Rec());
        app->setStatus("Net deleted");
    }

    // which: 0 selected, 1 shown in the list (its order), 2 all (by Your time)
    QList<Rec> pick(int which) {
        QMap<qint64, Rec> by_id;
        for (const Rec &r : rows) by_id[r.value("id").toLongLong()] = r;
        QList<Rec> out;
        if (which == 2) {
            out = rows;
            std::stable_sort(out.begin(), out.end(), [this](const Rec &a, const Rec &b) {
                int ka = 0, kb = 0;
                your_time_text(a, &ka);
                your_time_text(b, &kb);
                return ka < kb;
            });
            return out;
        }
        for (int i = 0; i < table->rowCount(); ++i) {
            QTableWidgetItem *it = table->item(i, 0);
            if (!it || (which == 0 && !it->isSelected())) continue;
            out << by_id.value(it->data(Qt::UserRole + 1).toLongLong());
        }
        return out;
    }

    static QString csv_cell(const QString &v) {
        QString s = v;
        if (s.contains(',') || s.contains('"') || s.contains('\n')) s = '"' + s.replace("\"", "\"\"") + '"';
        return s;
    }

    void export_nets(const QString &fmt, int which) {
        if (dirty && !ok_to_leave()) return;
        QList<Rec> list = pick(which);
        if (list.isEmpty()) {
            mb::showinfo("Export nets", which == 0 ? "No nets are selected. Click a net (Ctrl+click for more), then try again."
                                                   : "There are no nets to export.", app);
            return;
        }
        QString ext = fmt == "CSV" ? "csv" : "pdf";
        QString start = QFileInfo(db()->path).absolutePath() + "/Traffic nets " +
                        QDate::currentDate().toString("yyyy-MM-dd") + "." + ext;
        QString path = QFileDialog::getSaveFileName(app, "Export nets", start,
                                                    fmt == "CSV" ? "CSV files (*.csv)" : "PDF files (*.pdf)");
        if (path.isEmpty()) return;
        if (!path.endsWith("." + ext, Qt::CaseInsensitive)) path += "." + ext;
        const QStringList heads = {"Region", "State", "Net", "Acronym", "Frequency", "Mode", "Start", "Zone",
                                   "Your time", "Days", "Status", "Checked in", "Notes", "Source", "Starred",
                                   "Web page"};
        auto cells = [this](const Rec &r) {
            int dm = days_mask(r.value("days"));
            return QStringList{r.value("region"), r.value("state"), r.value("name"), r.value("abbrev"),
                               r.value("freq"), r.value("mode"), r.value("times"), r.value("zone"),
                               your_time_text(r), dm ? days_text(dm) : r.value("days"), r.value("status"),
                               r.value("contacted"), r.value("remarks"), r.value("source"),
                               r.value("favorite") == "1" ? "Yes" : "", r.value("link")};
        };
        if (fmt == "CSV") {
            QFile f(path);
            if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                mb::showerror("Export nets", "Could not write " + QDir::toNativeSeparators(path), app);
                return;
            }
            QTextStream out(&f);
            out.setEncoding(QStringConverter::Utf8);
            out << QChar(0xFEFF);   // so Excel reads it as UTF-8
            QStringList h;
            for (const auto &x : heads) h << csv_cell(x);
            out << h.join(',') << "\r\n";
            for (const Rec &r : list) {
                QStringList c;
                for (const auto &x : cells(r)) c << csv_cell(x);
                out << c.join(',') << "\r\n";
            }
        } else {
            QPdfWriter pw(path);
            pw.setResolution(96);   // the text document lays out in screen pixels
            pw.setPageSize(QPageSize(QPageSize::Letter));
            pw.setPageOrientation(QPageLayout::Landscape);
            pw.setPageMargins(QMarginsF(10, 10, 10, 10), QPageLayout::Millimeter);
            pw.setTitle("Traffic nets");
            pw.setCreator(APP_TITLE);
            QString h = "<h3>Traffic nets</h3><p style='font-size:8pt'>" + QString::number(list.size()) +
                        " nets, " + QDate::currentDate().toString("MMMM d, yyyy") + ". Your time is " +
                        user_zone_abbrev() + ". Made with " + APP_TITLE.toHtmlEscaped() +
                        ".</p><table border='1' cellspacing='0' cellpadding='2' width='100%' style='font-size:7pt; border-collapse:collapse; border-color:#888888'><tr>";
            const QList<int> cols = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};   // no Source column
            const QList<int> widths = {6, 4, 18, 6, 9, 5, 4, 6, 10, 9, 6, 6, 11};   // percent of the page
            for (int c : cols)
                h += QString("<th bgcolor='#e6dcf5' width='%1%'>").arg(widths[c]) + heads[c].toHtmlEscaped() + "</th>";
            h += "</tr>";
            for (const Rec &r : list) {
                QStringList c = cells(r);
                h += "<tr>";
                for (int i : cols) h += "<td>" + c[i].toHtmlEscaped() + "</td>";
                h += "</tr>";
            }
            h += "</table>";
            QTextDocument doc;
            QFont f(pdf_family());
            f.setPointSizeF(7);
            doc.setDefaultFont(f);
            doc.setHtml(h);
            doc.setPageSize(pw.pageLayout().paintRectPixels(pw.resolution()).size());
            doc.print(&pw);
        }
        app->setStatus(QString("Exported %1 nets to %2").arg(list.size()).arg(QDir::toNativeSeparators(path)));
    }

    Rec *row_of(qint64 id) {
        for (Rec &x : rows)
            if (x.value("id").toLongLong() == id) return &x;
        return nullptr;
    }

    // ---- 2. favorites
    void toggle_star(qint64 id) {
        Rec *r = row_of(id);
        if (!r) return;
        (*r)["favorite"] = r->value("favorite") == "1" ? "" : "1";
        db()->net_store(*r, id);
        if (current && *current == id) {
            loading = true;
            star->setChecked(r->value("favorite") == "1");
            loading = false;
        }
        if (f_star->isChecked()) show_rows();
        else
            for (int i = 0; i < table->rowCount(); ++i)
                if (table->item(i, 0)->data(Qt::UserRole + 1).toLongLong() == id) {
                    bool fav = r->value("favorite") == "1";
                    table->item(i, 0)->setText(fav ? "\u2605" : "\u2606");
                    table->item(i, 0)->setData(Qt::UserRole, fav ? 0 : 1);
                }
        app->setStatus((r->value("favorite") == "1" ? "Starred: " : "Unstarred: ") + r->value("name"));
    }

    // ---- 1. reminders before starred nets
    static bool remind_on() { return load_config().value("nets_remind").toBool(true); }
    static int remind_minutes() { return load_config().value("nets_remind_min").toInt(10); }
    static bool remind_sound() { return load_config().value("nets_remind_sound").toBool(true); }

    void check_reminders() {
        if (!db() || !remind_on()) return;
        int lead = remind_minutes();
        QDateTime now = QDateTime::currentDateTimeUtc();
        QStringList lines;
        qint64 first = -1;
        for (const Rec &r : rows) {
            if (r.value("favorite") != "1") continue;
            int m = minutes_to_start(r);
            if (m < 0 || m > lead) continue;
            qint64 id = r.value("id").toLongLong();
            if (reminded.contains(id) && reminded[id].secsTo(now) < 90 * 60) continue;
            reminded[id] = now;
            if (first < 0) first = id;
            QString nm = r.value("name") + (r.value("abbrev").isEmpty() ? QString() : " (" + r.value("abbrev") + ")");
            lines << QString("%1 starts %2 on %3 %4, at %5.")
                         .arg(nm, m == 0 ? QString("now") : QString("in %1 min").arg(m), r.value("freq"),
                              r.value("mode"), your_time_text(r));
        }
        if (lines.isEmpty()) return;
        if (remind_sound()) QApplication::beep();
        QApplication::alert(app);
        auto *box = new QMessageBox(QMessageBox::Information, "Net reminder", lines.join("\n\n"), QMessageBox::Ok, app);
        box->setAttribute(Qt::WA_DeleteOnClose);
        box->setWindowModality(Qt::NonModal);
        QPushButton *go = box->addButton("Show in Nets tab", QMessageBox::ActionRole);
        QObject::connect(go, &QPushButton::clicked, app, [this, first]() { show_net(first); });
        box->show();
        box->raise();
        app->setStatus("Net reminder: " + lines.first());
    }

    // ---- 3. check-in log
    void update_log_info() {
        bool have = current.has_value();
        b_log->setEnabled(have);
        b_history->setEnabled(have);
        if (!have) {
            log_info->setText("Save the net first to log check-ins");
            return;
        }
        QList<Rec> log = db()->net_log_list(*current);
        if (log.isEmpty()) {
            log_info->setText("No check-ins logged yet");
            return;
        }
        int sent = 0, rcvd = 0;
        for (const Rec &e : log) sent += e.value("sent").toInt(), rcvd += e.value("rcvd").toInt();
        QDate d = QDate::fromString(log.first().value("log_date"), "yyyy-MM-dd");
        log_info->setText(QString("%1 check-in%2, last %3 %4Z; messages sent %5, received %6")
                              .arg(log.size()).arg(log.size() == 1 ? "" : "s")
                              .arg(d.toString("MM/dd/yyyy"), log.first().value("log_time"))
                              .arg(sent).arg(rcvd));
    }

    // Add (no entry) or change one check-in. Returns true when saved.
    bool log_dialog(QWidget *parent, std::optional<Rec> entry = std::nullopt) {
        QDialog dlg(parent);
        dlg.setWindowTitle(entry ? "Change check-in" : "Log check-in");
        auto *form = new QFormLayout(&dlg);
        Rec net = collect_saved();
        form->addRow(new QLabel("<b>" + net.value("name").toHtmlEscaped() + "</b> " + net.value("freq").toHtmlEscaped()));
        QDateTime now = QDateTime::currentDateTimeUtc();
        auto *date = new QDateEdit(entry ? QDate::fromString(entry->value("log_date"), "yyyy-MM-dd") : QDate::currentDate());
        date->setCalendarPopup(true);
        date->setDisplayFormat("MM/dd/yyyy");
        auto *tm = new QLineEdit(entry ? entry->value("log_time") : now.toString("HHmm"));
        tm->setMaximumWidth(80);
        tm->setToolTip("UTC, 24-hour HHMM");
        auto *sent = new QSpinBox;
        auto *rcvd = new QSpinBox;
        for (QSpinBox *b : {sent, rcvd}) b->setRange(0, 999);
        sent->setValue(entry ? entry->value("sent").toInt() : 0);
        rcvd->setValue(entry ? entry->value("rcvd").toInt() : 0);
        auto *nt = new QLineEdit(entry ? entry->value("notes") : QString());
        nt->setMinimumWidth(320);
        nt->setPlaceholderText("e.g. NCS W8XYZ, relayed 2 to 8RN");
        form->addRow("Date", date);
        form->addRow("Time (UTC)", tm);
        form->addRow("Messages sent", sent);
        form->addRow("Messages received", rcvd);
        form->addRow("Notes", nt);
        auto *bb = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
        form->addRow(bb);
        QObject::connect(bb, &QDialogButtonBox::accepted, &dlg, [&]() {
            if (parse_time(tm->text()).isEmpty()) {
                mb::showwarning("Check-in", "Type the time as HHMM (UTC), e.g. 2330.", &dlg);
                return;
            }
            dlg.accept();
        });
        QObject::connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
        if (dlg.exec() != QDialog::Accepted) return false;
        Rec e;
        e["net_id"] = QString::number(*current);
        e["log_date"] = date->date().toString("yyyy-MM-dd");
        e["log_time"] = parse_time(tm->text());
        e["sent"] = QString::number(sent->value());
        e["rcvd"] = QString::number(rcvd->value());
        e["notes"] = nt->text().trimmed();
        db()->net_log_store(e, entry ? std::optional<qint64>(entry->value("id").toLongLong()) : std::nullopt);
        log_changed();
        return true;
    }

    // Checked in follows the newest check-in in the log
    void log_changed() {
        QList<Rec> log = db()->net_log_list(*current);
        Rec *r = row_of(*current);
        if (r && !log.isEmpty()) {
            QString last = QDate::fromString(log.first().value("log_date"), "yyyy-MM-dd").toString("MM/dd/yyyy");
            if (r->value("contacted") != last) {
                (*r)["contacted"] = last;
                db()->net_store(*r, *current);
                loading = true;
                contacted->setText(last);
                loading = false;
                show_rows();
            }
        }
        update_log_info();
    }

    void log_check_in() {
        if (!current || !ok_to_leave()) return;
        if (log_dialog(app)) app->setStatus("Check-in logged: " + collect_saved().value("name"));
    }

    void show_history() {
        if (!current || !ok_to_leave()) return;
        QDialog dlg(app);
        dlg.setWindowTitle("Check-in log: " + collect_saved().value("name"));
        dlg.resize(640, 380);
        auto *col = new QVBoxLayout(&dlg);
        auto *tbl = new QTableWidget(0, 5);
        tbl->setHorizontalHeaderLabels({"Date", "Time (UTC)", "Sent", "Received", "Notes"});
        tbl->setSelectionBehavior(QAbstractItemView::SelectRows);
        tbl->setSelectionMode(QAbstractItemView::SingleSelection);
        tbl->setEditTriggers(QAbstractItemView::NoEditTriggers);
        tbl->verticalHeader()->setVisible(false);
        tbl->horizontalHeader()->setStretchLastSection(true);
        col->addWidget(tbl, 1);
        auto *sum = new QLabel;
        col->addWidget(sum);
        QList<Rec> log;
        auto load = [&]() {
            log = db()->net_log_list(*current);
            tbl->setRowCount(0);
            int s = 0, r = 0;
            for (const Rec &e : log) {
                int i = tbl->rowCount();
                tbl->insertRow(i);
                tbl->setItem(i, 0, new QTableWidgetItem(QDate::fromString(e.value("log_date"), "yyyy-MM-dd").toString("MM/dd/yyyy")));
                tbl->setItem(i, 1, new QTableWidgetItem(e.value("log_time")));
                tbl->setItem(i, 2, new QTableWidgetItem(e.value("sent")));
                tbl->setItem(i, 3, new QTableWidgetItem(e.value("rcvd")));
                tbl->setItem(i, 4, new QTableWidgetItem(e.value("notes")));
                s += e.value("sent").toInt();
                r += e.value("rcvd").toInt();
            }
            sum->setText(QString("%1 check-ins; messages sent %2, received %3").arg(log.size()).arg(s).arg(r));
        };
        load();
        auto *btns = new QHBoxLayout;
        auto *add = new QPushButton("Add...");
        auto *edit = new QPushButton("Change...");
        auto *del = new QPushButton("Delete");
        auto *close = new QPushButton("Close");
        btns->addWidget(add);
        btns->addWidget(edit);
        btns->addWidget(del);
        btns->addStretch(1);
        btns->addWidget(close);
        col->addLayout(btns);
        auto pick_one = [&]() -> std::optional<Rec> {
            int i = tbl->currentRow();
            if (i < 0 || i >= log.size()) return std::nullopt;
            return log[i];
        };
        QObject::connect(add, &QPushButton::clicked, &dlg, [&]() { if (log_dialog(&dlg)) load(); });
        auto change = [&]() {
            if (auto e = pick_one(); e && log_dialog(&dlg, e)) load();
        };
        QObject::connect(edit, &QPushButton::clicked, &dlg, change);
        QObject::connect(tbl, &QTableWidget::cellDoubleClicked, &dlg, change);
        QObject::connect(del, &QPushButton::clicked, &dlg, [&]() {
            auto e = pick_one();
            if (!e || !mb::askyesno("Delete check-in", "Delete the check-in of " + tbl->item(tbl->currentRow(), 0)->text() + "?", &dlg))
                return;
            db()->net_log_delete(e->value("id").toLongLong());
            log_changed();
            load();
        });
        QObject::connect(close, &QPushButton::clicked, &dlg, &QDialog::accept);
        dlg.exec();
    }

    // ---- 4. the Station log Net boxes on the RadioGram tab
    static QString short_name(const Rec &r) { return r.value("abbrev").isEmpty() ? r.value("name") : r.value("abbrev"); }

    void update_net_names() {
        if (!net_names) return;
        QStringList names;
        for (const Rec &r : rows) names << short_name(r);
        names.removeDuplicates();
        names.removeAll(QString());
        names.sort(Qt::CaseInsensitive);
        net_names->setStringList(names);
    }

    // the net a Net box names: same acronym or name, the one meeting nearest now
    std::optional<qint64> find_net(const QString &text) {
        QString t = text.trimmed();
        if (t.isEmpty()) return std::nullopt;
        std::optional<qint64> best;
        int best_score = INT_MAX;
        for (const Rec &r : rows) {
            int rank = r.value("abbrev").compare(t, Qt::CaseInsensitive) == 0 || r.value("name").compare(t, Qt::CaseInsensitive) == 0 ? 0
                     : r.value("name").contains(t, Qt::CaseInsensitive) ? 1 : -1;
            if (rank < 0) continue;
            int score = rank * 1000000 + std::abs(minutes_to_start(r));
            if (score < best_score) best_score = score, best = r.value("id").toLongLong();
        }
        return best;
    }

    void show_net(qint64 id) {
        app->show_tab("nets");
        if (!ok_to_leave()) return;
        bool visible = false;
        for (int i = 0; i < table->rowCount(); ++i)
            if (table->item(i, 0)->data(Qt::UserRole + 1).toLongLong() == id) visible = true;
        if (!visible) {
            QSignalBlocker b1(find), b2(f_region), b3(f_mode), b4(f_day), b5(f_when), b6(f_star);
            find->clear();
            for (QComboBox *c : {f_region, f_mode, f_day, f_when}) c->setCurrentIndex(0);
            f_star->setChecked(false);
            show_rows();
        }
        current = id;
        select_id(id);
        fill(collect_saved());
    }

    void hook_station_log(const QString &key) {
        QLineEdit *e = app->entry(key);
        if (!e || !app->v.count(key)) return;
        Var *var = app->v.at(key).get();
        auto *c = new QCompleter(net_names, e);
        c->setCaseSensitivity(Qt::CaseInsensitive);
        c->setFilterMode(Qt::MatchContains);
        c->setCompletionMode(QCompleter::PopupCompletion);
        e->setCompleter(c);
        QObject::connect(c, QOverload<const QString &>::of(&QCompleter::activated), e, [var](const QString &s) { var->set(s); });
        e->setToolTip("The net: type its acronym or name and pick it from the list. Right-click for the nets on now, "
                      "or to see this net in the Nets tab.");
        e->setContextMenuPolicy(Qt::CustomContextMenu);
        QObject::connect(e, &QWidget::customContextMenuRequested, e, [this, e, var](const QPoint &pos) {
            QMenu *m = e->createStandardContextMenu();
            m->setAttribute(Qt::WA_DeleteOnClose);
            m->addSeparator();
            QMenu *now = m->addMenu("Nets on now or within the hour");
            QList<QPair<int, const Rec *>> list;
            for (const Rec &r : rows)
                if (int mins = minutes_to_start(r); mins <= 60) list << qMakePair(mins, &r);
            std::sort(list.begin(), list.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
            for (const auto &[mins, r] : list) {
                QString when = mins <= 0 ? QString("on now") : QString("in %1 min").arg(mins);
                QString s = short_name(*r);
                QString label = r->value("abbrev").isEmpty() ? QString("%1, %2 (%3)").arg(r->value("name"), r->value("freq"), when)
                                : QString("%1  -  %2, %3 (%4)").arg(s, r->value("name"), r->value("freq"), when);
                now->addAction(label.replace("&", "&&"), e,
                               [var, s]() { var->set(s); });
            }
            if (list.isEmpty()) now->addAction("(none)")->setEnabled(false);
            QAction *show = m->addAction("Show this net in the Nets tab");
            auto id = find_net(e->text());
            show->setEnabled(id.has_value());
            if (id) QObject::connect(show, &QAction::triggered, e, [this, id]() { show_net(*id); });
            m->popup(e->mapToGlobal(pos));
        });
    }

    // ---- 6. the net's region on the Map tab
    void show_on_map() {
        Rec r = collect();
        int n = region_key(r.value("region"));
        QString st = r.value("state").left(2);
        if (n > 12) n = map_region_of(st);
        app->show_tab("map");
        map_show_region(n, st);
        app->setStatus(n ? QString("Map: Region %1%2").arg(n).arg(st.isEmpty() ? QString() : ", " + st)
                         : "Map: " + r.value("region") + " is an area net; it covers several regions");
    }

    // ---- 7. the net's web page
    void open_link() {
        QString u = link->text().trimmed();
        if (u.isEmpty()) {
            mb::showinfo("Web page", "Type or paste the net's web page address in the box first.", app);
            return;
        }
        if (!QDesktopServices::openUrl(QUrl::fromUserInput(u)))
            mb::showwarning("Web page", "Could not open " + u, app);
    }

    // ---- Check sources: the newest net list, published with the program on GitHub
    static constexpr const char *SOURCES_URL =
        "https://raw.githubusercontent.com/AD8MP/OpenRadioGram/main/download/nets.json";

    // Downloads `url` to `path`; returns an error text, empty when it worked.
    static QString download(const QString &url, const QString &path) {
        QFile::remove(path);
#ifdef Q_OS_WIN
        HRESULT hr = URLDownloadToFileW(nullptr, reinterpret_cast<LPCWSTR>(url.utf16()),
                                        reinterpret_cast<LPCWSTR>(QDir::toNativeSeparators(path).utf16()), 0, nullptr);
        if (FAILED(hr)) return QString("the download failed (error 0x%1)").arg(quint32(hr), 8, 16, QChar('0'));
#else
        QProcess p;
        p.start("curl", {"-sSfL", "--max-time", "60", "-o", path, url});
        if (!p.waitForFinished(70000) || p.exitCode() != 0)
            return "the download failed: " + QString::fromLocal8Bit(p.readAllStandardError()).trimmed();
#endif
        return QFileInfo(path).size() > 0 ? QString() : QString("nothing was downloaded");
    }

    struct SourceChange {
        enum Kind { Update, Differs, Add, Gone } kind;
        qint64 id = 0;
        Rec rec;          // Update: the row with the new values; Add: the new net
        QString line;     // what the notes get
        QString what;     // what the list shows
    };

    void check_sources() {
        if (!db() || !ok_to_leave()) return;
        QString tmp = QStandardPaths::writableLocation(QStandardPaths::TempLocation) + "/openradiogram-nets.json";
        QString url = qEnvironmentVariable("ORG_NETS_URL", SOURCES_URL) + "?t=" + QString::number(QDateTime::currentSecsSinceEpoch());
        QApplication::setOverrideCursor(Qt::WaitCursor);
        app->setStatus("Checking net sources...");
        QApplication::processEvents();
        QString err = download(url, tmp);
        QApplication::restoreOverrideCursor();
        QJsonObject top;
        if (err.isEmpty()) {
            QFile f(tmp);
            if (f.open(QIODevice::ReadOnly)) top = QJsonDocument::fromJson(f.readAll()).object();
            if (top.value("nets").toArray().isEmpty()) err = "the file downloaded was not a net list";
        }
        if (!err.isEmpty()) {
            mb::showwarning("Check sources", "Could not get the net list from GitHub: " + err +
                                                 ".\n\nCheck the internet connection and try again.", app);
            app->setStatus("Check sources: " + err);
            return;
        }
        QString list_date = top.value("list_date").toString();
        QString today = QDate::currentDate().toString("MM/dd/yyyy");
        // the built-in list: what each net looked like when it was added (to tell your own changes)
        // and what the last Check sources applied, which then counts as the source's own values
        QMap<QString, Rec> builtin;
        for (const QJsonValue &v : consts::get("NETS_SEED").toArray()) {
            Rec b = seed_rec(v.toObject());
            builtin[b["seed"]] = b;
        }
        for (const QJsonValue &v : QJsonDocument::fromJson(db()->meta("nets_source_list").toUtf8()).array()) {
            Rec b = seed_rec(v.toObject());
            builtin[b["seed"]] = b;
        }
        QMap<QString, Rec> fresh;
        QList<Rec> fresh_order;
        for (const QJsonValue &v : top.value("nets").toArray()) {
            Rec n = seed_rec(v.toObject());
            fresh[n["seed"]] = n;
            fresh_order << n;
        }
        QMap<QString, const Rec *> by_seed;
        for (const Rec &r : rows)
            if (!r.value("seed").isEmpty()) by_seed[r.value("seed")] = &r;
        static const QList<QPair<QString, QString>> FIELDS = {
            {"name", "Name"}, {"abbrev", "Acronym"}, {"freq", "Frequency"}, {"mode", "Mode"}, {"times", "Time"},
            {"zone", "Zone"}, {"days", "Days"}, {"region", "Region"}, {"state", "State"}};
        auto norm = [](const QString &k, const QString &v) {
            if (k == "days") return days_text(days_mask(v)) + (days_mask(v) ? QString() : v);
            return v.trimmed();
        };
        QList<SourceChange> changes;
        for (const Rec &n : fresh_order) {
            const Rec *have = by_seed.value(n["seed"]);
            if (!have) {
                if (builtin.contains(n["seed"])) continue;   // a net you deleted stays deleted
                SourceChange c{SourceChange::Add, 0, n, today + " source update: added from " + n["source"] + ".",
                               "Add " + n["name"] + " " + n["freq"] + " " + n["times"] + " " + n["zone"]};
                c.rec["remarks"] = (n["remarks"] + "\n" + c.line).trimmed();
                changes << c;
                continue;
            }
            Rec upd = *have;
            QStringList took, differ;
            const Rec base = builtin.value(n["seed"]);
            for (const auto &[k, label] : FIELDS) {
                QString mine = norm(k, have->value(k)), src = norm(k, n[k]);
                if (mine == src || src.isEmpty()) continue;
                if (k == "freq" && std::abs(first_freq(mine) - first_freq(src)) < 0.0005) continue;
                bool yours = !base.isEmpty() && mine != norm(k, base.value(k));   // you changed it
                if (yours) {
                    // only the things that decide when and where to listen are worth a note
                    if (k != "freq" && k != "times" && k != "zone" && k != "days") continue;
                    if (!have->value("remarks").contains(label + " " + n[k]))
                        differ << QString("%1 %2 (you have %3)").arg(label, n[k], have->value(k).isEmpty() ? "none" : have->value(k));
                } else {
                    took << QString("%1 %2 -> %3").arg(label, have->value(k).isEmpty() ? "none" : have->value(k), n[k]);
                    upd[k] = n[k];
                }
            }
            if (!took.isEmpty()) {
                SourceChange c{SourceChange::Update, have->value("id").toLongLong(), upd,
                               today + " source update: " + took.join("; ") + ".", have->value("name") + ": " + took.join("; ")};
                if (!differ.isEmpty()) c.line += " Source also lists " + differ.join("; ") + ".";
                changes << c;
            } else if (!differ.isEmpty()) {
                changes << SourceChange{SourceChange::Differs, have->value("id").toLongLong(), upd,
                                        today + " source lists " + differ.join("; ") + "; not changed.",
                                        have->value("name") + ": source lists " + differ.join("; ")};
            }
        }
        for (const Rec &r : rows) {
            QString sd = r.value("seed");
            if (sd.isEmpty() || fresh.contains(sd) || !r.value("source").startsWith("RRI ")) continue;
            if (r.value("remarks").contains("no longer on the source list")) continue;
            changes << SourceChange{SourceChange::Gone, r.value("id").toLongLong(), r,
                                    today + " source update: no longer on the source list (" + list_date +
                                        "); check before relying on it.",
                                    r.value("name") + " " + r.value("freq") + ": no longer on the list"};
        }
        db()->set_meta("nets_sources_checked", today);
        auto remember = [&]() {
            db()->set_meta("nets_source_list", QString::fromUtf8(QJsonDocument(top.value("nets").toArray()).toJson(QJsonDocument::Compact)));
        };
        if (changes.isEmpty()) {
            remember();
            mb::showinfo("Check sources", "Your net list is up to date with the sources (" + list_date + ").", app);
            app->setStatus("Check sources: no changes");
            return;
        }
        // show what would change, then apply
        QDialog dlg(app);
        dlg.setWindowTitle("Check sources");
        dlg.resize(820, 520);
        auto *col = new QVBoxLayout(&dlg);
        int na = 0, nu = 0, nd = 0, ng = 0;
        QString html = "<p>Net list on GitHub: <b>" + list_date.toHtmlEscaped() + "</b>.</p>";
        auto section = [&](SourceChange::Kind k, const QString &title) {
            QString part;
            for (const auto &c : changes)
                if (c.kind == k) part += "<li>" + c.what.toHtmlEscaped() + "</li>";
            if (!part.isEmpty()) html += "<p><b>" + title + "</b></p><ul>" + part + "</ul>";
        };
        for (const auto &c : changes)
            (c.kind == SourceChange::Add ? na : c.kind == SourceChange::Update ? nu : c.kind == SourceChange::Differs ? nd : ng)++;
        section(SourceChange::Update, QString("Updated (%1): boxes you never changed take the new values").arg(nu));
        section(SourceChange::Add, QString("New nets (%1)").arg(na));
        section(SourceChange::Differs, QString("Different from what you typed (%1): only noted, not changed").arg(nd));
        section(SourceChange::Gone, QString("No longer on the source list (%1): only noted, not deleted").arg(ng));
        auto *view = new QTextBrowser;
        view->setHtml(html);
        col->addWidget(view, 1);
        col->addWidget(new QLabel("Each net changed or noted gets a dated line added to the end of its notes."));
        auto *bb = new QDialogButtonBox;
        bb->addButton("Apply changes", QDialogButtonBox::AcceptRole);
        bb->addButton(QDialogButtonBox::Cancel);
        col->addWidget(bb);
        QObject::connect(bb, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
        QObject::connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
        if (dlg.exec() != QDialog::Accepted) {
            app->setStatus("Check sources: nothing changed");
            return;
        }
        for (const auto &c : changes) {
            if (c.kind == SourceChange::Add) {
                db()->net_store(c.rec);
                continue;
            }
            Rec r = c.rec;
            r["remarks"] = (r.value("remarks") + "\n" + c.line).trimmed();
            db()->net_store(r, c.id);
        }
        remember();
        rows = db()->net_list();
        update_net_names();
        show_rows();
        if (current) fill(collect_saved());
        app->setStatus(QString("Check sources: %1 updated, %2 added, %3 noted").arg(nu).arg(na).arg(nd + ng));
    }

    // ---- widths: each list column and box fits its longest entry plus 25%; Notes gets the rest
    void size_fields() {
        auto longest = [this](std::initializer_list<const char *> keys, int at_least) {
            int n = at_least;
            for (const Rec &r : rows)
                for (const char *k : keys) n = std::max<int>(n, r.value(k).size());
            return n;
        };
        auto chars = [](QWidget *w, int n, int extra) {
            QFontMetrics fm(w->font());
            int px = int(std::ceil(n * 1.25 * fm.averageCharWidth())) + extra;
            w->setFixedWidth(px);
        };
        // the form
        chars(region, longest({"region"}, 10), 34);
        chars(state, longest({"state"}, 5), 34);
        chars(abbrev, longest({"abbrev"}, 6), 12);
        chars(name, longest({"name"}, 20), 12);
        chars(freq, longest({"freq"}, 10), 12);
        chars(mode, longest({"mode"}, 7), 34);
        chars(time, 5, 12);
        int zl = 0;
        for (const auto &z : ZONES) zl = std::max<int>(zl, z.first.size());
        chars(zone, zl, 34);
        int sl = 0;
        for (int i = 0; i < status->count(); ++i) sl = std::max<int>(sl, status->itemText(i).size());
        chars(status, std::max(sl, longest({"status"}, 0)), 34);
        chars(contacted, 10, 12);
        chars(source, longest({"source"}, 20), 12);
        chars(link, longest({"link"}, 30), 12);
        // the list: header or longest cell, plus 25%
        QFontMetrics fm(table->font());
        QFontMetrics hm(table->horizontalHeader()->font());
        for (int c = 0; c < table->columnCount() - 1; ++c) {   // the last column (Notes) stretches
            int w = hm.horizontalAdvance(table->horizontalHeaderItem(c)->text()) + 24;
            for (int i = 0; i < table->rowCount(); ++i)
                if (QTableWidgetItem *it = table->item(i, c)) w = std::max(w, int(fm.horizontalAdvance(it->text()) * 1.25) + 12);
            table->setColumnWidth(c, w);
        }
    }

    void selected() {
        int row = table->currentRow();
        if (row < 0 || !table->item(row, 0) || !table->item(row, 0)->isSelected()) return;
        qint64 id = table->item(row, 0)->data(Qt::UserRole + 1).toLongLong();
        if (current && *current == id) return;
        if (!ok_to_leave()) {
            if (current) select_id(*current);
            return;
        }
        current = id;
        fill(collect_saved());
    }
};

QWidget *labelled(const QString &text, QWidget *w, QGridLayout *g, int row, int col, int span = 1) {
    auto *l = new QLabel(text);
    l->setBuddy(w);
    g->addWidget(l, row, col, Qt::AlignRight);
    g->addWidget(w, row, col + 1, 1, span, Qt::AlignLeft);
    return w;
}
} // namespace

void build_nets_tab(RadiogramApp *app, QWidget *page) {
    auto tab = std::make_shared<NetsTab>();
    NetsTab *t = tab.get();
    t->app = app;
    auto *col = new QVBoxLayout(page);
    col->setContentsMargins(6, 4, 6, 4);

    auto *title = new QLabel("<b>Traffic nets</b>: NTS area, region and section nets and other traffic nets across "
                             "the US and Canada. Click a net to see or change it; click a column title to sort.");
    title->setWordWrap(true);
    col->addWidget(title);

    auto *bar = new QHBoxLayout;
    bar->addWidget(new QLabel("Find"));
    t->find = new QLineEdit;
    t->find->setPlaceholderText("name, acronym, state, frequency, notes...");
    t->find->setClearButtonEnabled(true);
    bar->addWidget(t->find, 2);
    t->f_region = new QComboBox;
    t->f_mode = new QComboBox;
    t->f_day = new QComboBox;
    t->f_day->addItems({"Any day", "Today", "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"});
    bar->addWidget(t->f_region);
    bar->addWidget(t->f_mode);
    bar->addWidget(t->f_day);
    t->f_when = new QComboBox;
    t->f_when->addItems({"Any time", "On now", "Next 2 hours"});
    t->f_when->setToolTip("On now: started in the last 30 minutes. Next 2 hours: on now or starting within 2 hours. "
                          "The list updates every minute.");
    bar->addWidget(t->f_when);
    t->f_star = new QCheckBox("Starred only");
    bar->addWidget(t->f_star);
    auto *b_rem = new QPushButton("Reminders");
    b_rem->setToolTip("A reminder pops up before each starred net");
    bar->addWidget(b_rem);
    t->count = new QLabel;
    bar->addWidget(t->count);
    t->legend = new QLabel;
    t->legend->setToolTip("Green: the net started up to 30 minutes ago. Blue: it starts within the next hour. "
                          "Checked every minute, using the net's days and time zone.");
    bar->addWidget(t->legend);
    col->addLayout(bar);

    auto *split = new QSplitter(Qt::Vertical);
    t->table = new QTableWidget(0, 14);
    t->table->setObjectName("nets_table");
    t->table->setHorizontalHeaderLabels({"\u2605", "Region", "State", "Net", "Acronym", "Frequency", "Mode", "Start", "Zone",
                                         "Your time", "Days", "Status", "Checked in", "Notes"});
    t->table->setSelectionBehavior(QAbstractItemView::SelectRows);
    t->table->setSelectionMode(QAbstractItemView::ExtendedSelection);
    t->table->verticalHeader()->setVisible(false);
    t->table->horizontalHeader()->setStretchLastSection(true);
    t->table->setWordWrap(false);
    t->table->verticalHeader()->setDefaultSectionSize(t->table->fontMetrics().height() + 6);
    t->table->setAlternatingRowColors(true);
    t->table->sortByColumn(9, Qt::AscendingOrder);
    t->table->horizontalHeaderItem(0)->setToolTip("Starred nets: click a star to set or clear it");
    for (auto [c, w] : QList<QPair<int, int>>{{0, 28}, {1, 95}, {2, 50}, {3, 250}, {4, 70}, {5, 120}, {6, 60}, {7, 50},
                                               {8, 70}, {9, 160}, {10, 130}, {11, 80}, {12, 80}})
        t->table->setColumnWidth(c, w);
    split->addWidget(t->table);

    auto *box = new QGroupBox("Net");
    auto *boxcol = new QVBoxLayout(box);
    auto *formrow = new QHBoxLayout;
    boxcol->addLayout(formrow, 1);
    auto *left = new QWidget;
    left->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Preferred);
    auto *g = new QGridLayout(left);
    g->setContentsMargins(0, 0, 0, 0);
    formrow->addWidget(left, 0, Qt::AlignTop);
    t->region = new QComboBox;
    t->region->setEditable(true);
    t->region->setMinimumContentsLength(12);
    t->region->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    for (const auto &r : REGIONS) {
        t->region->addItem(r.first);
        t->region->setItemData(t->region->count() - 1, r.second, Qt::ToolTipRole);
    }
    t->region->setToolTip("1RN to 12RN: the NTS regions, with the area each reports to (EAN / CAN / WAN = "
                          "Eastern, Central and Western Area). Region 10 was TEN, 11 was ECN (Eastern Canada), "
                          "12 is TWN. Type your own if none fits.");
    t->state = new QComboBox;
    t->state->setEditable(true);
    t->state->setMinimumContentsLength(6);
    t->state->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    t->state->addItem("");
    for (const auto &kv : consts::dictItems("STATES")) t->state->addItem(kv.first.toString());
    for (const char *p : {"AB", "BC", "MB", "SK", "ON", "QC", "NB", "NS", "PE", "NL"}) t->state->addItem(p);
    t->state->setToolTip("Two-letter state or Canadian province; leave empty for an area or region net. Two states: NC/SC");
    t->name = new QLineEdit;
    t->abbrev = new QLineEdit;
    t->abbrev->setMaximumWidth(110);
    t->freq = new QLineEdit;
    t->freq->setToolTip("MHz, e.g. 3.952 or 146.760 PL 100.0. Put other frequencies in Notes (Alt. 7.232)");
    t->mode = new QComboBox;
    t->mode->setEditable(true);
    t->mode->addItems({"", "SSB", "CW", "FM", "Digital", "DMR", "D-STAR", "Fusion", "Winlink"});
    t->time = new QLineEdit;
    t->time->setMaximumWidth(80);
    t->time->setToolTip("Start time, 24-hour HHMM (1930) or 7:30 PM, in the zone beside it");
    t->zone = new QComboBox;
    for (const auto &z : ZONES) t->zone->addItem(z.first);
    t->zone->setToolTip("UTC, or the local time zone the net keeps (local nets usually follow daylight time)");
    t->your_time = new QLabel;
    t->status = new QComboBox;
    t->status->setEditable(true);
    t->status->addItems({"", "Confirmed", "NTS Confirmed", "Not heard", "Non-NTS Net"});
    t->status->setToolTip("Confirmed: you heard or checked in to it at this time and frequency. NTS Confirmed: confirmed, "
                          "and it handles NTS traffic. Not heard: you listened and it was not there. Non-NTS Net: it meets, "
                          "but is not part of the NTS");
    t->contacted = new QLineEdit;
    t->contacted->setMaximumWidth(110);
    t->contacted->setToolTip("The last date you checked in, mm/dd/yyyy");
    t->source = new QLineEdit;
    t->link = new QLineEdit;
    t->link->setPlaceholderText("https://...");
    t->link->setToolTip("The net's web page, to check its current time and frequency");
    t->star = new QCheckBox("\u2605 Starred");
    t->star->setToolTip("Starred nets get a reminder before they start (Reminders button) and show with Starred only");
    t->log_info = new QLabel;
    t->notes = new QPlainTextEdit;
    t->notes->setTabChangesFocus(true);
    t->notes->setMinimumHeight(60);

    // one row per line: label, then its boxes at their own widths
    auto line = [](std::initializer_list<QPair<QString, QWidget *>> parts, bool stretch = true) {
        auto *w = new QWidget;
        auto *h = new QHBoxLayout(w);
        h->setContentsMargins(0, 0, 0, 0);
        bool first = true;
        for (const auto &[lbl, wid] : parts) {
            if (!lbl.isEmpty()) {
                if (!first) h->addSpacing(12);
                auto *l = new QLabel(lbl);
                l->setBuddy(wid);
                h->addWidget(l);
            }
            h->addWidget(wid);
            first = false;
        }
        if (stretch) h->addStretch(1);
        return w;
    };
    labelled("Region", line({{"", t->region}, {"State", t->state}, {"Acronym", t->abbrev}}), g, 0, 0);
    labelled("Net name", t->name, g, 1, 0);
    labelled("Frequency", line({{"", t->freq}, {"Mode", t->mode}}), g, 2, 0);
    labelled("Start time", line({{"", t->time}, {"", t->zone}, {"", t->your_time}}), g, 3, 0);
    auto *drow = new QHBoxLayout;
    drow->setContentsMargins(0, 0, 0, 0);
    t->daily = new QCheckBox("Daily");
    drow->addWidget(t->daily);
    for (const QString &d : DAY_NAMES) {
        auto *c = new QCheckBox(d);
        t->day_boxes << c;
        drow->addWidget(c);
    }
    drow->addStretch(1);
    auto *dw = new QWidget;
    dw->setLayout(drow);
    labelled("Days", dw, g, 4, 0);
    auto *today = new QPushButton("Today");
    today->setToolTip("Put today's date in Checked in");
    labelled("Status", line({{"", t->status}, {"", t->star}, {"Checked in", t->contacted}, {"", today}}), g, 5, 0);
    labelled("Source", t->source, g, 6, 0);
    auto *b_open = new QPushButton("Open");
    b_open->setToolTip("Open the web page in your browser");
    labelled("Web page", line({{"", t->link}, {"", b_open}}), g, 7, 0);
    t->b_log = new QPushButton("Log check-in...");
    t->b_log->setToolTip("Record a check-in to this net: date, time and the messages sent and received");
    t->b_history = new QPushButton("Check-in log...");
    t->b_history->setToolTip("See, change or delete this net's check-ins");
    labelled("Check-ins", line({{"", t->b_log}, {"", t->b_history}, {"", t->log_info}}), g, 8, 0);
    // Notes beside the boxes, taking all the room they leave
    auto *ncol = new QVBoxLayout;
    auto *nl = new QLabel("Notes");
    nl->setBuddy(t->notes);
    ncol->addWidget(nl);
    ncol->addWidget(t->notes, 1);
    formrow->addSpacing(8);
    formrow->addLayout(ncol, 1);
    g->setColumnStretch(1, 1);
    auto *btns = new QHBoxLayout;
    auto *b_new = new QPushButton("New net");
    auto *b_save = new QPushButton("Save");
    auto *b_del = new QPushButton("Delete");
    btns->addWidget(b_new);
    btns->addWidget(b_save);
    btns->addWidget(b_del);
    btns->addSpacing(16);
    auto *b_map = new QPushButton("Show on map");
    b_map->setToolTip("Show the net's region (and state or province) on the Map tab");
    btns->addWidget(b_map);
    btns->addStretch(1);
    auto *b_src = new QPushButton("Check sources");
    b_src->setToolTip("Get the newest net list (kept on GitHub with the program, from the RRI and other net lists), "
                      "see what changed, and update your nets. Each change adds a dated line to the net's notes.");
    btns->addWidget(b_src);
    auto *b_exp = new QPushButton("Export...");
    b_exp->setToolTip("Write the selected nets, the nets shown in the list, or all nets to a CSV file or a PDF");
    btns->addWidget(b_exp);
    boxcol->addLayout(btns);
    split->addWidget(box);
    split->setStretchFactor(0, 3);
    split->setStretchFactor(1, 1);
    col->addWidget(split, 1);

    // wiring
    QObject::connect(t->find, &QLineEdit::textChanged, page, [t]() { t->show_rows(); });
    for (QComboBox *c : {t->f_region, t->f_mode, t->f_day, t->f_when})
        QObject::connect(c, &QComboBox::currentIndexChanged, page, [t]() { t->show_rows(); });
    QObject::connect(t->f_star, &QCheckBox::toggled, page, [t]() { t->show_rows(); });
    QObject::connect(t->table, &QTableWidget::cellClicked, page, [t](int row, int col) {
        if (col == 0 && t->table->item(row, 0)) t->toggle_star(t->table->item(row, 0)->data(Qt::UserRole + 1).toLongLong());
    });
    QObject::connect(t->star, &QCheckBox::toggled, page, [t]() { t->changed(); });
    QObject::connect(t->link, &QLineEdit::textEdited, page, [t]() { t->changed(); });
    QObject::connect(t->link, &QLineEdit::returnPressed, page, [t]() { t->open_link(); });
    QObject::connect(b_open, &QPushButton::clicked, page, [t]() { t->open_link(); });
    QObject::connect(t->b_log, &QPushButton::clicked, page, [t]() { t->log_check_in(); });
    QObject::connect(t->b_history, &QPushButton::clicked, page, [t]() { t->show_history(); });
    QObject::connect(b_map, &QPushButton::clicked, page, [t]() { t->show_on_map(); });
    QObject::connect(b_src, &QPushButton::clicked, page, [t]() { t->check_sources(); });
    auto *rmenu = new QMenu(b_rem);
    QAction *a_on = rmenu->addAction("Remind me before starred nets");
    a_on->setCheckable(true);
    QMenu *lead = rmenu->addMenu("How long before");
    auto *lead_group = new QActionGroup(lead);
    for (int mins : {5, 10, 15, 30, 60}) {
        QAction *a = lead->addAction(QString("%1 minutes").arg(mins));
        a->setCheckable(true);
        a->setData(mins);
        lead_group->addAction(a);
    }
    QAction *a_sound = rmenu->addAction("Play a sound");
    a_sound->setCheckable(true);
    QObject::connect(rmenu, &QMenu::aboutToShow, rmenu, [a_on, a_sound, lead_group]() {
        a_on->setChecked(NetsTab::remind_on());
        a_sound->setChecked(NetsTab::remind_sound());
        for (QAction *a : lead_group->actions()) a->setChecked(a->data().toInt() == NetsTab::remind_minutes());
    });
    auto set_cfg = [](const QString &k, const QJsonValue &v) {
        QJsonObject cfg = load_config();
        cfg[k] = v;
        save_config(cfg);
    };
    QObject::connect(a_on, &QAction::toggled, rmenu, [set_cfg](bool on) { set_cfg("nets_remind", on); });
    QObject::connect(a_sound, &QAction::toggled, rmenu, [set_cfg](bool on) { set_cfg("nets_remind_sound", on); });
    QObject::connect(lead_group, &QActionGroup::triggered, rmenu, [set_cfg, t](QAction *a) {
        set_cfg("nets_remind_min", a->data().toInt());
        t->reminded.clear();
    });
    b_rem->setMenu(rmenu);
    QObject::connect(t->table, &QTableWidget::itemSelectionChanged, page, [t]() { t->selected(); });
    for (QLineEdit *e : {t->name, t->abbrev, t->freq, t->time, t->contacted, t->source})
        QObject::connect(e, &QLineEdit::textEdited, page, [t]() { t->changed(); });
    for (QComboBox *c : {t->region, t->state, t->mode, t->zone, t->status})
        QObject::connect(c, &QComboBox::currentTextChanged, page, [t]() { t->changed(); });
    QObject::connect(t->notes, &QPlainTextEdit::textChanged, page, [t]() { t->changed(); });
    QObject::connect(t->state, &QComboBox::currentTextChanged, page, [t](const QString &s) {
        // a state fills in its region when none is chosen
        if (t->loading || !t->region->currentText().trimmed().isEmpty()) return;
        QString st = s.trimmed().toUpper().left(2);
        for (const auto &r : REGIONS)
            if (r.first.contains('/') && r.second.split(QRegularExpression("[^A-Z]+")).contains(st)) {
                t->region->setCurrentText(r.first);
                return;
            }
    });
    QObject::connect(t->daily, &QCheckBox::toggled, page, [t](bool on) {
        if (t->loading) return;
        t->set_days(on ? 127 : 0);
        t->changed();
    });
    for (QCheckBox *c : t->day_boxes)
        QObject::connect(c, &QCheckBox::toggled, page, [t]() {
            if (t->loading) return;
            t->loading = true;
            t->daily->setChecked(t->get_days() == 127);
            t->loading = false;
            t->changed();
        });
    QObject::connect(today, &QPushButton::clicked, page, [t]() {
        t->contacted->setText(QDate::currentDate().toString("MM/dd/yyyy"));
        t->changed();
    });
    QObject::connect(b_new, &QPushButton::clicked, page, [t]() { t->new_net(); });
    QObject::connect(b_save, &QPushButton::clicked, page, [t]() { t->save(); });
    QObject::connect(b_del, &QPushButton::clicked, page, [t]() { t->delete_net(); });
    auto *menu = new QMenu(b_exp);
    for (const QString &fmt : {QString("CSV"), QString("PDF")}) {
        QMenu *m = menu->addMenu(fmt == "CSV" ? "CSV file (spreadsheet)" : "PDF (to print)");
        for (const auto &[label, which] : QList<QPair<QString, int>>{
                 {"Selected nets", 0}, {"Nets shown in the list", 1}, {"All nets", 2}}) {
            int w = which;
            QString f = fmt;
            m->addAction(label, page, [t, f, w]() { t->export_nets(f, w); });
        }
    }
    b_exp->setMenu(menu);

    // the tab lives as long as its page
    QObject::connect(page, &QObject::destroyed, [tab]() {});
    app->nets_refresh = [t]() {
        t->current.reset();
        t->dirty = false;
        t->reload();
        t->fill(Rec());
    };
    t->timer.setInterval(60 * 1000);
    QObject::connect(&t->timer, &QTimer::timeout, page, [t]() {
        if (t->f_when->currentIndex() > 0) t->show_rows();
        else t->recolor();
        t->check_reminders();
    });
    t->timer.start();
    app->nets_retime = [t]() {
        t->show_rows();
        t->update_your_time();
    };
    t->net_names = new QStringListModel(page);
    t->hook_station_log("rcvd_net");
    t->hook_station_log("sent_net");
    app->nets_refresh();
    QTimer::singleShot(5000, page, [t]() { t->check_reminders(); });
}
