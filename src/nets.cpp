// Nets tab: see nets.h.
#include "nets.h"
#include "app.h"
#include "consts.h"
#include "core.h"
#include "pdf.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDate>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QMenu>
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
    QComboBox *f_region = nullptr, *f_mode = nullptr, *f_day = nullptr;
    QLabel *count = nullptr, *legend = nullptr;
    QTimer timer;
    // the form
    QComboBox *region = nullptr, *state = nullptr, *mode = nullptr, *zone = nullptr, *status = nullptr;
    QLineEdit *name = nullptr, *abbrev = nullptr, *freq = nullptr, *time = nullptr, *contacted = nullptr,
              *source = nullptr;
    QLabel *your_time = nullptr;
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
        show_rows();
    }

    bool matches(const Rec &r) {
        if (f_region->currentIndex() > 0 && r.value("region") != f_region->currentText()) return false;
        if (f_mode->currentIndex() > 0 && r.value("mode") != f_mode->currentText()) return false;
        if (int d = f_day->currentIndex(); d > 0) {
            int want = d == 1 ? QDate::currentDate().dayOfWeek() % 7 : d - 2;   // Qt: Mon 1 .. Sun 7
            int m = days_mask(r.value("days"));
            if (m && !(m & (1 << want))) return false;
        }
        QString term = find->text().trimmed();
        if (term.isEmpty()) return true;
        for (const char *k : {"region", "state", "name", "abbrev", "freq", "mode", "days", "status", "remarks", "source"})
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
            auto *first = new NumItem(r.value("region"), region_key(r.value("region")) * 100.0 +
                                                             (r.value("state").isEmpty() ? 0 : 1));
            first->setData(Qt::UserRole + 1, r.value("id").toLongLong());
            put(0, first);
            put(1, new QTableWidgetItem(r.value("state")));
            put(2, new QTableWidgetItem(r.value("name")));
            put(3, new QTableWidgetItem(r.value("abbrev")));
            put(4, new NumItem(r.value("freq"), first_freq(r.value("freq"))));
            put(5, new QTableWidgetItem(r.value("mode")));
            put(6, new QTableWidgetItem(r.value("times")));
            put(7, new QTableWidgetItem(r.value("zone")));
            int key = 0;
            QString yt = your_time_text(r, &key);
            put(8, new NumItem(yt, key));
            int dm = days_mask(r.value("days"));
            put(9, new QTableWidgetItem(dm ? days_text(dm) : r.value("days")));
            put(10, new QTableWidgetItem(r.value("status")));
            put(11, new QTableWidgetItem(r.value("contacted")));
            QString nt = r.value("remarks");
            auto *ni = new QTableWidgetItem(nt.section('\n', 0, 0));
            ni->setToolTip(nt + (r.value("source").isEmpty() ? QString() : "\n\nSource: " + r.value("source")));
            put(12, ni);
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
                if (c != 12) it->setToolTip(tip);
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
                                   "Your time", "Days", "Status", "Checked in", "Notes", "Source"};
        auto cells = [this](const Rec &r) {
            int dm = days_mask(r.value("days"));
            return QStringList{r.value("region"), r.value("state"), r.value("name"), r.value("abbrev"),
                               r.value("freq"), r.value("mode"), r.value("times"), r.value("zone"),
                               your_time_text(r), dm ? days_text(dm) : r.value("days"), r.value("status"),
                               r.value("contacted"), r.value("remarks"), r.value("source")};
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
    g->addWidget(w, row, col + 1, 1, span);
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
    t->count = new QLabel;
    bar->addWidget(t->count);
    t->legend = new QLabel;
    t->legend->setToolTip("Green: the net started up to 30 minutes ago. Blue: it starts within the next hour. "
                          "Checked every minute, using the net's days and time zone.");
    bar->addWidget(t->legend);
    col->addLayout(bar);

    auto *split = new QSplitter(Qt::Vertical);
    t->table = new QTableWidget(0, 13);
    t->table->setObjectName("nets_table");
    t->table->setHorizontalHeaderLabels({"Region", "State", "Net", "Acronym", "Frequency", "Mode", "Start", "Zone",
                                         "Your time", "Days", "Status", "Checked in", "Notes"});
    t->table->setSelectionBehavior(QAbstractItemView::SelectRows);
    t->table->setSelectionMode(QAbstractItemView::ExtendedSelection);
    t->table->verticalHeader()->setVisible(false);
    t->table->horizontalHeader()->setStretchLastSection(true);
    t->table->setWordWrap(false);
    t->table->verticalHeader()->setDefaultSectionSize(t->table->fontMetrics().height() + 6);
    t->table->setAlternatingRowColors(true);
    t->table->sortByColumn(8, Qt::AscendingOrder);
    for (auto [c, w] : QList<QPair<int, int>>{{0, 95}, {1, 50}, {2, 250}, {3, 70}, {4, 120}, {5, 60}, {6, 50}, {7, 70},
                                               {8, 160}, {9, 130}, {10, 80}, {11, 80}})
        t->table->setColumnWidth(c, w);
    split->addWidget(t->table);

    auto *box = new QGroupBox("Net");
    auto *g = new QGridLayout(box);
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
    t->status->addItems({"", "Confirmed", "Not heard"});
    t->status->setToolTip("Confirmed: you heard or checked in to it at this time and frequency. Not heard: you listened and it was not there");
    t->contacted = new QLineEdit;
    t->contacted->setMaximumWidth(110);
    t->contacted->setToolTip("The last date you checked in, mm/dd/yyyy");
    t->source = new QLineEdit;
    t->notes = new QPlainTextEdit;
    t->notes->setTabChangesFocus(true);
    t->notes->setMaximumHeight(70);

    labelled("Region", t->region, g, 0, 0);
    labelled("State", t->state, g, 0, 2);
    labelled("Acronym", t->abbrev, g, 0, 4);
    labelled("Net name", t->name, g, 1, 0, 5);
    labelled("Frequency", t->freq, g, 2, 0);
    labelled("Mode", t->mode, g, 2, 2);
    auto *trow = new QHBoxLayout;
    trow->addWidget(t->time);
    trow->addWidget(t->zone);
    trow->addWidget(t->your_time, 1);
    auto *tw = new QWidget;
    tw->setLayout(trow);
    trow->setContentsMargins(0, 0, 0, 0);
    labelled("Start time", tw, g, 3, 0, 5);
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
    labelled("Days", dw, g, 4, 0, 5);
    auto *crow = new QHBoxLayout;
    crow->setContentsMargins(0, 0, 0, 0);
    crow->addWidget(new QLabel("Status"));
    crow->addWidget(t->status);
    crow->addSpacing(16);
    crow->addWidget(new QLabel("Checked in"));
    crow->addWidget(t->contacted);
    auto *today = new QPushButton("Today");
    today->setToolTip("Put today's date in Checked in");
    crow->addWidget(today);
    crow->addSpacing(16);
    crow->addWidget(new QLabel("Source"));
    crow->addWidget(t->source, 1);
    auto *cw = new QWidget;
    cw->setLayout(crow);
    labelled("", cw, g, 5, 0, 5);
    labelled("Notes", t->notes, g, 6, 0, 5);
    g->setColumnStretch(1, 3);
    g->setColumnStretch(3, 1);
    g->setColumnStretch(5, 0);
    auto *btns = new QHBoxLayout;
    auto *b_new = new QPushButton("New net");
    auto *b_save = new QPushButton("Save");
    auto *b_del = new QPushButton("Delete");
    btns->addWidget(b_new);
    btns->addWidget(b_save);
    btns->addWidget(b_del);
    btns->addStretch(1);
    auto *b_exp = new QPushButton("Export...");
    b_exp->setToolTip("Write the selected nets, the nets shown in the list, or all nets to a CSV file or a PDF");
    btns->addWidget(b_exp);
    g->addLayout(btns, 7, 0, 1, 6);
    split->addWidget(box);
    split->setStretchFactor(0, 3);
    split->setStretchFactor(1, 1);
    col->addWidget(split, 1);

    // wiring
    QObject::connect(t->find, &QLineEdit::textChanged, page, [t]() { t->show_rows(); });
    for (QComboBox *c : {t->f_region, t->f_mode, t->f_day})
        QObject::connect(c, &QComboBox::currentIndexChanged, page, [t]() { t->show_rows(); });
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
    QObject::connect(&t->timer, &QTimer::timeout, page, [t]() { t->recolor(); });
    t->timer.start();
    app->nets_retime = [t]() {
        t->show_rows();
        t->update_your_time();
    };
    app->nets_refresh();
}
