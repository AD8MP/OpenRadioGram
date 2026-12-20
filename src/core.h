// OpenRadioGram core: the radiogram rules (MPG 104A), formats and helpers, with no GUI.
// Ported from openradiogram.py (OpenRadioGram Ver 1.51); function names follow the original.
#pragma once
#include "pyutil.h"
#include <QDateTime>
#include <QTimeZone>
#include <QSet>
#include <QRegularExpression>
#include <tuple>

extern const QString APP_TITLE;
extern const QString DB_FILE_NAME;
extern const QString CONFIG_PATH;

QString program_dir();
QString default_db_path();
QJsonObject load_config();
void save_config(const QJsonObject &cfg);
QString configured_db_path();
bool is_radiogram_db(const QString &path);

extern const QStringList BASE_PRECEDENCES;
extern const QStringList PRECEDENCES;
QString precedence_info(const QString &p);
constexpr int WORD_LIMIT = 25;
extern const QStringList HX_NEEDS_DETAIL;
constexpr int HX_MAX = 3;
extern const QString ROW_GREEN, ROW_RED, ROW_BLUE, SEL_ORANGE;
QList<QPair<QString, QString>> hx_codes_table();   // HX_CODES in order ("" first)
QString hx_code_desc(const QString &code);
extern const QString HX_LETTERS;
extern const QStringList COLUMNS;
extern const QStringList KEY_IF_FILLED;
extern const QStringList ARRL_ADDR_KEYS, ARRL_PHONE_KEYS, ARRL_STATE_KEYS, ARRL_EMAIL_KEYS,
    ARRL_TEXT_KEYS, RX_KEYS, TEXT_COLUMNS, VAR_KEYS;
extern const QMap<QString, QPair<QString, QString>> LOG_SPLIT;
extern const QStringList ICS_COLUMNS, ICS_WORD_COLUMNS, ICS_TEXT_KEYS, ICS_VAR_KEYS, ICS_SPLIT_KEYS;
extern const QStringList NOT_IN_KEY;

QString arrl_mode(const QString &key);
QString states_to_codes(const QString &text);
QString spell_direction(const QString &text);
bool place_has_state(const QString &text);
QString phone_groups(const QString &text);

bool hx_detail_valid(const QString &code, const QString &detail);
using HxPairs = QList<QPair<QString, QString>>;
QPair<QStringList, QString> hx_scan(const QString &text);
QStringList hx_codes(const QString &text);
HxPairs hx_box_pairs(const QString &text);
QString hx_box_text(const HxPairs &pairs);
QPair<QString, QString> hx_box_store(const QString &text);
bool hx_box_typing_ok(const QString &text);
HxPairs hx_pairs(const QString &codes_text, const QString &details_text);
QString hx_group(const QString &code, const QString &detail);
QString hx_text(const Rec &rec);

QString punct_word(QChar c);     // PUNCT_WORDS
QString email_word(QChar c);     // EMAIL_WORDS
bool in_web_address(const QStringList &tokens);
bool after_at_sign(const QStringList &words_before);
struct Spelled { QString text; int end; bool subst; };
Spelled spell_punct(const QString &s, const QString &mode = QStringLiteral("at"),
                    const QString &context = QString(), bool settle = false,
                    const QString &keep = QString());
QStringList text_words_of(const QStringList &grid_words);
QString upper_keep(const QString &s);

struct ListColumn { QString id, title; int width; QString field; };
extern const QList<ListColumn> LIST_COLUMNS;
QString city_state(const QString &text);
extern const QStringList MONTHS;
struct SortKey {
    QString s0; qint64 year = 0, n1 = 0, n2 = 0; QString t;
    bool operator<(const SortKey &o) const {
        if (s0 != o.s0) return s0 < o.s0;
        if (year != o.year) return year < o.year;
        if (n1 != o.n1) return n1 < o.n1;
        if (n2 != o.n2) return n2 < o.n2;
        return t < o.t;
    }
};
SortKey sort_value(const QString &col, const QString &text);

QString precedence_tip();
QString hx_tip_intro();
QString hx_tip();
QString norm_precedence(const QString &text);
QString tidy_date(const QString &text);
// year: 0 = this year; -1 = False (leave a date without a year as it is)
QString ics_date(const QString &text, int year = 0);
QPair<QString, QString> split_ics_date_time(const QString &text);
int year_in(const QString &text);                  // the year typed in a date, or 0
QString month_day_key(const QString &text);        // "MM/dd" of a date in any form, to compare
QString ics_md(const QString &text);               // an ICS date without its year: "12/05"
QString ics_with_year(const QString &text, const QString &year);   // "12/05/2026"
QDate date_with_year(const QString &text, const QString &year);
QString guess_year(const QString &date_text, const QString &created);   // for records saved before years were kept
// Search boxes: "%" matches zero or more characters and "?" one character; the rest is found
// anywhere in the text, ignoring case.
QRegularExpression wildcard_regex(const QString &term);
bool wild_contains(const QString &text, const QString &term);
QString wildcard_like(const QString &term);   // the same search as an SQL LIKE pattern (ESCAPE '\\')
QPair<QString, QString> split_log_date_time(const QString &text);
QString tidy_time(const QString &text);
bool time_ok(const QString &text);
bool number_ok(const QString &text);
bool is_emergency(const QString &prec);
bool precedence_typing_ok(const QString &text);
QString safe_name(const QString &text);

QStringList time_zone_names();     // TIME_ZONES keys, in order
extern const QString SYSTEM_ZONE;
constexpr int AUTO_BACKUP_KEEP = 10;
QString system_zone_abbrev();
// (local date and time as a "naive" QDateTime (UTC spec), zone abbreviation)
QPair<QDateTime, QString> zone_now(const QString &zone, const QDateTime &utc = QDateTime());

QString arrl_tidy(const QString &key, const QString &value);
struct SpellCursor { QString text; int pos; };
SpellCursor spell_at_cursor(QString text, QString before, const QString &mode = QStringLiteral("at"),
                            bool hold = true);
bool is_spelled_word(const QString &w);

QString number_words(int n);
QMap<int, QString> arl_texts();
QList<QPair<QString, QString>> arl_rows();
QString plain_english(const QString &body);

constexpr int PREVIEW_WIDTH = 72;
QStringList fit_lines(const QStringList &lines, int width = PREVIEW_WIDTH);
QStringList titled(const QString &label, const QStringList &rows);
QStringList word_grid_rows(const QStringList &words, const QString &label, int col,
                           int width = PREVIEW_WIDTH);
extern const QList<QPair<QString, QString>> RECORD_FIELDS;
QStringList record_rows(const Rec &rec, const QString &prefix);
QString email_atsign(const QString &text);
Rec emails_atsign(const Rec &rec);
QString format_radiogram(const Rec &rec);

QString hx_meaning(const QString &code, const QString &detail);

constexpr int WINLINK_WIDTH = 78;
using Units = QList<QPair<QString, QString>>;
QStringList wl_hang(const QString &label, const QString &value, int width = WINLINK_WIDTH);
QStringList wl_fill(const Units &units, int width = WINLINK_WIDTH, const QString &sep = QStringLiteral("   "),
                    bool keep_empty = false);
QStringList wl_words(const QStringList &words, int per_line = 5, int width = WINLINK_WIDTH);
QString address_state(const QString &city);
QString rri_subject(const Rec &rec);
QString rri_note(const Rec &rec);
struct CityZip { QString place, state, zip5, plus4; };
CityZip split_city_zip(const QString &city);
QString zip_problem(const QString &city);
QString winlink_radiogram_text(const Rec &rec);

extern const QStringList DELIVERY_METHODS;
QString delivery_rules(const QString &prec);
struct DeliveryStatus { QString shortText, longText, level; };
DeliveryStatus delivery_status(const Rec &rec, const QString &zone, const QDateTime &now = QDateTime());
QString delivery_problem(const Rec &rec);

QString place_from_city(const QString &city);
QString last_name(const QString &name);
QString figures_of(const QString &num);
QString log_short(const QString &dt);
extern const QList<QPair<QString, QString>> SERVICE_KINDS;
QString service_text(const QString &kind, const Rec &rec, const QString &reason = QString(),
                     const QString &when = QString(), const QString &method = QString());

// ---- part 2: ICS 213 as radiogram, ICS 309 log, voice, books (openradiogram.py 3495-4345)
QString ics_ref(const Rec &rec);
QList<QPair<QString, QString>> ics_fields(const Rec &rec);
QPair<Rec, QStringList> ics_radiogram(const Rec &rec, const Rec &my);
QString winlink_ics213_text(const Rec &rec, const Rec &my = Rec());
QDateTime log_when(const QString &date_text, const QString &time_text, const QDateTime &year_hint);
QString log309_time(const QDateTime &when, const QString &time_text);
struct LogEntry { QDateTime when; QString time, from, from_nr, to, to_nr, message; };
QList<LogEntry> comm_log_entries(const QList<Rec> &radiograms, const QList<Rec> &ics, const QDate &start,
                                 const QDate &end, const QString &my_call = QString());
struct Ics309Info { QString incident, from, to, net, operator_, prepared; };
QString format_ics309(const Ics309Info &info, const QList<LogEntry> &entries);

QString voice_precedence(const QString &prec);
QString voice_chars(const QString &s);
QString voice_spell(const QString &word);
QString voice_figures(const QString &digits);
QPair<QString, bool> voice_group(const QString &g, bool spell = false);
QStringList voice_text_lines(const QStringList &words, int per_phrase = 5);
QString voice_date(const QString &text);
extern const QList<QPair<QString, QString>> VOICE_ENDINGS;
QString voice_radiogram_text(const Rec &rec, const QString &ending = QStringLiteral("END NO MORE"));
QString voice_ics213_text(const Rec &rec, const QString &ending = QStringLiteral("END NO MORE"));

extern const QRegularExpression BOOK_RE;
struct BookPlan { QList<QStringList> fixed_items, var_items; QSet<QString> fixed; };
BookPlan book_plan(const QList<Rec> &recs);
QList<Rec> book_sorted(const QList<Rec> &recs);
QStringList book_problems(const QList<Rec> &recs);
QString book_summary(const QList<Rec> &recs);
QString voice_book_text(const QList<Rec> &recs, const QString &ending = QStringLiteral("END NO MORE"));
QString book_text(const QList<Rec> &recs, const QString &book_id = QString());
QString expected_check(const QString &body, const QString &check = QString());
