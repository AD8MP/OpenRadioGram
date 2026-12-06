// Port of openradiogram.py lines 3495-4345: service messages, the ICS 213 as a radiogram,
// the ICS 309 log, voice sending and books.
#include "core.h"
#include "consts.h"
#include <algorithm>

using namespace py;

QString service_text(const QString &kind, const Rec &rec, const QString &reason, const QString &when,
                     const QString &method) {
    QString num = figures_of(rec.value("number")), name = last_name(rec.value("to_name"));
    QStringList words;
    if (kind == "undeliverable") {
        words = QStringList{"ARL", "SIXTY", "SEVEN", num, name} + split(reason.toUpper());
    } else if (kind == "delivered") {
        words = QStringList{"ARL", "FORTY", "SEVEN", num, name} +
                split((!when.isEmpty() ? when : log_short(rec.value("dlvd_dt"))).toUpper());
    } else {
        QStringList got = QStringList{rec.value("rcvd_from")} + split(log_short(rec.value("rcvd_dt")));
        QStringList went;
        QString how;
        if (!rec.value("sent_to").isEmpty()) {
            went = QStringList{rec.value("sent_to")} + split(log_short(rec.value("sent_dt")));
            how = !method.isEmpty() ? method : rec.value("sent_net");
        } else {
            went = QStringList{name} + split(log_short(rec.value("dlvd_dt")));
            how = !method.isEmpty() ? method : QString("PHONE");
        }
        words = QStringList{"ARL", "NINETY", "FOUR", num, name} + got + went + split(how.toUpper());
    }
    words.removeAll(QString());
    return words.join(' ');
}

QString ics_ref(const Rec &rec) {
    QString date = ics_date(rec.value("date_filed"), -1);
    QString t = tidy_time(rec.value("time_filed"));
    auto m = fullmatch("(\\d{2})/(\\d{2})/(\\d{4})", date);
    auto mt = fullmatch("(\\d{4})([A-Z]*)", t);
    if (!(m.hasMatch() && mt.hasMatch())) return QString();
    QString z = mt.captured(2).left(1);
    return m.captured(3) + m.captured(1) + m.captured(2) + mt.captured(1) + (z.isEmpty() ? "L" : z);
}

static QString joinParts(const QStringList &parts) {
    QStringList o;
    for (const auto &p : parts) if (!p.trimmed().isEmpty()) o << squash(p);
    return o.join(' ');
}

QList<QPair<QString, QString>> ics_fields(const Rec &rec) {
    QList<QPair<QString, QString>> out;
    auto add = [&](const QString &n, const QString &text) { if (!text.isEmpty()) out.append({n, text}); };
    add("1", joinParts({rec.value("incident_name")}));
    if (!rec.value("to_position").isEmpty()) add("2", joinParts({rec.value("to_name"), rec.value("to_position")}));
    if (!rec.value("from_position").isEmpty()) add("3", joinParts({rec.value("from_name"), rec.value("from_position")}));
    add("4", joinParts({rec.value("subject")}));
    add("5", !rec.value("date_filed").isEmpty() ? tidy_date(rec.value("date_filed")) : QString());
    add("6", tidy_time(rec.value("time_filed")));
    add("7", joinParts({rec.value("message")}));
    QString approver = joinParts({rec.value("approved_name"), rec.value("approved_position")});
    QString ap = rec.value("approved_position").trimmed();
    if (!approver.isEmpty() && rec.value("approved_name").trimmed() == rec.value("from_name").trimmed() &&
        (ap.isEmpty() || ap == rec.value("from_position").trimmed()))
        approver = "SAME";
    add("8", approver);
    return out;
}

QPair<Rec, QStringList> ics_radiogram(const Rec &rec, const Rec &my) {
    auto fields = ics_fields(rec);
    QString ref = ics_ref(rec);
    QStringList words;
    if (!ref.isEmpty()) words << ref;
    for (const auto &f : fields) { words << f.first; words += split(f.second); }
    QDateTime utc = QDateTime::currentDateTimeUtc();
    Rec rg;
    for (const auto &c : COLUMNS) rg[c] = "";
    for (auto it = my.begin(); it != my.end(); ++it) rg[it.key()] = it.value();
    rg["number"] = number_ok(rec.value("number")) ? rec.value("number") : QString();
    rg["precedence"] = rec.value("precedence");
    rg["hx_code"] = "HXI";
    rg["station_origin"] = my.value("rx_station");
    rg["place_origin"] = place_from_city(my.value("rx_city"));
    rg["time_filed"] = utc.toString("HHmm") + "Z";
    rg["date_filed"] = MONTHS[utc.date().month() - 1] + " " + QString::number(utc.date().day());
    rg["to_name"] = rec.value("to_name");
    rg["body"] = words.join(' ');
    rg["signature"] = rec.value("from_name");
    rg["check_text"] = QString::number(words.size());
    rg["exception"] = words.size() > WORD_LIMIT ? "X" : "";
    QStringList pre;
    for (const auto &x : {rg["number"], rg["precedence"], QString("HXI"), rg["station_origin"], rg["check_text"],
                          rg["place_origin"], rg["time_filed"], rg["date_filed"]})
        if (!x.isEmpty()) pre << x;
    QStringList lines = {pre.join(' '), rg["to_name"], "BT"};
    if (!ref.isEmpty()) lines << ref;
    for (const auto &f : fields) {
        QStringList w = wrap(f.first + " " + f.second, WINLINK_WIDTH, QString(), "  ");
        if (w.isEmpty()) w << f.first;
        lines += w;
    }
    lines += QStringList{"BT", rg["signature"], "AR"};
    lines.removeAll(QString());
    return {rg, lines};
}

QString winlink_ics213_text(const Rec &rec, const Rec &my) {
    QStringList words = split(rec.value("message"));
    QString date = !rec.value("date_filed").isEmpty() ? tidy_date(rec.value("date_filed")) : QString();
    QStringList pre;
    for (const auto &x : {rec.value("number"), rec.value("precedence"), QString("HXI"), my.value("rx_station"),
                          words.isEmpty() ? QString() : QString::number(words.size()),
                          place_from_city(my.value("rx_city")), tidy_time(rec.value("time_filed")), date})
        if (!x.isEmpty()) pre << x;
    auto join2 = [](const QStringList &l) {
        QStringList o;
        for (const auto &x : l) if (!x.isEmpty()) o << x;
        return o.join("  ");
    };
    QStringList lines = {pre.join(' '), "TO"};
    lines += wl_hang("", join2({rec.value("to_name"), rec.value("to_position")}));
    lines << "FM";
    lines += wl_hang("", join2({rec.value("from_name"), rec.value("from_position")}));
    QString subj = join2({rec.value("subject"), tidy_time(rec.value("time_filed"))});
    if (!subj.isEmpty()) lines += wl_hang("", subj);
    lines << "BT";
    lines += wl_words(words);
    lines += QStringList{"BT", "AR"};
    return lines.join('\n') + "\n";
}

QDateTime log_when(const QString &date_text, const QString &time_text, const QDateTime &year_hint) {
    QString d = ics_date(date_text, year_hint.isValid() ? year_hint.date().year() : 0);
    auto m = fullmatch("(\\d{2})/(\\d{2})/(\\d{4})", d);
    if (!m.hasMatch()) return QDateTime();
    int mon = m.captured(1).toInt(), day = m.captured(2).toInt(), yr = m.captured(3).toInt();
    auto t = match("(\\d{2})(\\d{2})", tidy_time(time_text));
    int hh = 0, mm = 0;
    if (t.hasMatch()) { hh = t.captured(1).toInt(); mm = t.captured(2).toInt(); }
    QDate dd(yr, mon, day);
    if (!dd.isValid()) return QDateTime();
    QDateTime when(dd, QTime(std::min(hh, 23), std::min(mm, 59)), QTimeZone::utc());
    if (year_hint.isValid() && year_hint.secsTo(when) > 183LL * 86400) {
        QDate d2(yr - 1, mon, day);
        if (!d2.isValid()) return QDateTime();
        when = QDateTime(d2, when.time(), QTimeZone::utc());
    }
    return when;
}

QString log309_time(const QDateTime &when, const QString &time_text) {
    auto t = fullmatch("(\\d{4})([A-Z]*)", tidy_time(time_text));
    return when.toString("MM/dd/yyyy") + (t.hasMatch() ? " " + t.captured(1) + t.captured(2) : QString());
}

QList<LogEntry> comm_log_entries(const QList<Rec> &radiograms, const QList<Rec> &ics, const QDate &start,
                                 const QDate &end, const QString &my_call) {
    QList<LogEntry> out;
    auto add = [&](const QDateTime &when, const QString &hhmm, const QString &frm, const QString &frm_nr,
                   const QString &to, const QString &to_nr, const QString &msg) {
        if (when.isValid() && start <= when.date() && when.date() <= end)
            out.append({when, log309_time(when, hhmm), frm, frm_nr, to, to_nr, squash(msg)});
    };
    for (const Rec &r : radiograms) {
        QDateTime hint = QDateTime::fromString(r.value("created").left(19), Qt::ISODate);
        if (hint.isValid()) hint = QDateTime(hint.date(), hint.time(), QTimeZone::utc());
        QString about = "RADIOGRAM " + r.value("precedence") + " TO " + r.value("to_name") + ": " +
                        split(r.value("body")).mid(0, 8).join(' ');
        struct W { QString who, dt, year; bool incoming; };
        for (const W &w : {W{r.value("rcvd_from"), r.value("rcvd_dt"), r.value("rcvd_year"), true},
                           W{r.value("sent_to"), r.value("sent_dt"), r.value("sent_year"), false}}) {
            if (w.who.isEmpty() && w.dt.isEmpty()) continue;
            auto [date, hhmm] = split_log_date_time(w.dt);
            // the year kept with the date, else a guess from when the record was made
            QDateTime when = w.year.toInt() > 0 && !date.isEmpty() ? log_when(date + " " + w.year, hhmm, QDateTime())
                                                                   : log_when(date, hhmm, hint);
            if (w.incoming) add(when, hhmm, w.who, r.value("number"), my_call, "", about);
            else add(when, hhmm, my_call, r.value("number"), w.who, "", about);
        }
    }
    for (const Rec &r : ics) {
        add(log_when(r.value("date_filed"), r.value("time_filed"), QDateTime()), r.value("time_filed"),
            r.value("from_name"), r.value("number"), r.value("to_name"), "", "ICS 213: " + r.value("subject"));
        if (!r.value("replied_name").isEmpty() || !r.value("replied_dt").isEmpty()) {
            auto [date, hhmm] = split_ics_date_time(r.value("replied_dt"));
            add(log_when(date, hhmm, QDateTime()), hhmm, r.value("replied_name"), "", r.value("from_name"),
                r.value("number"), "ICS 213 REPLY: " + r.value("subject"));
        }
    }
    std::stable_sort(out.begin(), out.end(), [](const LogEntry &a, const LogEntry &b) { return a.when < b.when; });
    return out;
}

QString format_ics309(const Ics309Info &info, const QList<LogEntry> &entries) {
    QStringList lines = {"COMMUNICATIONS LOG (ICS 309)",
                         "1. INCIDENT NAME: " + info.incident,
                         "2. OPERATIONAL PERIOD: FROM " + info.from + " TO " + info.to,
                         "3. RADIO NET NAME OR POSITION/TACTICAL CALL: " + info.net,
                         "4. RADIO OPERATOR (NAME, CALL SIGN): " + info.operator_,
                         "5. COMMUNICATIONS LOG:", ""};
    QString head = ljust("DATE/TIME", 19) + " " + ljust("FROM", 14) + " " + ljust("MSG #", 7) + " " +
                   ljust("TO", 14) + " " + ljust("MSG #", 7) + " MESSAGE";
    lines << head << QString(head.size(), '-');
    for (const auto &e : entries)
        lines << ljust(e.time.left(19), 19) + " " + ljust(e.from.left(14), 14) + " " + ljust(e.from_nr.left(7), 7) +
                     " " + ljust(e.to.left(14), 14) + " " + ljust(e.to_nr.left(7), 7) + " " + e.message;
    if (entries.isEmpty()) lines << "(no messages in this period)";
    lines += QStringList{"", "6. PREPARED BY (NAME, CALL SIGN): " + info.operator_,
                         "   DATE/TIME PREPARED: " + info.prepared};
    return lines.join('\n') + "\n";
}

// ---------------------------------------------------------------- voice
static const QMap<QString, QString> &PHONETIC() {
    static QMap<QString, QString> m = consts::strMap("PHONETIC");
    return m;
}
static const QMap<QString, QString> PRECEDENCE_VOICE = {
    {"R", "ROUTINE"}, {"C", "CERTIFIED"}, {"W", "WELFARE"}, {"P", "PRIORITY"}, {"EMERGENCY", "EMERGENCY"}};

QString voice_precedence(const QString &p) {
    QString prec = norm_precedence(p);
    if (prec.startsWith("TEST ")) return "TEST " + PRECEDENCE_VOICE.value(prec.mid(5), prec.mid(5));
    return PRECEDENCE_VOICE.value(prec, prec);
}

static const QStringList MONTH_NAMES = {"JANUARY", "FEBRUARY", "MARCH", "APRIL", "MAY", "JUNE", "JULY", "AUGUST",
                                        "SEPTEMBER", "OCTOBER", "NOVEMBER", "DECEMBER"};
static const QMap<QString, QString> &STATES() {
    static QMap<QString, QString> m = consts::strMap("STATES");
    return m;
}
static const QSet<QString> &STATE_NAMES() {
    static QSet<QString> s = consts::strSet("STATE_NAMES");
    return s;
}
static const QMap<QString, QString> &STATE_ABBREVS2() {
    static QMap<QString, QString> m = consts::strMap("STATE_ABBREVS");
    return m;
}
static const QSet<QString> &NUMBER_WORDS() {
    static QSet<QString> s = consts::strSet("NUMBER_WORDS");
    return s;
}
static const QSet<QString> &STREET_ABBREVS() {
    static QSet<QString> s = consts::strSet("STREET_ABBREVS");
    return s;
}
static const QSet<QString> &STREET_WORDS() {
    static QSet<QString> s = consts::strSet("STREET_WORDS");
    return s;
}
static const QRegularExpression CALL_RE("^(?:[A-Z]{1,2}|[0-9][A-Z])[0-9][A-Z]{1,4}(?:/[A-Z0-9]+)?$");
static const QRegularExpression ZIP_RE("^\\d{5}(?:-\\d{4})?$");

QString voice_chars(const QString &s) {
    QStringList out;
    for (QChar c : s) {
        if (c.isSpace()) continue;
        out << PHONETIC().value(QString(c), QString(c));
    }
    return out.join(' ');
}

QString voice_spell(const QString &word) { return word + " I SPELL " + voice_chars(word); }

QString voice_figures(const QString &digits) {
    return (digits.size() == 1 ? "FIGURE " : "FIGURES ") + voice_chars(digits);
}

QPair<QString, bool> voice_group(const QString &g, bool spell) {
    if (g.isEmpty()) return {"", false};
    if (isdigit(g)) return {voice_figures(g), true};
    if (g.size() == 1 && g[0].isLetter()) return {"INITIAL " + PHONETIC().value(g, g), true};
    if (CALL_RE.match(g).hasMatch()) return {"AMATEUR CALL " + voice_chars(g), true};
    if (isalpha(g)) {
        if (NUMBER_WORDS().contains(g) || spell) return {voice_spell(g), true};
        return {g, false};
    }
    int lead = 0;
    while (lead < g.size() && g[lead] >= '0' && g[lead] <= '9') ++lead;
    QString intro = lead ? (lead == 1 ? "MIXED GROUP FIGURE " : "MIXED GROUP FIGURES ") : "MIXED GROUP ";
    return {intro + voice_chars(g), true};
}

QStringList voice_text_lines(const QStringList &words, int per_phrase) {
    QStringList lines, phrase;
    auto flush = [&]() {
        if (!phrase.isEmpty()) { lines << phrase.join(' '); phrase.clear(); }
    };
    for (const auto &w : words) {
        if (w == "ARL") { flush(); lines << "A R L"; continue; }
        auto [spoken, alone] = voice_group(w);
        if (alone) { flush(); lines << spoken; }
        else {
            phrase << spoken;
            if (phrase.size() >= per_phrase) flush();
        }
    }
    flush();
    return lines;
}

static QStringList tokens_of(const QString &s) {
    return s.split(QRegularExpression("[\\s,]+"), Qt::SkipEmptyParts);
}

static QPair<QStringList, QString> split_state(const QStringList &tokens) {
    if (!tokens.isEmpty() && STATES().contains(tokens.last()))
        return {tokens.mid(0, tokens.size() - 1), STATES().value(tokens.last())};
    for (int n : {3, 2, 1}) {
        if (tokens.size() >= n && STATE_NAMES().contains(lsliceFrom(tokens, -n).join(' ')))
            return {tokens.mid(0, tokens.size() - n), lsliceFrom(tokens, -n).join(' ')};
    }
    return {tokens, ""};
}

static QStringList voice_place(const QStringList &tokens, bool state_initials = false) {
    auto [city, state] = split_state(tokens);
    QStringList parts;
    for (const auto &t : city) parts << (isalpha(t) ? voice_spell(t) : voice_group(t).first);
    if (!state.isEmpty()) {
        if (state_initials) parts << "INITIALS " + voice_chars(STATE_ABBREVS2().value(state, state));
        else parts << state;
    }
    return parts;
}

static QStringList voice_name(const QString &line) {
    QStringList toks = tokens_of(line);
    int last = -1;
    for (int i = 0; i < toks.size(); ++i) if (isalpha(toks[i]) && toks[i].size() > 1) last = i;
    QStringList out;
    for (int i = 0; i < toks.size(); ++i) out << voice_group(toks[i], i == last).first;
    return out;
}

static QStringList voice_street(const QString &line) {
    QStringList out;
    for (const auto &t : tokens_of(line)) {
        if (STREET_ABBREVS().contains(t)) out << "INITIALS " + voice_chars(t);
        else if (isalpha(t) && t.size() > 1 && !STREET_WORDS().contains(t)) out << voice_spell(t);
        else out << voice_group(t).first;
    }
    return out;
}

static QString voice_zip(const QString &z) {
    if (z.contains('-')) {
        QString a = z.section('-', 0, 0), b = z.section('-', 1);
        return "FIGURES " + voice_chars(a) + " DASH I SPELL D A S H " + voice_chars(b);
    }
    return voice_figures(z);
}

QString voice_date(const QString &text) {
    QString t = text.toUpper();
    int month = -1;
    QString day;
    auto m = search("([A-Z]{3})[A-Z]*\\W*(\\d{1,2})", t);
    if (m.hasMatch() && MONTHS.contains(m.captured(1))) {
        month = MONTHS.indexOf(m.captured(1)); day = m.captured(2);
    } else {
        m = search("(\\d{1,2})\\W*([A-Z]{3})", t);
        if (m.hasMatch() && MONTHS.contains(m.captured(2))) {
            month = MONTHS.indexOf(m.captured(2)); day = m.captured(1);
        } else {
            m = match("(\\d{1,2})[/-](\\d{1,2})", t);
            if (m.hasMatch() && 1 <= m.captured(1).toInt() && m.captured(1).toInt() <= 12) {
                month = m.captured(1).toInt() - 1; day = m.captured(2);
            }
        }
    }
    if (month < 0) {
        QStringList o;
        for (const auto &g : tokens_of(t)) o << voice_group(g).first;
        return o.join(' ');
    }
    return MONTH_NAMES[month] + " " + voice_chars(QString::number(day.toInt()));
}

const QList<QPair<QString, QString>> VOICE_ENDINGS = {
    {"END NO MORE", "No more"}, {"END MORE", "More"}, {"END ONE MORE", "One more"}};

static QString voice_number(QString num) {
    QStringList pre = {"NUMBER"};
    if (num.startsWith("SVC")) { pre << "SERVICE"; num = num.mid(3).trimmed(); }
    pre << voice_chars(num);
    return pre.join(' ');
}

static const QList<QStringList> PREAMBLE_ITEMS = {{"precedence"}, {"hx_code", "hx_value"}, {"station_origin"},
                                                   {"check_text"}, {"place_origin"}, {"time_filed"}, {"date_filed"}};

static QStringList voice_preamble_item(const Rec &rec, const QStringList &item) {
    QString key = item[0];
    if (key == "precedence") return {voice_precedence(rec.value("precedence"))};
    if (key == "hx_code") {
        QStringList out;
        for (const auto &[code, detail] : hx_pairs(rec.value("hx_code"), rec.value("hx_value"))) {
            QString hx = voice_chars(code);
            if (!detail.isEmpty() && code == "HXF") hx += " " + voice_date(detail);
            else if (!detail.isEmpty()) {
                QStringList g;
                for (const auto &x : tokens_of(detail)) g << voice_chars(x);
                hx += " " + g.join(' ');
            }
            out << hx;
        }
        return out;
    }
    QString value = rec.value(key);
    if (value.isEmpty()) return {};
    if (key == "station_origin") return {voice_chars(value)};
    if (key == "check_text") {
        auto one = [](QString part) {
            part = part.trimmed();
            if (part.startsWith("ARL")) return "A R L " + voice_chars(part.mid(3).trimmed());
            return voice_chars(part);
        };
        QStringList parts;
        for (const auto &p : value.split('/')) parts << one(p);
        return {parts.join(" CORRECTED TO ")};
    }
    if (key == "place_origin") return voice_place(tokens_of(value));
    if (key == "time_filed") {
        QStringList g;
        for (const auto &x : tokens_of(value)) g << voice_chars(x);
        return {g.join(' ')};
    }
    return {voice_date(value)};
}

static QStringList voice_address(const Rec &rec) {
    QStringList lines;
    if (!rec.value("to_name").isEmpty()) lines << voice_name(rec.value("to_name")).join(' ');
    if (!rec.value("to_street").isEmpty()) lines << voice_street(rec.value("to_street")).join(' ');
    bool has_zip = false;
    if (!rec.value("to_city").isEmpty()) {
        QStringList toks = tokens_of(rec.value("to_city"));
        QString zipcode;
        int n = toks.size();
        if (n >= 3 && toks[n - 2] == "DASH" && full("\\d{5}", toks[n - 3]) && full("\\d{4}", toks[n - 1])) {
            zipcode = toks[n - 3] + "-" + toks[n - 1];
            toks = toks.mid(0, n - 3);
        } else if (!toks.isEmpty() && ZIP_RE.match(toks.last()).hasMatch()) {
            zipcode = toks.takeLast();
        }
        QStringList said = voice_place(toks);
        if (!zipcode.isEmpty()) { has_zip = true; said << voice_zip(zipcode); }
        lines << said.join(' ');
    }
    if (!rec.value("to_phone").isEmpty()) {
        QStringList groups;
        auto it = QRegularExpression("\\d+").globalMatch(rec.value("to_phone"));
        while (it.hasNext()) groups << voice_chars(it.next().captured());
        lines << QString(has_zip ? "FIGURES" : "TELEPHONE FIGURES") + " " + groups.join(" .. ");
    }
    if (!rec.value("to_email").isEmpty()) {
        static const QSet<QString> keep = {"ATSIGN", "DOT", "SLASH", "BACKSLASH", "POUNDSIGN", "COM", "ORG", "NET", "GOV", "EDU"};
        QStringList o;
        for (const auto &t : tokens_of(rec.value("to_email")))
            o << (keep.contains(t) ? t : voice_group(t, isalpha(t) && t.size() > 1).first);
        lines << "EMAIL " + o.join(' ');
    }
    if (!rec.value("handling").isEmpty())
        lines << (QStringList{"OP NOTE"} + voice_text_lines(split(rec.value("handling")))).join(' ');
    return lines;
}

static QStringList voice_signature(const Rec &rec) {
    QStringList lines;
    QStringList sig;
    for (const auto &s : splitlines(rec.value("signature"))) if (!s.trimmed().isEmpty()) sig << s;
    for (int i = 0; i < sig.size(); ++i) {
        if (i == 0) lines << voice_name(sig[i]).join(' ');
        else {
            QStringList g;
            for (const auto &x : tokens_of(sig[i])) g << voice_group(x).first;
            lines << g.join(' ');
        }
    }
    if (!rec.value("sig_op_note").isEmpty()) {
        lines << "OP NOTE";
        lines += voice_text_lines(split(rec.value("sig_op_note")));
    }
    return lines;
}

QString voice_radiogram_text(const Rec &r0, const QString &ending) {
    Rec rec = emails_atsign(r0);
    QStringList lines = {"[Preamble]", voice_number(rec.value("number"))};
    for (const auto &item : PREAMBLE_ITEMS) lines += voice_preamble_item(rec, item);
    lines += QStringList{"[short pause]", "", "[Address]"};
    lines += voice_address(rec);
    lines += QStringList{"BREAK", "[pause: listen for fills or a standby, then go on]", "", "[Text]"};
    lines += voice_text_lines(split(rec.value("body")));
    lines += QStringList{"BREAK", "", "[Signature]"};
    lines += voice_signature(rec);
    lines += QStringList{"", ending};
    return lines.join('\n') + "\n";
}

// ---------------------------------------------------------------- books
static const QList<QPair<QString, QStringList>> BOOK_PARTS = {
    {"address", {"to_name", "to_street", "to_city", "to_phone", "to_email", "handling"}},
    {"text", {"body"}},
    {"signature", {"signature", "sig_op_note"}}};
static const QMap<QString, QString> BOOK_ITEM_NAMES = {
    {"precedence", "precedence"}, {"hx_code", "HX"}, {"station_origin", "station of origin"},
    {"check_text", "check"}, {"place_origin", "place of origin"}, {"time_filed", "time filed"}, {"date_filed", "date"}};
const QRegularExpression BOOK_RE("^B(\\d+)$");

static bool book_same(const QList<Rec> &recs, const QStringList &keys) {
    QList<QStringList> norm;
    for (const auto &r : recs) {
        QStringList t;
        for (const auto &k : keys) t << squash(r.value(k).toUpper());
        norm << t;
    }
    for (const auto &n : norm) if (n != norm[0]) return false;
    return true;
}

BookPlan book_plan(const QList<Rec> &recs) {
    BookPlan p;
    for (const auto &i : PREAMBLE_ITEMS) (book_same(recs, i) ? p.fixed_items : p.var_items) << i;
    for (const auto &bp : BOOK_PARTS) if (book_same(recs, bp.second)) p.fixed.insert(bp.first);
    return p;
}

QList<Rec> book_sorted(const QList<Rec> &recs) {
    QList<Rec> out = recs;
    std::stable_sort(out.begin(), out.end(), [](const Rec &a, const Rec &b) {
        return sort_value("num", a.value("number")) < sort_value("num", b.value("number"));
    });
    return out;
}

QString expected_check(const QString &body, const QString &check) {
    QStringList words = split(body);
    while (!words.isEmpty() && words.last().toUpper() == "X") words.removeLast();
    QString n = words.isEmpty() ? QString() : QString::number(words.size());
    return (!n.isEmpty() && check.toUpper().startsWith("ARL")) ? "ARL " + n : n;
}

QStringList book_problems(const QList<Rec> &recs) {
    QStringList out;
    if (recs.size() < 2) out << "A book needs two or more radiograms.";
    QStringList numbers;
    for (const auto &r : recs) numbers << r.value("number");
    QStringList dup;
    for (const auto &x : numbers) if (numbers.count(x) > 1 && !dup.contains(x)) dup << x;
    std::sort(dup.begin(), dup.end());
    for (const auto &n : dup)
        out << "Number " + n + " is used by more than one radiogram of the book; each message of a book needs its own number.";
    for (const auto &r : recs) {
        QString want = expected_check(r.value("body"), r.value("check_text"));
        QString have = squash(r.value("check_text").toUpper());
        QString last = have.split('/').last();
        if (!want.isEmpty() && last != want && last != QString(want).replace("ARL ", "ARL"))
            out << "Number " + r.value("number") + ": the check is " + (have.isEmpty() ? "blank" : have) +
                       " but its text has " + split(want).last() + " groups (" + want +
                       "). Each check must match its message as it would be sent alone.";
    }
    return out;
}

QString book_summary(const QList<Rec> &recs) {
    BookPlan p = book_plan(recs);
    QStringList fixed_names, var_names = {"number"};
    for (const auto &i : p.fixed_items) {
        bool any = false;
        for (const auto &r : recs) if (!r.value(i[0]).isEmpty()) any = true;
        if (any) fixed_names << BOOK_ITEM_NAMES.value(i[0]);
    }
    for (const auto &bp : BOOK_PARTS) if (p.fixed.contains(bp.first)) fixed_names << bp.first;
    for (const auto &i : p.var_items) var_names << BOOK_ITEM_NAMES.value(i[0]);
    for (const auto &bp : BOOK_PARTS) if (!p.fixed.contains(bp.first)) var_names << bp.first;
    return "Sent once (fixed): " + (fixed_names.isEmpty() ? QString("nothing") : fixed_names.join(", ")) +
           "\nSent with each message (variable): " + var_names.join(", ");
}

static QStringList join_segments(const QList<QStringList> &segments) {
    QStringList out;
    for (const auto &seg : segments) {
        if (!out.isEmpty()) out << "BREAK";
        out += seg;
    }
    return out;
}

QString voice_book_text(const QList<Rec> &recs0, const QString &ending) {
    QList<Rec> recs;
    for (const auto &r : book_sorted(recs0)) recs << emails_atsign(r);
    BookPlan p = book_plan(recs);
    const Rec &first = recs[0];
    int count = recs.size();
    QStringList lines = {QString("[Book of %1: the fixed parts, sent once for all the messages]").arg(count),
                         "BOOK OF " + number_words(count)};
    for (const auto &item : p.fixed_items) lines += voice_preamble_item(first, item);
    lines << "[short pause]";
    if (p.fixed.contains("address")) lines += QStringList{"", "[Fixed address]"} + voice_address(first);
    if (p.fixed.contains("text")) {
        lines += QStringList{"BREAK", "", "[Fixed text]"} + voice_text_lines(split(first.value("body")));
        lines << "BREAK";
    } else if (p.fixed.contains("address") && p.fixed.contains("signature")) {
        lines << "BREAK";
    }
    if (p.fixed.contains("signature")) lines += QStringList{"", "[Fixed signature]"} + voice_signature(first);
    for (int i = 0; i < recs.size(); ++i) {
        const Rec &r = recs[i];
        if (lines.last() != "BREAK") lines << "BREAK";
        lines += QStringList{"[pause: listen for fills (\"in number " + r.value("number") + "\") or a standby]", "",
                             QString("[Message %1 of %2]").arg(i + 1).arg(count), voice_number(r.value("number"))};
        for (const auto &item : p.var_items) lines += voice_preamble_item(r, item);
        QList<QStringList> segments;
        if (!p.fixed.contains("address")) segments << voice_address(r);
        if (!p.fixed.contains("text")) segments << voice_text_lines(split(r.value("body")));
        if (!p.fixed.contains("signature")) segments << voice_signature(r);
        QList<QStringList> nonEmpty;
        for (const auto &s : segments) if (!s.isEmpty()) nonEmpty << s;
        lines += join_segments(nonEmpty);
    }
    QString end = ending;
    int at = end.indexOf("END");
    if (at >= 0) end.replace(at, 3, "END BOOK");
    lines += QStringList{"", end};
    return lines.join('\n') + "\n";
}

QString book_text(const QList<Rec> &recs0, const QString &book_id) {
    QList<Rec> recs;
    for (const auto &r : book_sorted(recs0)) recs << emails_atsign(r);
    BookPlan p = book_plan(recs);
    int width = PREVIEW_WIDTH;
    const Rec &first = recs[0];
    auto pre_units = [&](const Rec &rec, const QList<QStringList> &items) {
        Units units;
        for (const auto &item : items) {
            QString key = item[0];
            QString value = key == "hx_code" ? hx_text(rec) : rec.value(key);
            if (!value.isEmpty()) units.append({BOOK_ITEM_NAMES.value(key).toUpper() + ":", value});
        }
        return units;
    };
    auto part = [&](const Rec &rec, const QString &name) {
        QStringList out;
        if (name == "address") {
            QStringList to_rows;
            for (const char *k : {"to_name", "to_street", "to_city"}) if (!rec.value(k).isEmpty()) to_rows << rec.value(k);
            if (!rec.value("to_phone").isEmpty()) to_rows << "TEL: " + rec.value("to_phone");
            if (!rec.value("to_email").isEmpty()) to_rows << "EMAIL: " + rec.value("to_email");
            out += titled("TO:", to_rows);
            if (!rec.value("handling").isEmpty()) {
                QStringList w = wrap(rec.value("handling"), width - 10);
                if (w.isEmpty()) w << "";
                out += titled("OP NOTE:", w);
            }
        } else if (name == "text") {
            QStringList words = split(rec.value("body"));
            int col = 8;
            for (const auto &w : words) col = std::max<int>(col, w.size());
            out += word_grid_rows(words, "TEXT:", col + 2, width);
        } else {
            if (!rec.value("signature").isEmpty()) out += titled("SIG:", splitlines(rec.value("signature")));
            if (!rec.value("sig_op_note").isEmpty()) out += titled("SIG OP NOTE:", {rec.value("sig_op_note")});
        }
        return out;
    };
    QString title = QString("BOOK OF %1").arg(recs.size()) + (!book_id.isEmpty() ? "  (" + book_id + ")" : QString());
    QStringList lines = {QString(width, '='), center(title, width), QString(width, '='), "FIXED PARTS (sent once)"};
    lines += wl_fill(pre_units(first, p.fixed_items), width, "   ", true);
    for (const auto &bp : BOOK_PARTS) if (p.fixed.contains(bp.first)) lines += part(first, bp.first);
    for (const auto &r : recs) {
        lines << QString(width, '-');
        lines += wl_fill(Units{{"NUMBER:", r.value("number")}} + pre_units(r, p.var_items), width, "   ", true);
        for (const auto &bp : BOOK_PARTS) if (!p.fixed.contains(bp.first)) lines += part(r, bp.first);
    }
    lines += QStringList{QString(width, '-'), "END BOOK", QString(width, '=')};
    return fit_lines(lines, width).join('\n') + "\n";
}

// ---------------------------------------------------------------- ICS 213 by voice
static QString voice_lines(const QString &line) { return voice_text_lines(tokens_of(line), 50).join(' '); }

static QString voice_ics_date(const QString &text) {
    QString spoken = voice_date(text);
    auto year = search("(?:^|\\D)(\\d{4})(?:\\D|$)", text);
    if (year.hasMatch() && !spoken.isEmpty() && !spoken.startsWith("FIGURE"))
        spoken += " " + voice_figures(year.captured(1));
    return spoken;
}

QString voice_ics213_text(const Rec &rec, const QString &ending) {
    QStringList lines = {"[Preamble]", "GENERAL MESSAGE", "NUMBER " + voice_chars(rec.value("number")),
                         voice_precedence(rec.value("precedence"))};
    if (!rec.value("msg_check").isEmpty()) lines << "CHECK " + voice_chars(rec.value("msg_check"));
    if (!rec.value("date_filed").isEmpty()) lines << "DATE " + voice_ics_date(rec.value("date_filed"));
    if (!rec.value("time_filed").isEmpty()) {
        QStringList g;
        for (const auto &x : tokens_of(rec.value("time_filed"))) g << voice_chars(x);
        lines << "TIME " + g.join(' ');
    }
    lines += QStringList{"[short pause]", "", "[Heading]"};
    if (!rec.value("incident_name").isEmpty()) lines << "INCIDENT NAME " + voice_lines(rec.value("incident_name"));
    struct P { QString label, name, pos; };
    for (const P &p : {P{"TO", rec.value("to_name"), rec.value("to_position")},
                       P{"FROM", rec.value("from_name"), rec.value("from_position")}}) {
        if (!p.name.isEmpty() || !p.pos.isEmpty()) {
            QString said = p.label + " " + voice_name(p.name).join(' ');
            if (!p.pos.isEmpty()) said += " .. POSITION " + voice_lines(p.pos);
            lines << said.trimmed();
        }
    }
    if (!rec.value("subject").isEmpty()) lines << "SUBJECT " + voice_lines(rec.value("subject"));
    lines += QStringList{"BREAK", "[pause: listen for fills or a standby, then go on]", "", "[Message]"};
    lines += voice_text_lines(split(rec.value("message")));
    lines << "BREAK";
    if (!rec.value("approved_name").isEmpty() || !rec.value("approved_position").isEmpty()) {
        lines += QStringList{"", "[Approved by]"};
        QString said = "APPROVED BY " + voice_name(rec.value("approved_name")).join(' ');
        if (!rec.value("approved_position").isEmpty()) said += " .. POSITION " + voice_lines(rec.value("approved_position"));
        lines << said.trimmed();
    }
    if (!rec.value("reply").isEmpty()) {
        lines += QStringList{"", "[Reply]", "REPLY"};
        if (!rec.value("reply_check").isEmpty()) lines << "CHECK " + voice_chars(rec.value("reply_check"));
        lines += voice_text_lines(split(rec.value("reply")));
        lines << "BREAK";
    }
    if (!rec.value("replied_name").isEmpty() || !rec.value("replied_position").isEmpty() || !rec.value("replied_dt").isEmpty()) {
        lines += QStringList{"", "[Replied by]"};
        QString said = "REPLIED BY " + voice_name(rec.value("replied_name")).join(' ');
        if (!rec.value("replied_position").isEmpty()) said += " .. POSITION " + voice_lines(rec.value("replied_position"));
        lines << said.trimmed();
        if (!rec.value("replied_dt").isEmpty()) {
            QStringList date_part, time_part;
            for (const auto &g : tokens_of(rec.value("replied_dt"))) {
                bool is_time = full("\\d{3,4}[A-Z]?|\\d{1,2}:\\d{2}", g);
                if (is_time && !(!date_part.isEmpty() && date_part.last() == g)) time_part << g;
                else date_part << g;
            }
            QStringList s;
            if (!date_part.isEmpty()) s << "DATE " + voice_ics_date(date_part.join(' '));
            if (!time_part.isEmpty()) {
                QStringList g;
                for (const auto &x : time_part) g << voice_chars(QString(x).remove(':'));
                s << "TIME " + g.join(' ');
            }
            lines << s.join(" .. ");
        }
    }
    lines += QStringList{"", ending};
    return lines.join('\n') + "\n";
}
