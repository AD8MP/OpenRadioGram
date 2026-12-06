// Runs the shared test cases through the C++ port (compare with run_py.py).
#include "core.h"
#include "db.h"
#include "pdf.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <algorithm>

static Rec rec_of(const QJsonValue &v) {
    Rec r;
    auto o = v.toObject();
    for (auto it = o.begin(); it != o.end(); ++it) r[it.key()] = it.value().toString();
    return r;
}
static QJsonArray strs(const QStringList &l) { return QJsonArray::fromStringList(l); }
static QJsonArray pairs(const QList<QPair<QString, QString>> &p) {
    QJsonArray a;
    for (const auto &x : p) a.append(QJsonArray{x.first, x.second});
    return a;
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QFile f(argv[1]);
    f.open(QIODevice::ReadOnly);
    QJsonArray cases = QJsonDocument::fromJson(f.readAll()).array();
    QJsonArray out;
    QTemporaryDir tmp;
    for (const auto &cv : cases) {
        QJsonArray c = cv.toArray();
        QString fn = c[0].toString();
        QJsonArray a = c[1].toArray();
        QJsonValue r;
        auto s = [&](int i) { return a[i].toString(); };
        if (fn == "spell_punct") {
            auto x = spell_punct(s(0), s(1), s(2), a[3].toBool(), s(4));
            r = QJsonArray{x.text, x.end, x.subst};
        } else if (fn == "spell_at_cursor") {
            auto x = spell_at_cursor(s(0), s(1), s(2), a[3].toBool());
            r = QJsonArray{x.text, x.pos};
        } else if (fn == "arrl_tidy") r = arrl_tidy(s(0), s(1));
        else if (fn == "hx_box_pairs") r = pairs(hx_box_pairs(s(0)));
        else if (fn == "hx_box_store") { auto x = hx_box_store(s(0)); r = QJsonArray{x.first, x.second}; }
        else if (fn == "hx_box_typing_ok") r = hx_box_typing_ok(s(0));
        else if (fn == "hx_codes") r = strs(hx_codes(s(0)));
        else if (fn == "hx_pairs") r = pairs(hx_pairs(s(0), s(1)));
        else if (fn == "hx_text") r = hx_text(rec_of(a[0]));
        else if (fn == "tidy_date") r = tidy_date(s(0));
        else if (fn == "ics_date") r = ics_date(s(0), a[1].isBool() ? -1 : a[1].toInt());
        else if (fn == "split_log_date_time") { auto x = split_log_date_time(s(0)); r = QJsonArray{x.first, x.second}; }
        else if (fn == "split_ics_date_time") { auto x = split_ics_date_time(s(0)); r = QJsonArray{x.first, x.second}; }
        else if (fn == "tidy_time") r = tidy_time(s(0));
        else if (fn == "time_ok") r = time_ok(s(0));
        else if (fn == "norm_precedence") r = norm_precedence(s(0));
        else if (fn == "precedence_typing_ok") r = precedence_typing_ok(s(0));
        else if (fn == "states_to_codes") r = states_to_codes(s(0));
        else if (fn == "split_city_zip") { auto x = split_city_zip(s(0)); r = QJsonArray{x.place, x.state, x.zip5, x.plus4}; }
        else if (fn == "zip_problem") r = zip_problem(s(0));
        else if (fn == "city_state") r = city_state(s(0));
        else if (fn == "place_from_city") r = place_from_city(s(0));
        else if (fn == "address_state") r = address_state(s(0));
        else if (fn == "plain_english") r = plain_english(s(0));
        else if (fn == "number_words") r = number_words(a[0].toInt());
        else if (fn == "format_radiogram") r = format_radiogram(rec_of(a[0]));
        else if (fn == "winlink_radiogram_text") r = winlink_radiogram_text(rec_of(a[0]));
        else if (fn == "voice_radiogram_text") r = voice_radiogram_text(rec_of(a[0]));
        else if (fn == "rri_note") r = rri_note(rec_of(a[0]));
        else if (fn == "delivery_problem") r = delivery_problem(rec_of(a[0]));
        else if (fn == "crc_of") r = double(Database::crc_of(rec_of(a[0])));
        else if (fn == "ics_crc_of") r = double(Database::ics_crc_of(rec_of(a[0])));
        else if (fn == "pdf_radiogram" || fn == "pdf_ics213") {
            FormPDF pdf = fn == "pdf_radiogram" ? build_radiogram_pdf(rec_of(a[0])) : build_ics213_pdf(rec_of(a[0]));
            QString p = tmp.filePath("x.pdf");
            pdf.save(p);
            QFile pf(p);
            pf.open(QIODevice::ReadOnly);
            r = QString(QCryptographicHash::hash(pf.readAll(), QCryptographicHash::Md5).toHex());
        } else if (fn == "delivery_status") {
            QDateTime now = QDateTime::fromString(s(2), Qt::ISODate);
            now = QDateTime(now.date(), now.time(), QTimeZone::utc());
            auto x = delivery_status(rec_of(a[0]), s(1), now);
            r = QJsonArray{x.shortText, x.longText, x.level.isEmpty() ? QJsonValue() : QJsonValue(x.level)};
        } else if (fn == "service_text") r = service_text(s(0), rec_of(a[1]), s(2), s(3), s(4));
        else if (fn == "book_text" || fn == "voice_book_text" || fn == "book_problems" || fn == "book_summary") {
            QList<Rec> recs;
            for (const auto &x : a[0].toArray()) recs << rec_of(x);
            if (fn == "book_text") r = book_text(recs, s(1));
            else if (fn == "voice_book_text") r = voice_book_text(recs, s(1));
            else if (fn == "book_problems") r = strs(book_problems(recs));
            else r = book_summary(recs);
        } else if (fn == "format_ics213") r = format_ics213(rec_of(a[0]));
        else if (fn == "voice_ics213_text") r = voice_ics213_text(rec_of(a[0]));
        else if (fn == "winlink_ics213_text") r = winlink_ics213_text(rec_of(a[0]));
        else if (fn == "ics_fields") r = pairs(ics_fields(rec_of(a[0])));
        else if (fn == "ics_ref") r = ics_ref(rec_of(a[0]));
        else if (fn == "ics_radiogram_lines") r = strs(ics_radiogram(rec_of(a[0]), rec_of(a[1])).second.mid(1));
        else if (fn == "sort_order") {
            QString col = s(0);
            QStringList vals;
            for (const auto &x : a[1].toArray()) vals << x.toString();
            std::stable_sort(vals.begin(), vals.end(),
                             [&](const QString &p, const QString &q) { return sort_value(col, p) < sort_value(col, q); });
            r = strs(vals);
        } else r = "UNKNOWN " + fn;
        out.append(r);
    }
    QFile o(argv[2]);
    o.open(QIODevice::WriteOnly);
    o.write(QJsonDocument(out).toJson());
    return 0;
}
