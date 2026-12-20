// Port of the non-GUI part of openradiogram.py (lines 1-3500): rules, formats, helpers.
#include "core.h"
#include "consts.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTimeZone>
#include <QUrl>
#include <algorithm>
#include <cmath>
#include "sqlite3.h"

using namespace py;

const QString APP_TITLE = QStringLiteral("OpenRadioGram Ver 1.71.1");
const QString DB_FILE_NAME = QStringLiteral("arrl_radiograms.db");
// (settings file keeps its earlier name so the saved data file location is not lost)
const QString CONFIG_PATH = QDir::homePath() + QStringLiteral("/.open_radio_gram_editor.json");

// The program's folder. A Linux AppImage runs from a read-only mount, so there it is the folder
// that holds the .AppImage file (where the data file is kept, as beside OpenRadioGram.exe).
QString program_dir() {
    QString appimage = qEnvironmentVariable("APPIMAGE");
    if (!appimage.isEmpty()) return QFileInfo(appimage).absolutePath();
    return QCoreApplication::applicationDirPath();
}

QString default_db_path() {
    QString folder = program_dir();
    QFileInfo fi(folder);
    if (!fi.isWritable()) folder = QDir::homePath();
    return QDir(folder).filePath(DB_FILE_NAME);
}

QJsonObject load_config() {
    QFile f(CONFIG_PATH);
    if (!f.open(QIODevice::ReadOnly)) return {};
    auto doc = QJsonDocument::fromJson(f.readAll());
    return doc.isObject() ? doc.object() : QJsonObject();
}

void save_config(const QJsonObject &cfg) {
    QFile f(CONFIG_PATH);
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        f.write(QJsonDocument(cfg).toJson(QJsonDocument::Indented));
}

QString configured_db_path() {
    QString path = load_config().value(QStringLiteral("db_path")).toString();
    if (!path.isEmpty() && QFileInfo(QFileInfo(path).absolutePath()).isDir()) return QDir::toNativeSeparators(path);
    return QDir::toNativeSeparators(default_db_path());
}

bool is_radiogram_db(const QString &path) {
    if (!QFileInfo(path).isFile()) return false;
    sqlite3 *db = nullptr;
    QByteArray p = QFileInfo(path).absoluteFilePath().toUtf8();
    if (sqlite3_open_v2(p.constData(), &db, SQLITE_OPEN_READONLY, nullptr) != SQLITE_OK) {
        if (db) sqlite3_close(db);
        return false;
    }
    sqlite3_stmt *st = nullptr;
    bool found = false;
    if (sqlite3_prepare_v2(db, "SELECT 1 FROM sqlite_master WHERE type='table' AND name='radiograms'",
                           -1, &st, nullptr) == SQLITE_OK) {
        found = sqlite3_step(st) == SQLITE_ROW;
    }
    sqlite3_finalize(st);
    sqlite3_close(db);
    return found;
}

const QStringList BASE_PRECEDENCES = {"R", "C", "W", "P", "EMERGENCY"};
static QStringList makePrec() {
    QStringList l = BASE_PRECEDENCES;
    for (const auto &p : BASE_PRECEDENCES) l << QStringLiteral("TEST ") + p;
    return l;
}
const QStringList PRECEDENCES = makePrec();
QString precedence_info(const QString &p) { return consts::strMap("PRECEDENCE_INFO").value(p); }

const QStringList HX_NEEDS_DETAIL = {"HXA", "HXB", "HXF", "HXT"};
const QString ROW_GREEN = "#9be89b", ROW_RED = "#ff8f8f", ROW_BLUE = "#9cc3ff";
const QString SEL_ORANGE = "#ff9900";

QList<QPair<QString, QString>> hx_codes_table() {
    static auto t = consts::strPairs("HX_CODES");
    return t;
}
QString hx_code_desc(const QString &code) {
    for (const auto &p : hx_codes_table()) if (p.first == code) return p.second;
    return QString();
}
const QString HX_LETTERS = QStringLiteral("ABCDEFGIRT");

const QStringList COLUMNS = {
    "number", "precedence", "hx_code", "hx_value", "station_origin", "check_text",
    "place_origin", "time_filed", "date_filed",
    "to_name", "to_street", "to_city", "to_phone", "to_email",
    "handling", "body", "signature",
    "rcvd_from", "rcvd_dt", "sent_to", "sent_dt",
    "rx_station", "rx_phone", "rx_name", "rx_email", "rx_street", "rx_city",
    "exception",
    "sig_op_note",
    "rcvd_net", "sent_net",
    "orig_name", "orig_street", "orig_city", "orig_phone", "orig_dt",
    "dlvd_name", "dlvd_street", "dlvd_city", "dlvd_phone", "dlvd_dt",
    "locked",
    "dlvd_method",
    "dlvd_confirmed",
    "book_id",
    // the year of each date (the boxes show the month and day only)
    "date_filed_year", "rcvd_year", "sent_year",
};
const QStringList KEY_IF_FILLED = {"sig_op_note", "rcvd_net", "sent_net", "orig_name", "orig_street",
                                   "orig_city", "orig_phone", "orig_dt", "dlvd_name", "dlvd_street",
                                   "dlvd_city", "dlvd_phone", "dlvd_dt", "dlvd_method", "dlvd_confirmed"};
const QStringList ARRL_ADDR_KEYS = {"station_origin", "place_origin", "to_name", "to_street", "to_city",
                                    "signature", "rcvd_from", "sent_to", "rcvd_net", "sent_net",
                                    "rx_station", "rx_name", "rx_street", "rx_city",
                                    "orig_name", "orig_street", "orig_city", "dlvd_name", "dlvd_street",
                                    "dlvd_city"};
const QStringList ARRL_PHONE_KEYS = {"to_phone", "rx_phone", "orig_phone", "dlvd_phone"};
const QStringList ARRL_STATE_KEYS = {"place_origin", "to_city", "rx_city", "orig_city", "dlvd_city"};
const QStringList ARRL_EMAIL_KEYS = {"to_email", "rx_email"};
const QStringList ARRL_TEXT_KEYS = {"sig_op_note", "handling"};
const QStringList RX_KEYS = {"rx_station", "rx_phone", "rx_name", "rx_email", "rx_street", "rx_city"};
const QStringList TEXT_COLUMNS = {"body"};
const QMap<QString, QPair<QString, QString>> LOG_SPLIT = {
    {"rcvd_dt", {"rcvd_date", "rcvd_time"}}, {"sent_dt", {"sent_date", "sent_time"}}};
static QStringList makeVarKeys() {
    QStringList l;
    for (const auto &c : COLUMNS) if (!TEXT_COLUMNS.contains(c)) l << c;
    return l;
}
const QStringList VAR_KEYS = makeVarKeys();
const QStringList ICS_COLUMNS = {
    "number", "precedence", "msg_check", "reply_check",
    "incident_name", "to_name", "to_position", "from_name", "from_position",
    "subject", "date_filed", "time_filed",
    "message", "approved_name", "approved_sig", "approved_position", "msg_sent",
    "reply", "replied_name", "replied_position", "replied_sig", "replied_dt",
    "exception", "reply_exception", "locked"};
const QStringList ICS_WORD_COLUMNS = {"message", "reply"};
const QStringList ICS_TEXT_KEYS = {"incident_name", "to_name", "to_position", "from_name", "from_position",
                                   "subject", "approved_name", "approved_sig", "approved_position",
                                   "replied_name", "replied_position", "replied_sig"};
static QStringList makeIcsVarKeys() {
    QStringList l;
    for (const auto &c : ICS_COLUMNS) if (!ICS_WORD_COLUMNS.contains(c)) l << c;
    return l;
}
const QStringList ICS_VAR_KEYS = makeIcsVarKeys();
const QStringList ICS_SPLIT_KEYS = {"replied_date", "replied_time"};
const QStringList NOT_IN_KEY = {"exception", "reply_exception", "locked", "book_id",
                                "date_filed_year", "rcvd_year", "sent_year"};

QString arrl_mode(const QString &key) {
    if (ARRL_EMAIL_KEYS.contains(key)) return "email";
    if (ARRL_PHONE_KEYS.contains(key)) return "phone";
    if (ARRL_ADDR_KEYS.contains(key)) return "addr";
    if (ARRL_TEXT_KEYS.contains(key)) return "text";
    return "at";
}

static const QMap<QString, QString> &STATE_ABBREVS() {
    static QMap<QString, QString> m = consts::strMap("STATE_ABBREVS");
    return m;
}

QString states_to_codes(const QString &text) {
    QStringList toks = split(text);
    qsizetype k = toks.size();
    while (k && ((!toks[k - 1].isEmpty() && toks[k - 1][0].isDigit()) || toks[k - 1] == "DASH")) --k;
    QStringList head = toks.mid(0, k), tail = toks.mid(k);
    for (int n : {3, 2, 1}) {
        QString name = lsliceFrom(head, -n).join(' ');
        if (head.size() >= n && STATE_ABBREVS().contains(name)) {
            head = lslice(head, 0, head.size() - n);
            head << STATE_ABBREVS().value(name);
            break;
        }
    }
    return (head + tail).join(' ');
}

static const QMap<QString, QString> DIRECTIONS = {{"N", "NORTH"}, {"S", "SOUTH"}, {"E", "EAST"}, {"W", "WEST"}};

QString spell_direction(const QString &text) {
    QStringList toks = split(text);
    if (toks.size() >= 3 && toks[0][0].isDigit() && DIRECTIONS.contains(toks[1]))
        toks[1] = DIRECTIONS.value(toks[1]);
    return toks.join(' ');
}

static const QSet<QString> &PLACE_CODES() {
    static QSet<QString> s = consts::strSet("PLACE_CODES");
    return s;
}

bool place_has_state(const QString &text) {
    QStringList toks = split(text);
    return !toks.isEmpty() && PLACE_CODES().contains(toks.last());
}

QString phone_groups(const QString &text) {
    QStringList groups = split(text);
    QString digits = groups.join(QString());
    if (isdigit(digits) && digits.size() == 10)
        return digits.mid(0, 3) + " " + digits.mid(3, 3) + " " + digits.mid(6);
    if (isdigit(digits) && digits.size() == 7) return digits.mid(0, 3) + " " + digits.mid(3);
    return groups.join(' ');
}

// ---------------------------------------------------------------- HX codes
bool hx_detail_valid(const QString &code, const QString &detail) {
    QString d = detail.trimmed().toUpper();
    if (code == "HXT") return full("[0-9/]+", d);
    if (code == "HXA") return d.isEmpty() || full("[0-9]+", d);
    if (code == "HXB") return full("[0-9]+", d);
    if (code == "HXF") return search("[0-9]", d).hasMatch() && full("[A-Z0-9 /.,\\-]+", d);
    return true;
}

QPair<QStringList, QString> hx_scan(const QString &text) {
    QString s = sub("[\\s,]+", "", text.toUpper());
    static const QRegularExpression tok(QStringLiteral("HX[") + HX_LETTERS + "]|[" + HX_LETTERS + "]");
    QStringList codes;
    qsizetype pos = 0;
    while (pos < s.size()) {
        auto m = tok.match(s, pos, QRegularExpression::NormalMatch, QRegularExpression::AnchorAtOffsetMatchOption);
        if (!m.hasMatch()) break;
        QString t = m.captured();
        codes << (t.startsWith("HX") ? t : "HX" + t);
        pos = m.capturedEnd();
    }
    return {codes, s.mid(pos)};
}

QStringList hx_codes(const QString &text) {
    QStringList out;
    for (const auto &c : hx_scan(text).first) if (!out.contains(c)) out << c;
    return out.mid(0, HX_MAX);
}

HxPairs hx_box_pairs(const QString &text) {
    HxPairs pairs;
    for (const QString &t : text.toUpper().trimmed().split(py::cached_re("[\\s,]+"))) {
        if (t.isEmpty()) continue;
        if (full("[0-9/]+", t)) {
            if (!pairs.isEmpty() && pairs.last().second.isEmpty()) pairs.last().second = t;
            continue;
        }
        auto m = fullmatch("(?:HX)?([" + HX_LETTERS + "]+)([0-9/]*)", t);
        if (!m.hasMatch()) continue;
        QString letters = m.captured(1), number = m.captured(2);
        for (int k = 0; k < letters.size(); ++k) {
            QString code = "HX" + letters.mid(k, 1);
            bool have = false;
            for (const auto &p : pairs) if (p.first == code) have = true;
            if (have) continue;
            pairs.append({code, k == letters.size() - 1 ? number : QString()});
        }
    }
    return pairs.mid(0, HX_MAX);
}

QString hx_box_text(const HxPairs &pairs) {
    QStringList out;
    for (auto [code, detail] : pairs) {
        if (code == "HXF") detail = sub("[^0-9/]", "", detail);
        out << hx_group(code, detail);
    }
    return out.join(' ');
}

QPair<QString, QString> hx_box_store(const QString &text) {
    HxPairs pairs = hx_box_pairs(text);
    QStringList needing, codes;
    bool anyFilled = false;
    for (const auto &p : pairs) {
        codes << p.first;
        if (HX_NEEDS_DETAIL.contains(p.first)) {
            needing << p.second;
            if (!p.second.isEmpty()) anyFilled = true;
        }
    }
    QString details = (needing.size() > 1 && anyFilled) ? needing.join(';') : needing.join(QString());
    return {codes.join(' '), details};
}

bool hx_box_typing_ok(const QString &text) {
    int codes = 0;
    for (const QString &t : text.toUpper().split(py::cached_re("[\\s,]+"), Qt::SkipEmptyParts)) {
        if (t == "H" || t == "HX") codes += 1;
        else if (full("[0-9/]+", t)) {
        } else {
            auto m = fullmatch("(?:HX)?([" + HX_LETTERS + "]+)[0-9/]*", t);
            if (!m.hasMatch()) return false;
            codes += m.captured(1).size();
        }
    }
    return codes <= HX_MAX;
}

HxPairs hx_pairs(const QString &codes_text, const QString &details_text) {
    QString text = details_text.trimmed();
    QStringList codes = hx_codes(codes_text);
    int wanted = 0;
    for (const auto &c : codes) if (HX_NEEDS_DETAIL.contains(c)) ++wanted;
    QStringList details;
    if (text.isEmpty()) {
    } else if (text.contains(';')) {
        for (const auto &d : text.split(';')) details << d.trimmed();
    } else {
        QStringList words = split(text);
        if (wanted > 1) {
            details = lslice(words, 0, wanted - 1);
            details << lsliceFrom(words, wanted - 1).join(' ');
        } else {
            details << words.join(' ');
        }
        details.removeAll(QString());
    }
    bool skip_hxa = codes.contains("HXA") && details.size() < wanted;
    HxPairs pairs;
    int k = 0;
    for (const auto &c : codes) {
        if (c == "HXA" && skip_hxa) { pairs.append({c, ""}); continue; }
        if (HX_NEEDS_DETAIL.contains(c)) {
            pairs.append({c, k < details.size() ? details[k] : QString()});
            ++k;
        } else {
            pairs.append({c, ""});
        }
    }
    return pairs;
}

QString hx_group(const QString &code, const QString &detail) { return code + split(detail).join(QString()); }

QString hx_text(const Rec &rec) {
    HxPairs pairs = hx_pairs(rec.value("hx_code"), rec.value("hx_value"));
    bool anyD = false;
    for (const auto &p : pairs) if (!p.second.isEmpty()) anyD = true;
    if (pairs.size() > 1 && !anyD) {
        QString s = "HX";
        for (const auto &p : pairs) s += p.first.mid(2);
        return s;
    }
    QStringList out;
    for (const auto &p : pairs) out << hx_group(p.first, p.second);
    return out.join(' ');
}

// ---------------------------------------------------------------- punctuation
QString punct_word(QChar c) {
    switch (c.unicode()) {
    case ',': return "COMMA";
    case '?': return "QUERY";
    case '-': return "DASH";
    case '_': return "UNDERSCORE";
    case ':': return "COLON";
    case '~': return "TILDE";
    case '+': return "PLUSSIGN";
    case '(': return "OPENPAREN";
    case ')': return "CLOSEPAREN";
    case '%': return "PERCENTSIGN";
    case '!': return "EXCLAMATION";
    case '\'': case 0x2019: return "APOSTROPHE";
    case '"': case 0x201c: case 0x201d: return "QUOTE";
    default: return QString();
    }
}
QString email_word(QChar c) {
    switch (c.unicode()) {
    case '/': return "SLASH";
    case '\\': return "BACKSLASH";
    case '#': return "POUNDSIGN";
    default: return QString();
    }
}

bool in_web_address(const QStringList &tokens) {
    QStringList w;
    for (const auto &t : tokens) w << t.toUpper();
    static const QStringList seps = {"DOT", "SLASH", "COLON"};
    QStringList seg;
    qsizetype k = w.size() - 1;
    while (k >= 0) {
        seg.prepend(w[k]);
        if (seps.contains(w[k]) || (k > 0 && seps.contains(w[k - 1]))) { --k; continue; }
        break;
    }
    for (const auto &t : seg) if (t.startsWith("WWW")) return true;
    for (qsizetype j = 0; j < seg.size(); ++j)
        if ((seg[j] == "HTTP" || seg[j] == "HTTPS" || seg[j] == "FTP") && j + 1 < seg.size() &&
            seg[j + 1] == "COLON")
            return true;
    return false;
}

bool after_at_sign(const QStringList &words_before) {
    QStringList w;
    for (const auto &x : words_before) w << x.toUpper();
    qsizetype j = w.size();
    while (j >= 2 && w[j - 1] == "DOT") j -= 2;
    return (j >= 1 && w[j - 1] == "ATSIGN") || (j >= 2 && w[j - 2] == "AT" && w[j - 1] == "SIGN");
}

Spelled spell_punct(const QString &s, const QString &mode, const QString &context, bool settle,
                    const QString &keep) {
    QStringList out;
    int length = 0, end = -1;
    bool subst = false;
    bool typing = !settle && !hasSpace(s);
    auto lastOutEndsSpace = [&]() {
        if (out.isEmpty()) return true;
        const QString &l = out.last();
        return l.isEmpty() ? false : l.back().isSpace();
    };
    for (int i = 0; i < s.size(); ++i) {
        QChar ch = s[i];
        QString piece = ch;
        bool spaced = false, counts = false;
        bool plain = ch.isLetterOrNumber() || ch.isSpace() || ch == '/' || ch == QChar(0) || keep.contains(ch);
        QString prev = slice(s, i - 1, i), nxt = slice(s, i + 1, i + 2);
        if (i == 0) prev = QString();
        if (mode == "phone") {
            if (!plain || ch == '/') piece = " ";
        } else if (ch == '@') {
            piece = "ATSIGN"; spaced = counts = true;
        } else if (mode == "at") {
        } else if (ch == '.') {
            bool prevDigit = isdigit(prev), nxtDigit = isdigit(nxt);
            if (mode == "email") {
                piece = "DOT"; spaced = counts = true;
            } else if (prevDigit && nxtDigit) {
                piece = "R";
            } else if (typing && prevDigit && nxt.trimmed().isEmpty()) {
            } else if (mode == "addr") {
                piece = "";
            } else {
                QStringList done = split(context + " " + out.join(QString()));
                bool in_word = !prev.trimmed().isEmpty();
                QStringList before = in_word ? lslice(done, 0, done.size() - 1) : done;
                if (in_word && (after_at_sign(before) || in_web_address(done))) {
                    piece = "DOT"; spaced = counts = true;
                } else if (prev.trimmed().isEmpty() && nxt.trimmed().isEmpty()) {
                    piece = "X"; counts = true;
                } else {
                    piece = "X"; spaced = counts = true;
                }
            }
        } else if (mode == "email" && !email_word(ch).isEmpty()) {
            piece = email_word(ch); spaced = counts = true;
        } else if (ch == '/' && mode == "text" && in_web_address(split(context + " " + out.join(QString())))) {
            piece = "SLASH"; spaced = counts = true;
        } else if (plain) {
        } else if (mode == "addr") {
            if (ch == '-') { piece = "DASH"; spaced = counts = true; }
            else piece = "";
        } else if (!punct_word(ch).isEmpty()) {
            piece = punct_word(ch); spaced = counts = true;
        } else {
            piece = "";
        }
        QString core = piece, lead, trail;
        if (spaced) {
            if (!out.isEmpty() && !lastOutEndsSpace()) lead = " ";
            if (!nxt.trimmed().isEmpty()) trail = " ";
            piece = lead + core + trail;
        }
        out << piece;
        if (piece != QString(ch) && !core.trimmed().isEmpty()) {
            end = length + lead.size() + core.size();
            subst = subst || counts;
        }
        length += piece.size();
    }
    QString text = out.join(QString());
    if (mode != "at") {
        text.replace(py::cached_re("(?<=\\S) {2,}(?=\\S)"), " ");
        if (mode == "phone") text = lstrip(text.replace(py::cached_re(" {2,}"), " "));
    }
    return {text, end, subst};
}

QStringList text_words_of(const QStringList &grid_words) {
    QStringList words = grid_words;
    while (!words.isEmpty() && words.last().toUpper() == "X") words.removeLast();
    return words;
}

QString upper_keep(const QString &s) {
    QString out;
    out.reserve(s.size());
    for (QChar c : s) {
        QString u = QString(c).toUpper();
        out += (u.size() == 1) ? u : QString(c);
    }
    return out;
}

const QList<ListColumn> LIST_COLUMNS = {
    {"num", "No.", 45, "number"},       {"date", "Date", 90, "date_shown"},
    {"time", "Time", 50, "time_filed"}, {"prec", "Prec", 50, "precedence"},
    {"to", "To", 150, "to_place"},      {"due", "Due", 60, "due"},
    {"book", "Book", 55, "book_label"},
};

QString city_state(const QString &text) {
    QStringList toks = split(text);
    if (toks.size() >= 3 && toks[toks.size() - 2] == "DASH" && isdigit(toks.last()) &&
        isdigit(toks[toks.size() - 3]))
        toks = toks.mid(0, toks.size() - 3);
    else if (!toks.isEmpty() && full("\\d{5}(-\\d{4})?", toks.last()))
        toks.removeLast();
    return toks.join(' ');
}

const QStringList MONTHS = {"JAN", "FEB", "MAR", "APR", "MAY", "JUN", "JUL", "AUG", "SEP", "OCT", "NOV", "DEC"};

SortKey sort_value(const QString &col, const QString &text) {
    QString t = text.trimmed().toUpper();
    SortKey k;
    k.t = t;
    const qint64 BIG12 = 1000000000000LL;
    if (col == "num") {
        auto m = match("([A-Z\\-]*)(\\d+)", t);
        if (m.hasMatch()) { k.s0 = m.captured(1); k.n1 = m.captured(2).toLongLong(); }
        else { k.s0 = t; k.n1 = BIG12; }
        return k;
    }
    if (col == "time") {
        QString d = sub("\\D", "", t);
        k.n1 = d.isEmpty() ? BIG12 : d.toLongLong();
        return k;
    }
    if (col == "due") {
        static const QMap<QString, qint64> order = {{"LOST", -3}, {"LATE", -2}, {"DELAY", -1},
                                                    {"SENT", 1000000}, {"DLVD", 1000001}};
        if (order.contains(t)) { k.n1 = order.value(t); return k; }
        auto m = fullmatch("(\\d+)([MHD])", t);
        if (m.hasMatch()) {
            qint64 mult = m.captured(2) == "M" ? 1 : m.captured(2) == "H" ? 60 : 1440;
            k.n1 = m.captured(1).toLongLong() * mult;
            return k;
        }
        k.n1 = 10000000;
        return k;
    }
    if (col == "book") {
        auto m = match("B(\\d+) (\\d+)/", t);
        if (m.hasMatch()) { k.n1 = m.captured(1).toLongLong(); k.n2 = m.captured(2).toLongLong(); }
        else { k.n1 = 1000000000; k.n2 = 0; }
        return k;
    }
    if (col == "date") {
        // the year first when the date has one (JUL 1 2026)
        auto yr = search("\\b((?:19|20)\\d{2})\\b", t);
        if (yr.hasMatch()) {
            k.year = yr.captured(1).toInt();
            t = t.left(yr.capturedStart(1)).trimmed();
        }
        auto m = search("([A-Z]{3})[A-Z]*\\W*(\\d{1,2})", t);
        if (m.hasMatch() && MONTHS.contains(m.captured(1))) {
            k.n1 = MONTHS.indexOf(m.captured(1)) + 1; k.n2 = m.captured(2).toInt(); return k;
        }
        m = search("(\\d{1,2})\\W*([A-Z]{3})", t);
        if (m.hasMatch() && MONTHS.contains(m.captured(2))) {
            k.n1 = MONTHS.indexOf(m.captured(2)) + 1; k.n2 = m.captured(1).toInt(); return k;
        }
        m = match("(\\d{1,2})[/-](\\d{1,2})", t);
        if (m.hasMatch()) { k.n1 = m.captured(1).toInt(); k.n2 = m.captured(2).toInt(); return k; }
        k.n1 = 99;
        return k;
    }
    k.s0 = t;
    return k;
}

QString precedence_tip() { return consts::str("PRECEDENCE_TIP"); }
QString hx_tip_intro() { return consts::str("HX_TIP_INTRO"); }
QString hx_tip() { return consts::str("HX_TIP"); }

QString norm_precedence(const QString &text) {
    QString v = squash(text.trimmed().toUpper());
    bool test = v.startsWith("TEST");
    QString rest = test ? v.mid(4).trimmed() : v;
    if (!rest.isEmpty() && QString("EMERGENCY").startsWith(rest)) rest = "EMERGENCY";
    return test ? ("TEST " + rest).trimmed() : rest;
}

QString tidy_date(const QString &text) {
    QString t = squash(text.toUpper());
    auto m = fullmatch("(\\d{1,2})\\s*[/\\-.]\\s*(\\d{1,2})(?:\\s*[/\\-.]\\s*\\d{2,4})?", t);
    if (m.hasMatch()) {
        int a = m.captured(1).toInt(), b = m.captured(2).toInt();
        if (1 <= a && a <= 12 && 1 <= b && b <= 31) return MONTHS[a - 1] + " " + QString::number(b);
    }
    m = fullmatch("([A-Z]{3})[A-Z]*\\.?\\s*(\\d{1,2})(?:\\s*,?\\s*\\d{4})?", t);
    if (!m.hasMatch()) m = fullmatch("(\\d{1,2})\\s*([A-Z]{3})[A-Z]*\\.?(?:\\s*,?\\s*\\d{4})?", t);
    if (m.hasMatch()) {
        QString mon, day;
        if (isalpha(m.captured(1))) { mon = m.captured(1); day = m.captured(2); }
        else { mon = m.captured(2); day = m.captured(1); }
        int d = day.toInt();
        if (MONTHS.contains(mon) && 1 <= d && d <= 31) return mon + " " + QString::number(d);
    }
    return t;
}

QString ics_date(const QString &text, int year) {
    QString t = squash(text.toUpper());
    int mon = -1, day = 0;
    QString yr;
    bool haveYr = false;
    auto m = fullmatch("(\\d{1,2})\\s*[/\\-.]\\s*(\\d{1,2})(?:\\s*[/\\-.]\\s*(\\d{2}|\\d{4}))?", t);
    if (m.hasMatch()) {
        mon = m.captured(1).toInt(); day = m.captured(2).toInt();
        yr = m.captured(3); haveYr = m.capturedStart(3) >= 0;
    } else {
        m = fullmatch("([A-Z]{3})[A-Z]*\\.?\\s*(\\d{1,2})(?:\\s*,?\\s*((?:19|20)\\d{2}))?", t);
        if (!m.hasMatch()) m = fullmatch("(\\d{1,2})\\s*([A-Z]{3})[A-Z]*\\.?(?:\\s*,?\\s*((?:19|20)\\d{2}))?", t);
        if (m.hasMatch()) {
            QString name, d;
            if (isalpha(m.captured(1))) { name = m.captured(1); d = m.captured(2); }
            else { name = m.captured(2); d = m.captured(1); }
            if (MONTHS.contains(name)) {
                mon = MONTHS.indexOf(name) + 1; day = d.toInt();
                yr = m.captured(3); haveYr = m.capturedStart(3) >= 0;
            }
        }
    }
    if (mon < 0 || !(1 <= mon && mon <= 12 && 1 <= day && day <= 31)) return t;
    int y;
    if (!haveYr) {
        if (year == -1) return t;
        y = year ? year : QDate::currentDate().year();
    } else {
        y = yr.toInt();
    }
    if (y < 100) y += 2000;
    return QString("%1/%2/%3").arg(mon, 2, 10, QChar('0')).arg(day, 2, 10, QChar('0')).arg(y);
}

// ---------------------------------------------------------------- years of dates
int year_in(const QString &text) {
    QString t = squash(text.toUpper());
    auto m = fullmatch("\\d{1,2}\\s*[/\\-.]\\s*\\d{1,2}\\s*[/\\-.]\\s*(\\d{2}|\\d{4})", t);
    if (!m.hasMatch()) m = fullmatch("[A-Z]{3}[A-Z]*\\.?\\s*\\d{1,2}\\s*,?\\s*((?:19|20)\\d{2})", t);
    if (!m.hasMatch()) m = fullmatch("\\d{1,2}\\s*[A-Z]{3}[A-Z]*\\.?\\s*,?\\s*((?:19|20)\\d{2})", t);
    if (!m.hasMatch()) return 0;
    int y = m.captured(1).toInt();
    return y < 100 ? y + 2000 : y;
}

QString month_day_key(const QString &text) {
    QString d = ics_date(text, 2000);
    return full("\\d{2}/\\d{2}/\\d{4}", d) ? d.left(5) : squash(text.toUpper());
}

QString ics_md(const QString &text) {
    QString d = ics_date(text, 2000);
    return full("\\d{2}/\\d{2}/\\d{4}", d) ? d.left(5) : squash(text.toUpper());
}

QString ics_with_year(const QString &text, const QString &year) {
    if (text.trimmed().isEmpty()) return QString();
    return ics_date(text, year.toInt() > 0 ? year.toInt() : 0);
}

QDate date_with_year(const QString &text, const QString &year) {
    int y = year_in(text);
    if (!y) y = year.toInt();
    if (y <= 0) return QDate();
    QString d = ics_date(text, y);
    auto m = fullmatch("(\\d{2})/(\\d{2})/(\\d{4})", d);
    return m.hasMatch() ? QDate(m.captured(3).toInt(), m.captured(1).toInt(), m.captured(2).toInt()) : QDate();
}

QString guess_year(const QString &date_text, const QString &created) {
    QDate made = QDate::fromString(created.left(10), "yyyy-MM-dd");
    if (!made.isValid() || date_text.trimmed().isEmpty()) return QString();
    QDate d = date_with_year(date_text, QString::number(made.year()));
    if (!d.isValid()) return QString();
    // a date well after the record was made belongs to the year before (e.g. DEC 30 saved JAN 2)
    if (made.daysTo(d) > 183) return QString::number(made.year() - 1);
    return QString::number(made.year());
}

QPair<QString, QString> split_ics_date_time(const QString &text) {
    QString t = squash(text);
    QStringList parts = t.split(' ');
    for (int n : {3, 2, 1}) {
        if (parts.size() >= n) {
            QString head = parts.mid(0, n).join(' ');
            if (full("\\d{2}/\\d{2}/\\d{4}", ics_date(head))) return {head, parts.mid(n).join(' ')};
        }
    }
    if (full("\\d{3,4}[A-Z]{0,4}", t.toUpper())) return {"", t};
    return {t, ""};
}

QPair<QString, QString> split_log_date_time(const QString &text) {
    QString t = squash(text.toUpper());
    QStringList parts = t.split(' ');
    for (int n : {2, 1}) {
        if (parts.size() >= n) {
            QString date = tidy_date(parts.mid(0, n).join(' '));
            if (full("[A-Z]{3} \\d{1,2}", date)) return {date, parts.mid(n).join(' ')};
        }
    }
    if (full("\\d{3,4}[A-Z]{0,4}", t)) return {"", t};
    return {t, ""};
}

QString tidy_time(const QString &text) {
    QString t = split(text.toUpper()).join(QString());
    auto m = fullmatch("(\\d{1,2}):?(\\d{2})([A-Z]{0,4})", t);
    if (m.hasMatch() && m.captured(1).toInt() < 24 && m.captured(2).toInt() < 60)
        return QString("%1").arg(m.captured(1).toInt(), 2, 10, QChar('0')) + m.captured(2) + m.captured(3);
    return t;
}

bool time_ok(const QString &text) {
    return text.isEmpty() || full("([01]\\d|2[0-3])[0-5]\\d(Z|L|[A-Z]{2,4})", text);
}

bool number_ok(const QString &text) { return full("(SVC )?[1-9]\\d*", text); }

bool is_emergency(const QString &prec) { return norm_precedence(prec).endsWith("EMERGENCY"); }

bool precedence_typing_ok(const QString &text) {
    auto base_ok = [](const QString &t) {
        return t.isEmpty() || t == "R" || t == "C" || t == "W" || t == "P" || QString("EMERGENCY").startsWith(t);
    };
    if (base_ok(text) || QString("TEST").startsWith(text)) return true;
    return text.startsWith("TEST ") && base_ok(lstrip(text.mid(5)));
}

QString safe_name(const QString &text) { return sub("[\\\\/:*?\"<>|]", "_", text); }

// ---------------------------------------------------------------- time zones
struct ZoneSpec { double hours; bool dst; QString std, dstn; };
static const QList<QPair<QString, ZoneSpec>> &TIME_ZONES() {
    static QList<QPair<QString, ZoneSpec>> z = {
        {"UTC", {0, false, "UTC", "UTC"}},
        {"Newfoundland (UTC-3:30)", {-3.5, true, "NST", "NDT"}},
        {"Atlantic (UTC-4)", {-4, true, "AST", "ADT"}},
        {"Eastern (UTC-5)", {-5, true, "EST", "EDT"}},
        {"Central (UTC-6)", {-6, true, "CST", "CDT"}},
        {"Mountain (UTC-7)", {-7, true, "MST", "MDT"}},
        {"Arizona (UTC-7, no daylight time)", {-7, false, "MST", "MST"}},
        {"Pacific (UTC-8)", {-8, true, "PST", "PDT"}},
        {"Alaska (UTC-9)", {-9, true, "AKST", "AKDT"}},
        {"Hawaii (UTC-10, no daylight time)", {-10, false, "HST", "HST"}},
    };
    return z;
}
QStringList time_zone_names() {
    QStringList l;
    for (const auto &p : TIME_ZONES()) l << p.first;
    return l;
}
const QString SYSTEM_ZONE = QStringLiteral("System");

// Asking the system for its zone's name is slow (the Nets list needs it for every net), so it is
// looked up once an hour: the name only changes when summer time starts or ends, on the hour.
static QString system_zone_abbrev_now();
QString system_zone_abbrev() {
    static QString cached;
    static qint64 hour = -1;
    qint64 h = QDateTime::currentSecsSinceEpoch() / 3600;
    if (h != hour) {
        cached = system_zone_abbrev_now();
        hour = h;
    }
    return cached;
}

static QString system_zone_abbrev_now() {
    QDateTime now = QDateTime::currentDateTime();
    QString name = now.timeZoneAbbreviation();
    if (name.isEmpty() || name.startsWith("UTC") || name.startsWith("GMT")) {
        QTimeZone tz = QTimeZone::systemTimeZone();
        QString longName = tz.displayName(now, QTimeZone::LongName);
        if (longName.contains(' ')) name = longName;
    }
    if (name.contains(' ')) {
        QString init;
        for (const auto &w : split(name)) if (!w.isEmpty() && w[0].isLetter()) init += w[0];
        name = init;
    }
    name = name.toUpper();
    return (isalpha(name) && name.size() >= 1 && name.size() <= 4) ? name : QString("L");
}

static int nth_sunday(int year, int month, int n) {
    QDate first(year, month, 1);
    int weekday = first.dayOfWeek() - 1;   // Monday 0 (as Python's weekday())
    return 1 + (6 - weekday) % 7 + 7 * (n - 1);
}

static QDateTime naive(const QDate &d, const QTime &t) { return QDateTime(d, t, QTimeZone::utc()); }

QPair<QDateTime, QString> zone_now(const QString &zone, const QDateTime &utc) {
    const ZoneSpec *spec = nullptr;
    for (const auto &p : TIME_ZONES()) if (p.first == zone) spec = &p.second;
    if (!spec) {
        QDateTime l = QDateTime::currentDateTime();
        return {naive(l.date(), l.time()), system_zone_abbrev()};
    }
    QDateTime u = utc.isValid() ? utc.toUTC() : QDateTime::currentDateTimeUtc();
    u = naive(u.date(), u.time());
    qint64 stdSecs = qint64(spec->hours * 3600);
    bool in_dst = false;
    if (spec->dst) {
        int y = u.date().year();
        QDateTime start = naive(QDate(y, 3, nth_sunday(y, 3, 2)), QTime(2, 0)).addSecs(-stdSecs);
        QDateTime end = naive(QDate(y, 11, nth_sunday(y, 11, 1)), QTime(2, 0)).addSecs(-stdSecs - 3600);
        in_dst = start <= u && u < end;
    }
    QDateTime local = u.addSecs(stdSecs + (in_dst ? 3600 : 0));
    return {local, in_dst ? spec->dstn : spec->std};
}

// ---------------------------------------------------------------- typing rules
bool is_spelled_word(const QString &w) {
    static const QSet<QString> words = [] {
        QSet<QString> s = {"X", "SIGN", "ATSIGN", "DOT", "SLASH", "BACKSLASH", "POUNDSIGN"};
        for (QChar c : QString(",?-_:~+()%!'\"")) s.insert(punct_word(c));
        return s;
    }();
    return words.contains(w);
}

SpellCursor spell_at_cursor(QString text, QString before, const QString &mode, bool hold) {
    if (before.endsWith("  ") && text.size() >= before.size()) {
        QStringList b = split(before);
        if (!b.isEmpty() && is_spelled_word(b.last().toUpper())) {
            int k = before.size() - 1;
            text = text.left(k) + text.mid(k + 1);
            before = before.left(k);
        }
    }
    bool held = (mode == "text" || mode == "addr") && hold && before.size() >= 2 &&
                before.back() == '.' && before[before.size() - 2].isDigit();
    if (held) {
        int k = before.size() - 1;
        text = text.left(k) + QChar(0) + text.mid(k + 1);
        before = before.left(k) + QChar(0);
    }
    QString up = spell_punct(upper_keep(text), mode, QString(), !hold).text;
    Spelled pre = spell_punct(upper_keep(before), mode, QString(), !hold);
    if (held) {
        up.replace(QChar(0), QChar('.'));
        return {up, int(pre.text.size())};
    }
    int pos = pre.text.size();
    if (pre.end >= 0 && pre.end == pos && up.left(pos) == pre.text) {
        if (up.mid(pos, 1) != " ") up = up.left(pos) + " " + up.mid(pos);
        pos += 1;
    }
    return {up, pos};
}

QString arrl_tidy(const QString &key, const QString &value) {
    QString val = spell_punct(value.toUpper(), arrl_mode(key), QString(), true).text.trimmed();
    if (key == "precedence") return norm_precedence(val);
    if (key == "hx_code") return hx_box_text(hx_box_pairs(val));
    if (key == "date_filed" || key == "rcvd_date" || key == "sent_date") return tidy_date(val);
    if (key == "time_filed" || key == "rcvd_time" || key == "sent_time") return tidy_time(val);
    if (ARRL_STATE_KEYS.contains(key)) val = states_to_codes(val);
    if (ARRL_PHONE_KEYS.contains(key)) val = phone_groups(val);
    if (key.endsWith("_street")) val = spell_direction(val);
    return (ARRL_STATE_KEYS.contains(key) || ARRL_PHONE_KEYS.contains(key)) ? squash(val) : val;
}

// ---------------------------------------------------------------- ARL texts
static const QStringList ONES = {"", "ONE", "TWO", "THREE", "FOUR", "FIVE", "SIX", "SEVEN", "EIGHT", "NINE", "TEN",
                                 "ELEVEN", "TWELVE", "THIRTEEN", "FOURTEEN", "FIFTEEN", "SIXTEEN", "SEVENTEEN",
                                 "EIGHTEEN", "NINETEEN"};
static const QStringList TENS = {"", "", "TWENTY", "THIRTY", "FORTY", "FIFTY", "SIXTY", "SEVENTY", "EIGHTY", "NINETY"};

QString number_words(int n) {
    if (n < 20) return n > 0 ? ONES[n] : QString("ZERO");
    if (n < 100) return (TENS[n / 10] + " " + ONES[n % 10]).trimmed();
    QString rest = (n % 100) ? " " + number_words(n % 100) : QString();
    return ONES[n / 100] + " HUNDRED" + rest;
}

static QList<QPair<int, QString>> arl_lines() {
    QList<QPair<int, QString>> out;
    for (const QString &line : splitlines(consts::str("ARL_DATA").trimmed())) {
        int bar = line.indexOf('|');
        out.append({line.left(bar).toInt(), line.mid(bar + 1)});
    }
    return out;
}

static const QMap<int, QString> ARL_RETIRED = {
    {41, "Received your message _____ (number) for _____ (addressee) from _____ (station) on _____ (date) "
         "_____ (time). Relayed / delivered to _____ (station) on _____ (date) _____ (time) via _____ "
         "(net/method)."}};
static const QMap<int, QString> ARL_RETIRED_NOTE = {
    {41, "(Reserved for future use. Until October 2025 this was the HXD relay / delivery report, now ARL 94.)"}};

QMap<int, QString> arl_texts() {
    static QMap<int, QString> out = [] {
        QMap<int, QString> o = ARL_RETIRED;
        for (const auto &p : arl_lines()) if (!p.second.trimmed().isEmpty()) o[p.first] = p.second.trimmed();
        return o;
    }();
    return out;
}

QList<QPair<QString, QString>> arl_rows() {
    static QList<QPair<QString, QString>> rows = [] {
        QList<QPair<QString, QString>> r;
        for (const auto &p : arl_lines()) {
            int n = p.first;
            if (!p.second.trimmed().isEmpty())
                r.append({QString::number(n) + "  " + number_words(n), p.second.trimmed()});
            else
                r.append({QString::number(n), ARL_RETIRED_NOTE.value(n, "(Reserved for future use)")});
        }
        return r;
    }();
    return rows;
}

struct PlainSym { QString sym; bool left, right; };
static const QMap<QString, PlainSym> PLAIN_SYMBOLS = {
    {"X", {".", true, false}},          {"QUERY", {"?", true, false}},   {"COMMA", {",", true, false}},
    {"COLON", {":", true, false}},      {"EXCLAMATION", {"!", true, false}},
    {"PERCENTSIGN", {"%", true, false}}, {"CLOSEPAREN", {")", true, false}},
    {"OPENPAREN", {"(", false, true}},  {"DASH", {"-", true, true}},     {"SLANT", {"/", true, true}},
    {"SLASH", {"/", true, true}},       {"BACKSLASH", {"\\", true, true}}, {"POUNDSIGN", {"#", true, true}},
    {"UNDERSCORE", {"_", true, true}},  {"TILDE", {"~", true, true}},
    {"PLUSSIGN", {"+", true, true}},    {"APOSTROPHE", {"'", true, true}},
};

static QPair<int, int> parse_arl_number(const QStringList &tokens, int j) {
    if (j >= tokens.size()) return {-1, 0};
    const QString &t = tokens[j];
    if (isdigit(t)) return {t.toInt(), 1};
    int ti = TENS.indexOf(t);
    if (ti >= 2) {
        int n = ti * 10;
        if (j + 1 < tokens.size()) {
            int oi = ONES.indexOf(tokens[j + 1]);
            if (oi >= 1 && oi < 10) return {n + oi, 2};
        }
        return {n, 1};
    }
    int oi = ONES.indexOf(t);
    if (oi >= 1) return {oi, 1};
    return {-1, 0};
}

struct Piece { QString text; bool left, right; };

static QList<Piece> plain_words(const QStringList &tokens) {
    QList<Piece> pieces;
    int i = 0;
    while (i < tokens.size()) {
        const QString &t = tokens[i];
        if (t == "ATSIGN" || (t == "AT" && i + 1 < tokens.size() && tokens[i + 1] == "SIGN")) {
            pieces.append({"@", true, true});
            i += (t == "ATSIGN") ? 1 : 2;
            continue;
        }
        if (t == "DOT" && i > 0 && (after_at_sign(lslice(tokens, 0, i - 1)) || in_web_address(lslice(tokens, 0, i)))) {
            pieces.append({".", true, true});
        } else if (t == "QUOTE") {
            int q = 0;
            for (const auto &p : pieces) if (p.text == "\"") ++q;
            bool opening = q % 2 == 0;
            pieces.append({"\"", !opening, opening});
        } else if (PLAIN_SYMBOLS.contains(t)) {
            auto s = PLAIN_SYMBOLS.value(t);
            pieces.append({s.sym, s.left, s.right});
        } else {
            QString word = full("[\\dR]+", t) ? sub("(?<=\\d)R(?=\\d)", ".", t) : t;
            pieces.append({word, false, false});
        }
        ++i;
    }
    return pieces;
}

static QString join_pieces(const QList<Piece> &pieces) {
    QString text;
    bool glue_next = true;
    for (const auto &p : pieces) {
        if (!text.isEmpty() && !(p.left || glue_next)) text += " ";
        text += p.text;
        glue_next = p.right;
    }
    return text;
}

QString plain_english(const QString &body) {
    QStringList tokens = split(body.toUpper());
    QMap<int, QString> arl = arl_texts();
    QList<Piece> pieces;
    QStringList run;
    int i = 0;
    while (i < tokens.size()) {
        const QString t = tokens[i];
        QPair<int, int> nu = (t == "ARL") ? parse_arl_number(tokens, i + 1) : QPair<int, int>(-1, 0);
        if (nu.first < 0 || !arl.contains(nu.first)) { run << t; ++i; continue; }
        pieces += plain_words(run);
        run.clear();
        i += 1 + nu.second;
        QString tmpl = sub("\\s*\\[Note:[^\\]]*\\]", "", arl.value(nu.first)).trimmed();
        int blanks = 0;
        { auto it = py::cached_re("_{3,}").globalMatch(tmpl); while (it.hasNext()) { it.next(); ++blanks; } }
        QStringList fills;
        for (int b = 0; b < blanks; ++b) {
            if (i >= tokens.size()) break;
            int take = 1;
            if (b == blanks - 1) {
                int stop = -1;
                for (int k = i; k < std::min<int>(tokens.size(), i + 8); ++k)
                    if (tokens[k] == "X" || tokens[k] == "ARL") { stop = k; break; }
                take = (stop >= 0 && tokens[stop] == "X" && stop > i) ? stop - i : 1;
            }
            fills << join_pieces(plain_words(lslice(tokens, i, i + take)));
            i += take;
        }
        int fi = 0;
        bool haveFills = !fills.isEmpty();
        QString filled = subf("_{3,}(\\s*\\([^)]*\\))?", tmpl, [&](const QRegularExpressionMatch &m) {
            QString v = fi < fills.size() ? fills[fi++] : m.captured(0);
            return v + (haveFills ? QString() : m.captured(1));
        });
        pieces.append({filled.toUpper(), false, false});
        if (i < tokens.size() && tokens[i] == "X" && rstrip(filled).endsWith('.')) ++i;
    }
    pieces += plain_words(run);
    return join_pieces(pieces);
}

// ---------------------------------------------------------------- text layouts
QStringList fit_lines(const QStringList &lines, int width) {
    QStringList out;
    for (const QString &line : lines) {
        if (line.size() <= width) { out << line; continue; }
        int indent = line.size() - lstrip(line).size();
        QStringList w = wrap(line, width, QString(), QString(std::min(indent + 4, 12), ' '));
        if (w.isEmpty()) w << "";
        out += w;
    }
    return out;
}

QStringList titled(const QString &label, const QStringList &rows) {
    if (rows.isEmpty()) return {label};
    QString pad(label.size() + 1, ' ');
    QStringList out;
    for (int i = 0; i < rows.size(); ++i) out << (i == 0 ? label + " " : pad) + rows[i];
    return out;
}

QStringList word_grid_rows(const QStringList &words, const QString &label, int col, int width) {
    int per_row = std::max(1, std::min(5, (width - int(label.size()) - 1) / col));
    QStringList rows;
    for (int i = 0; i < words.size(); i += per_row) {
        QString r;
        for (const auto &w : words.mid(i, per_row)) r += ljust(w, col);
        rows << rstrip(r);
    }
    return titled(label, rows);
}

const QList<QPair<QString, QString>> RECORD_FIELDS = {
    {"name", "Name"}, {"street", "Street"}, {"city", "City, State, ZIP"}, {"phone", "Telephone"}, {"dt", "Date / time"}};

QStringList record_rows(const Rec &rec, const QString &prefix) {
    QStringList rows;
    for (const auto &f : RECORD_FIELDS) {
        QString v = rec.value(prefix + "_" + f.first);
        if (!v.isEmpty())
            rows << (f.first == "phone" ? "TEL: " : f.first == "dt" ? "DATE/TIME: " : "") + v;
    }
    return rows;
}

QString email_atsign(const QString &text) {
    QString up = sub("\\bAT\\s+SIGN\\b", "ATSIGN", text.toUpper());
    bool sym = false;
    for (QChar c : up) if (!(c.isLetterOrNumber() || c.isSpace())) sym = true;
    if (sym) up = spell_punct(up, "email", QString(), true).text;
    return squash(up);
}

Rec emails_atsign(const Rec &rec) {
    Rec out = rec;
    for (const auto &k : ARRL_EMAIL_KEYS)
        if (!rec.value(k).isEmpty()) out[k] = email_atsign(rec.value(k));
    return out;
}

QString format_radiogram(const Rec &r0) {
    Rec rec = emails_atsign(r0);
    QStringList words = split(rec.value("body"));
    int col = 8;
    for (const auto &w : words) col = std::max<int>(col, w.size());
    col += 2;
    int width = PREVIEW_WIDTH;
    auto fill = [&](const Units &u) { return wl_fill(u, width, "   ", true); };
    QString hx = hx_text(rec);
    QStringList lines = {QString(width, '='), center("THE AMERICAN RADIO RELAY LEAGUE - RADIOGRAM", width),
                         QString(width, '=')};
    lines += fill({{"NUMBER:", rec.value("number")}, {"PREC:", rec.value("precedence")}, {"HX:", hx},
                   {"STATION OF ORIGIN:", rec.value("station_origin")}, {"CHECK:", rec.value("check_text")}});
    lines += fill({{"PLACE OF ORIGIN:", rec.value("place_origin")}, {"TIME FILED:", rec.value("time_filed")},
                   {"DATE:", rec.value("date_filed")}});
    lines << QString(width, '-');
    QStringList to_rows;
    for (const char *k : {"to_name", "to_street", "to_city"}) if (!rec.value(k).isEmpty()) to_rows << rec.value(k);
    if (!rec.value("to_phone").isEmpty()) to_rows << "TEL: " + rec.value("to_phone");
    if (!rec.value("to_email").isEmpty()) to_rows << "EMAIL: " + rec.value("to_email");
    lines += titled("TO:", to_rows);
    bool anyRx = false;
    for (const auto &k : RX_KEYS) if (!rec.value(k).isEmpty()) anyRx = true;
    if (anyRx) {
        QStringList rx_rows;
        auto joinNonEmpty = [](const QStringList &l) {
            QStringList o;
            for (const auto &x : l) if (!x.isEmpty()) o << x;
            return o.join(' ');
        };
        QStringList cand = {
            joinNonEmpty({rec.value("rx_station"), rec.value("rx_phone").isEmpty() ? "" : "PHONE: " + rec.value("rx_phone")}),
            joinNonEmpty({rec.value("rx_name"), rec.value("rx_email").isEmpty() ? "" : "EMAIL: " + rec.value("rx_email")}),
            rec.value("rx_street"), rec.value("rx_city")};
        for (const auto &r : cand) if (!r.isEmpty()) rx_rows << r;
        lines += titled("RECEIVED AT:", rx_rows);
    }
    if (!rec.value("handling").isEmpty()) {
        QString label = "OP NOTE:";
        QStringList rows;
        for (const auto &para : splitlines(rec.value("handling"))) {
            QStringList w = wrap(para, width - label.size() - 1);
            if (w.isEmpty()) w << "";
            rows += w;
        }
        lines += titled(label, rows);
    }
    lines << QString(width, '-');
    lines += word_grid_rows(words, "TEXT:", col, width);
    if (!rec.value("signature").isEmpty()) lines += titled("SIG:", splitlines(rec.value("signature")));
    if (!rec.value("sig_op_note").isEmpty()) lines += titled("SIG OP NOTE:", {rec.value("sig_op_note")});
    lines << QString(width, '-');
    lines += fill({{"REC'D FROM:", rec.value("rcvd_from")}, {"NET:", rec.value("rcvd_net")},
                   {"DATE/TIME:", rec.value("rcvd_dt")}});
    lines += fill({{"SENT TO:", rec.value("sent_to")}, {"NET:", rec.value("sent_net")},
                   {"DATE/TIME:", rec.value("sent_dt")}});
    for (const auto &lp : QList<QPair<QString, QString>>{{"ORIG:", "orig"}, {"DLVD:", "dlvd"}}) {
        QStringList rows = record_rows(rec, lp.second);
        if (!rows.isEmpty()) lines += titled(lp.first, rows);
    }
    lines << QString(width, '=');
    return fit_lines(lines, width).join('\n') + "\n";
}

QString hx_meaning(const QString &code, const QString &detail0) {
    QString text = hx_code_desc(code);
    if (code.isEmpty() || text.isEmpty()) return QString();
    QString detail = detail0.trimmed();
    if (code == "HXA" && !detail.isEmpty())
        return "HXA" + detail + ": Collect landline delivery authorized by addressee within " + detail +
               " miles (older meaning of HXA).";
    if (!detail.isEmpty()) {
        text = subf("^(HX[A-Z])\\s*\\((number|date|ID)\\)", text,
                    [&](const QRegularExpressionMatch &m) { return hx_group(m.captured(1), detail); });
        text.replace("___", detail);
    }
    return text;
}

// ---------------------------------------------------------------- WinLink text
QStringList wl_hang(const QString &label, const QString &value, int width) {
    QString prefix = label.isEmpty() ? QString() : label + " ";
    QString pad(std::min<int>(prefix.size(), 16), ' ');
    QStringList toks = split(value);
    if (!toks.isEmpty()) toks[0] = prefix + toks[0];
    else if (!label.isEmpty()) toks = QStringList{label};
    QStringList lines;
    QString cur;
    for (QString t : toks) {
        while (true) {
            QString cand = !cur.trimmed().isEmpty() ? cur + " " + t : cur + t;
            if (cand.size() <= width) { cur = cand; break; }
            if (!cur.trimmed().isEmpty()) { lines << cur; cur = pad; continue; }
            int room = width - cur.size();
            lines << cur + t.left(room);
            t = t.mid(room);
            cur = pad;
            if (t.isEmpty()) break;
        }
    }
    if (!cur.trimmed().isEmpty()) lines << cur;
    return lines;
}

QStringList wl_fill(const Units &units, int width, const QString &sep, bool keep_empty) {
    QStringList lines;
    QString cur;
    for (const auto &u : units) {
        if (u.second.trimmed().isEmpty() && !(keep_empty && !u.first.isEmpty())) continue;
        QStringList one = wl_hang(u.first, u.second, width);
        if (one.size() > 1) {
            if (!cur.isEmpty()) { lines << cur; cur.clear(); }
            lines += one;
            continue;
        }
        if (one.isEmpty()) continue;
        QString cand = !cur.isEmpty() ? cur + sep + one[0] : one[0];
        if (cand.size() <= width) cur = cand;
        else { lines << cur; cur = one[0]; }
    }
    if (!cur.isEmpty()) lines << cur;
    return lines;
}

QStringList wl_words(const QStringList &words, int per_line, int width) {
    QStringList lines, cur;
    for (const auto &w : words) {
        if (!cur.isEmpty() && (cur.size() >= per_line || (cur + QStringList{w}).join(' ').size() > width)) {
            lines << cur.join(' ');
            cur.clear();
        }
        cur << w;
    }
    if (!cur.isEmpty()) lines << cur.join(' ');
    return lines;
}

QString address_state(const QString &city) {
    QStringList words = split(place_from_city(city).toUpper());
    return (!words.isEmpty() && words.last().size() == 2 && isalpha(words.last())) ? words.last() : QString();
}

QString rri_subject(const Rec &rec) {
    CityZip cz = split_city_zip(rec.value("to_city"));
    QStringList parts;
    for (const auto &x : {QString("QTC 1"), norm_precedence(rec.value("precedence")), cz.place, cz.state, cz.zip5})
        if (!x.isEmpty()) parts << x;
    return parts.join(' ');
}

static QMap<QString, QString> rri_region_of() {
    static QMap<QString, QString> m = consts::strMap("RRI_REGION_OF");
    return m;
}

QString rri_note(const Rec &rec) {
    QString st = address_state(rec.value("to_city"));
    QString reg = rri_region_of().value(st);
    QString to = !reg.isEmpty()
                     ? "RRI-REGION" + reg
                     : "RRI-REGION# (the liaison of the addressee's region: " +
                           (!st.isEmpty() ? "no region is listed here for " + st : QString("City, State, ZIP has no state")) +
                           "; pick it in the Winlink Express Radiogram form)";
    return "To: " + to + "\nCc: RRI-ARCHIVE\nSubject: " + rri_subject(rec) +
           "\n(Paste the text below as the message body. Do not use zipcode@NTS addresses.)";
}

CityZip split_city_zip(const QString &city) {
    QString t = squash(city.toUpper());
    auto m = search("\\b(\\d{5})(?:\\s*(?:-|DASH)?\\s*(\\d{4}))?\\s*$", t);
    CityZip cz;
    QString place = t;
    if (m.hasMatch()) {
        cz.zip5 = m.captured(1);
        cz.plus4 = m.captured(2);
        place = t.left(m.capturedStart()).trimmed();
    }
    QStringList words = split(place);
    cz.state = (!words.isEmpty() && words.last().size() == 2 && isalpha(words.last())) ? words.last() : QString();
    cz.place = !cz.state.isEmpty() ? words.mid(0, words.size() - 1).join(' ') : place;
    return cz;
}

QString zip_problem(const QString &city) {
    static const QMap<QString, QString> ZIP3 = [] {
        QMap<QString, QString> m;
        QString all = consts::str("_ZIP3");
        all.replace('\n', '|');
        for (const auto &part : all.split('|')) {
            if (part.trimmed().isEmpty()) continue;
            QStringList rs = split(part);
            QString lo = rs[0].section('-', 0, 0), hi = rs[0].section('-', 1, 1);
            if (hi.isEmpty()) hi = lo;
            for (int z = lo.toInt(); z <= hi.toInt(); ++z) m[QString("%1").arg(z, 3, 10, QChar('0'))] = rs[1];
        }
        return m;
    }();
    static const QSet<QString> CANADA = consts::strSet("CANADA");
    static const QMap<QString, QStringList> ALSO = [] {
        QMap<QString, QStringList> m;
        for (const auto &kv : consts::dictItems("ZIP3_ALSO")) m[kv.first.toString()] = consts::toStrList(kv.second);
        return m;
    }();
    CityZip cz = split_city_zip(city);
    QString up = city.toUpper();
    bool canadaWord = false;
    for (const auto &w : split(up)) if (CANADA.contains(w)) canadaWord = true;
    if (CANADA.contains(cz.state) || (cz.zip5.isEmpty() && canadaWord) ||
        search("\\b[A-Z]\\d[A-Z]\\s*\\d[A-Z]\\d\\b", up).hasMatch())
        return QString();
    QString t = up;
    if (cz.zip5.isEmpty()) {
        QString tail = t;
        if (!cz.state.isEmpty()) tail = t.split(cz.state).last();
        if (search("\\d", tail).hasMatch()) return "The ZIP code should be 5 figures (or ZIP+4: 5 figures and 4 figures).";
        return QString();
    }
    if (cz.zip5 == "00000") return "00000 is not a ZIP code.";
    QString z3 = cz.zip5.left(3);
    if (!ZIP3.contains(z3)) return "No state uses ZIP codes starting " + z3 + ".";
    QString home = ZIP3.value(z3);
    if (!cz.state.isEmpty() && cz.state != home && !ALSO.value(z3).contains(cz.state))
        return "ZIP " + cz.zip5 + " is in " + home + ", not " + cz.state + ".";
    return QString();
}

QString winlink_radiogram_text(const Rec &r0) {
    Rec rec = emails_atsign(r0);
    QString hx = hx_text(rec);
    QStringList lines = wl_fill({{"", rec.value("number")}, {"", rec.value("precedence")}, {"", hx},
                                 {"", rec.value("station_origin")}, {"", rec.value("check_text")},
                                 {"", rec.value("place_origin")}, {"", rec.value("time_filed")},
                                 {"", rec.value("date_filed")}}, WINLINK_WIDTH, " ");
    for (const char *k : {"to_name", "to_street", "to_city"}) if (!rec.value(k).isEmpty()) lines += wl_hang("", rec.value(k));
    if (!rec.value("to_phone").isEmpty()) lines += wl_hang("", rec.value("to_phone"));
    if (!rec.value("to_email").isEmpty()) lines += wl_hang("", rec.value("to_email"));
    if (!rec.value("handling").isEmpty()) lines += wl_hang("OP NOTE", rec.value("handling"));
    lines << "BT";
    lines += wl_words(split(rec.value("body")));
    lines << "BT";
    for (const auto &sig : splitlines(rec.value("signature"))) if (!sig.trimmed().isEmpty()) lines += wl_hang("", sig);
    if (!rec.value("sig_op_note").isEmpty()) lines += wl_hang("OP NOTE", rec.value("sig_op_note"));
    lines << "AR";
    return lines.join('\n') + "\n";
}

// ---------------------------------------------------------------- NTS 2.0 delivery standard
const QStringList DELIVERY_METHODS = {"IN PERSON OR LIVE PHONE", "VOICEMAIL", "VOICEMAIL NAME CONFIRMED",
                                      "EMAIL OR TEXT", "EMAIL OR TEXT REPLY CONFIRMED", "USPS MAIL"};
static const QMap<QString, QPair<double, double>> TDS_HOURS = {
    {"EMERGENCY", {0.5, 0.5}}, {"P", {2, 2}}, {"W", {24, 24}}, {"C", {48, 48}}, {"R", {120, 72}}};
static const QMap<QString, QString> TDS_NAMES = {
    {"EMERGENCY", "EMERGENCY"}, {"P", "Priority"}, {"W", "Welfare"}, {"C", "Certified"}, {"R", "Routine"}};
static const QMap<QString, QStringList> DELIVERY_ALLOWED = {
    {"R", DELIVERY_METHODS},
    {"C", {"IN PERSON OR LIVE PHONE", "VOICEMAIL NAME CONFIRMED", "EMAIL OR TEXT REPLY CONFIRMED"}},
    {"W", {"IN PERSON OR LIVE PHONE", "VOICEMAIL NAME CONFIRMED", "EMAIL OR TEXT REPLY CONFIRMED"}},
    {"P", {"IN PERSON OR LIVE PHONE", "EMAIL OR TEXT REPLY CONFIRMED"}},
    {"EMERGENCY", {"IN PERSON OR LIVE PHONE"}}};
QString delivery_rules(const QString &prec) { return consts::strMap("DELIVERY_RULES").value(prec); }

// (UTC moment or invalid, time missing)
static QPair<QDateTime, bool> utc_of(const QString &date_text, const QString &time_text, const QString &zone,
                                     QDateTime hint = QDateTime()) {
    if (!hint.isValid()) hint = QDateTime::currentDateTimeUtc();
    QString date = tidy_date(date_text);
    auto m = fullmatch("([A-Z]{3}) (\\d{1,2})", date);
    if (!m.hasMatch() || !MONTHS.contains(m.captured(1))) return {QDateTime(), false};
    auto t = fullmatch("(\\d{2})(\\d{2})([A-Z]*)", tidy_time(time_text));
    int hh = 0, mm = 0;
    if (t.hasMatch()) { hh = t.captured(1).toInt(); mm = t.captured(2).toInt(); }
    QDate d(hint.toUTC().date().year(), MONTHS.indexOf(m.captured(1)) + 1, m.captured(2).toInt());
    if (!d.isValid()) return {QDateTime(), false};
    QDateTime when(d, QTime(std::min(hh, 23), std::min(mm, 59)), QTimeZone::utc());
    if (!(t.hasMatch() && t.captured(3) == "Z")) {
        QDateTime local = zone_now(zone).first;
        QDateTime un = QDateTime::currentDateTimeUtc();
        qint64 offs = naive(un.date(), un.time()).secsTo(local);
        qint64 offMin = qRound64(offs / 60.0);
        when = when.addSecs(-offMin * 60);
    }
    if (hint.secsTo(when) > 2 * 86400) {
        QDate d2(when.date().year() - 1, when.date().month(), when.date().day());
        if (!d2.isValid()) d2 = QDate(when.date().year() - 1, when.date().month(), 28);
        when = QDateTime(d2, when.time(), QTimeZone::utc());
    }
    return {when, !t.hasMatch()};
}

static QString span(qint64 secs) {
    qint64 mins = std::llabs(secs) / 60;
    qint64 d = mins / 1440, rem = mins % 1440;
    qint64 h = rem / 60, m = rem % 60;
    if (d) return QString("%1D %2H").arg(d).arg(h);
    return h ? QString("%1H %2M").arg(h).arg(m) : QString("%1M").arg(m);
}

DeliveryStatus delivery_status(const Rec &rec, const QString &zone, const QDateTime &now0) {
    QDateTime now = now0.isValid() ? now0 : QDateTime::currentDateTimeUtc();
    QStringList pw = split(norm_precedence(rec.value("precedence")));
    QString prec = pw.isEmpty() ? "R" : pw.last();
    if (!TDS_HOURS.contains(prec)) prec = "R";
    double e2e_h = TDS_HOURS[prec].first, relay_h = TDS_HOURS[prec].second;
    auto [origin, no_time] = utc_of(rec.value("date_filed"), rec.value("time_filed"), zone, now);
    if (!origin.isValid())
        return {"", "Delivery standard: the date filed is needed to work out the time limits.", ""};
    QDateTime e2e = origin.addSecs(qint64(e2e_h * 3600));
    auto rdt = split_log_date_time(rec.value("rcvd_dt"));
    QDateTime received = utc_of(rdt.first, rdt.second, zone, now).first;
    if (!received.isValid()) received = origin;
    QDateTime relay = received.addSecs(qint64(relay_h * 3600));
    QString name = TDS_NAMES[prec];
    QString limits = name + ": deliver within " + span(qint64(e2e_h * 3600)) + " of filing (by " +
                     MONTHS[e2e.date().month() - 1] + " " + QString::number(e2e.date().day()) + " " +
                     e2e.toString("HHmm") + "Z)" +
                     (relay_h == e2e_h ? QString() : ", relay within " + span(qint64(relay_h * 3600)) + " of receipt") +
                     (no_time ? " (no time filed: midnight assumed)" : "");
    auto ddt = split_log_date_time(rec.value("dlvd_dt"));
    QDateTime delivered = utc_of(ddt.first, ddt.second, zone, now).first;
    if (delivered.isValid()) {
        if (delivered <= e2e) return {"DLVD", "Delivered on time. " + limits + ".", "ok"};
        return {"DLVD", "Delivered late (" + span(e2e.secsTo(delivered)) +
                            " after the limit): service the originating station with the date and time. " + limits + ".",
                "warn"};
    }
    auto sdt = split_log_date_time(rec.value("sent_dt"));
    QDateTime sent = utc_of(sdt.first, sdt.second, zone, now).first;
    if (sent.isValid()) {
        if (sent <= std::min(relay, e2e)) return {"SENT", "Relayed on time. " + limits + ".", "ok"};
        return {"SENT", "Relayed late: if it will miss the end-to-end limit, service the originating station. " + limits + ".",
                "warn"};
    }
    bool past_relay = now > relay, past_e2e = now > e2e;
    if (past_relay && past_e2e)
        return {"LOST", "LOST: past both the relay and end-to-end limits. Deliver or relay it now and service the "
                        "originating station. " + limits + ".", "late"};
    if (past_e2e)
        return {"LATE", "LATE: past the end-to-end limit by " + span(e2e.secsTo(now)) +
                            ". Relay or deliver it, then service the originating station. " + limits + ".", "late"};
    if (past_relay)
        return {"DELAY", "DELAYED: past the relay limit by " + span(relay.secsTo(now)) + "; pass it on now. " + limits + ".",
                "warn"};
    qint64 left = now.secsTo(std::min(relay, e2e));
    QString shortText = left >= 86400 ? QString("%1D").arg(left / 86400)
                        : left >= 3600 ? QString("%1H").arg(left / 3600)
                                       : QString("%1M").arg(left / 60);
    return {shortText, "On time: " + span(left) + " left. " + limits + ".", "ok"};
}

QString delivery_problem(const Rec &rec) {
    QStringList pw = split(norm_precedence(rec.value("precedence")));
    QString prec = pw.isEmpty() ? "R" : pw.last();
    if (!DELIVERY_ALLOWED.contains(prec)) prec = "R";
    QString method = rec.value("dlvd_method").trimmed();
    if (!method.isEmpty() && !DELIVERY_ALLOWED[prec].contains(method))
        return "Delivered by " + method + ", which is not allowed. " + delivery_rules(prec);
    if ((prec == "P" || prec == "EMERGENCY") && (!rec.value("dlvd_dt").isEmpty() || !method.isEmpty()) &&
        rec.value("dlvd_confirmed").trimmed().isEmpty())
        return "Receipt of a Priority or EMERGENCY message must be confirmed by the addressee or a designee (e.g. an "
               "EOC or ICS message router): fill in Confirmed by in the DLVD record.";
    return QString();
}

// ---------------------------------------------------------------- service messages
QString place_from_city(const QString &city) {
    return sub("\\s+\\d{5}(?:\\s*-?\\s*\\d{4})?$", "", squash(city));
}

QString last_name(const QString &name) {
    static const QStringList skip = {"JR", "SR", "II", "III", "MD", "PHD"};
    QStringList words;
    for (const auto &w : split(name.toUpper())) if (isalpha(w) && !skip.contains(w)) words << w;
    return words.isEmpty() ? QString() : words.last();
}

QString figures_of(const QString &num) { return sub("\\D", "", num); }

QString log_short(const QString &dt) {
    auto [date, hhmm] = split_log_date_time(dt);
    auto m = fullmatch("([A-Z]{3}) (\\d{1,2})", date);
    if (m.hasMatch() && MONTHS.contains(m.captured(1)))
        date = QString::number(MONTHS.indexOf(m.captured(1)) + 1) + "/" + m.captured(2);
    QStringList p;
    for (const auto &x : {date, hhmm}) if (!x.isEmpty()) p << x;
    return p.join(' ');
}

const QList<QPair<QString, QString>> SERVICE_KINDS = {
    {"undeliverable", "Undeliverable (ARL SIXTY SEVEN)"},
    {"delivered", "Delivery report for HXC (ARL FORTY SEVEN)"},
    {"relayed", "Relay / delivery report for HXD (ARL NINETY FOUR)"},
};

// textwrap.wrap
QStringList py::wrap(const QString &text, int width, const QString &initial, const QString &subsequent) {
    QStringList words = split(text);
    QStringList lines;
    if (words.isEmpty()) return lines;
    QString cur = initial;
    bool curHasWord = false;
    int idx = 0;
    while (idx < words.size()) {
        QString w = words[idx];
        QString indent = lines.isEmpty() ? initial : subsequent;
        if (!curHasWord) cur = indent;
        int room = width - cur.size() - (curHasWord ? 1 : 0);
        if (w.size() <= room) {
            cur += (curHasWord ? " " : "") + w;
            curHasWord = true;
            ++idx;
            continue;
        }
        if (!curHasWord) {   // a word longer than a whole line: break it
            int r = std::max(1, width - int(cur.size()));
            cur += w.left(r);
            words[idx] = w.mid(r);
            lines << cur;
            curHasWord = false;
            if (words[idx].isEmpty()) ++idx;
            continue;
        }
        lines << cur;
        curHasWord = false;
    }
    if (curHasWord) lines << cur;
    return lines;
}

QRegularExpression wildcard_regex(const QString &term) {
    QString pat;
    for (const QChar ch : term) {
        if (ch == '%') pat += ".*?";
        else if (ch == '?') pat += ".";
        else pat += QRegularExpression::escape(QString(ch));
    }
    return cached_re(pat, QRegularExpression::CaseInsensitiveOption |
                                       QRegularExpression::DotMatchesEverythingOption |
                                       QRegularExpression::UseUnicodePropertiesOption);
}

bool wild_contains(const QString &text, const QString &term) {
    if (term.isEmpty()) return true;
    if (!term.contains('%') && !term.contains('?')) return text.contains(term, Qt::CaseInsensitive);
    return wildcard_regex(term).match(text).hasMatch();
}

QString wildcard_like(const QString &term) {
    QString out = "%";
    for (const QChar ch : term) {
        if (ch == '\\' || ch == '_') out += QString("\\") + ch;
        else if (ch == '?') out += '_';
        else out += ch;
    }
    return out + "%";
}
