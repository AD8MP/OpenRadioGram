#include "pdf.h"
#include "consts.h"
#include <QApplication>
#include <QDesktopServices>
#include <QFontDatabase>
#include <QFontMetricsF>
#include <QPainter>
#include <QPdfWriter>
#include <QSet>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QUrl>
#include <algorithm>
#include <cmath>

using namespace py;

// ---------------------------------------------------------------- fonts
// One list for the screen, the word blocks and the PDF files: the fonts that come with
// Windows 10 and 11, in alphabetical order, keeping only those installed on this PC.
// PDF files embed the font chosen (only the letters used), so any of them prints the same
// on every computer.
static const char *const WINDOWS_FONTS[] = {
    "Arial", "Bahnschrift", "Calibri", "Cambria", "Candara", "Cascadia Code", "Cascadia Mono",
    "Comic Sans MS", "Consolas", "Constantia", "Corbel", "Courier New", "Franklin Gothic Medium",
    "Georgia", "Lucida Console", "Lucida Sans Unicode", "Palatino Linotype", "Segoe UI", "Sitka Text",
    "Tahoma", "Times New Roman", "Trebuchet MS", "Verdana"};

QStringList font_choices() {
    static QStringList list;
    if (list.isEmpty()) {
        QStringList have = QFontDatabase::families();
        QSet<QString> lower;
        for (const auto &f : have) lower << f.toLower();
        for (const char *f : WINDOWS_FONTS)
            if (lower.contains(QString(f).toLower())) list << f;
#ifndef Q_OS_WIN
        for (const char *f : {"DejaVu Sans", "DejaVu Sans Mono", "DejaVu Serif"})
            if (lower.contains(QString(f).toLower())) list << f;
#endif
    }
    return list;
}

// a saved font name from the old lists (Tk names) or a font no longer installed
QString known_font(const QString &name, const QString &fallback) {
    static const QMap<QString, QString> old = {
        {"Helvetica", "Arial"}, {"Times", "Times New Roman"}, {"Courier", "Courier New"}};
    QString n = old.value(name, name);
    if (font_choices().contains(n)) return n;
    return fallback;
}

QString default_pdf_family() {
    QStringList c = font_choices();
    for (const char *f : {"Arial", "DejaVu Sans"})
        if (c.contains(f)) return f;
    return c.isEmpty() ? QApplication::font().family() : c.first();
}

static QString g_pdf_family;

void set_pdf_family(const QString &family) { g_pdf_family = known_font(family, default_pdf_family()); }
QString pdf_family() { return g_pdf_family.isEmpty() ? default_pdf_family() : g_pdf_family; }

static QString fixed_family() {
    QStringList c = font_choices();
    for (const char *f : {"Courier New", "Consolas", "DejaVu Sans Mono"})
        if (c.contains(f)) return f;
    return QFontDatabase::systemFont(QFontDatabase::FixedFont).family();
}

// fonts 1 and 2: the chosen family, regular and bold; 3 and 4: a fixed-pitch font
static const double REF = 1000;   // fonts are measured and drawn at 1000 px, then scaled
static QFont pdf_font(int font) {
    QFont f(font >= 3 ? fixed_family() : pdf_family());
    f.setPixelSize(int(REF));
    f.setBold(font == 2 || font == 4);
    f.setHintingPreference(QFont::PreferNoHinting);
    f.setKerning(false);
    return f;
}

double text_width(const QString &s, double size, int font) {
    static QMap<QString, QFontMetricsF *> cache;
    QString key = pdf_family() + QString::number(font);
    if (!cache.contains(key)) cache[key] = new QFontMetricsF(pdf_font(font));
    return cache[key]->horizontalAdvance(s) * size / REF;
}

SimplePDF::SimplePDF() { new_page(); }

void SimplePDF::new_page() {
    pages.append(QList<PdfOp>());
    cur = pages.size() - 1;
}

void SimplePDF::text(double x, double y, const QString &s, double size, int font, double gray) {
    PdfOp o;
    o.kind = PdfOp::Text;
    o.x = x; o.y = y; o.size = size; o.font = font; o.gray = gray; o.s = s;
    ops().append(o);
}

void SimplePDF::line(double x1, double y1, double x2, double y2, double lw) {
    PdfOp o;
    o.kind = PdfOp::Line;
    o.x = x1; o.y = y1; o.w = x2; o.h = y2; o.lw = lw;
    ops().append(o);
}

void SimplePDF::rect(double x, double y, double w, double h, double fill, double lw) {
    PdfOp o;
    o.kind = PdfOp::Rect;
    o.x = x; o.y = y; o.w = w; o.h = h; o.fill = fill; o.lw = lw;
    ops().append(o);
}

bool SimplePDF::save(const QString &path, QString *error) {
    int n = pages.size();
    if (!footer.isEmpty()) {
        for (int i = 0; i < n; ++i) {
            QString label = footer + (n > 1 ? QString("   -   Page %1 of %2").arg(i + 1).arg(n) : QString());
            cur = i;
            text((W - text_width(label, 7, 1)) / 2, H - 26, label, 7, 1, 0.45);
        }
    }
    QString tmp = path + ".part";
    {
        QPdfWriter w(tmp);
        w.setPageSize(QPageSize(QPageSize::Letter));
        w.setPageMargins(QMarginsF(0, 0, 0, 0));
        w.setResolution(72);              // one unit = one point, as in the PDF itself
        w.setCreator("OpenRadioGram");
        w.setTitle(QFileInfo(path).completeBaseName());
        QPainter p;
        if (!p.begin(&w)) {
            if (error) *error = "could not write " + path;
            QFile::remove(tmp);
            return false;
        }
        p.setRenderHint(QPainter::Antialiasing);
        QMap<int, QFont> fonts;
        for (int i = 0; i < n; ++i) {
            if (i) w.newPage();
            for (const PdfOp &o : pages[i]) {
                if (o.kind == PdfOp::Text) {
                    if (!fonts.contains(o.font)) fonts[o.font] = pdf_font(o.font);
                    p.save();
                    p.setFont(fonts[o.font]);
                    p.setPen(QColor::fromRgbF(o.gray, o.gray, o.gray));
                    p.translate(o.x, o.y);
                    p.scale(o.size / REF, o.size / REF);
                    p.drawText(QPointF(0, 0), o.s);
                    p.restore();
                } else if (o.kind == PdfOp::Line) {
                    QPen pen(Qt::black, o.lw);
                    pen.setCapStyle(Qt::FlatCap);
                    p.setPen(pen);
                    p.drawLine(QPointF(o.x, o.y), QPointF(o.w, o.h));
                } else {
                    QRectF r(o.x, o.y, o.w, o.h);
                    if (o.fill >= 0) p.fillRect(r, QColor::fromRgbF(o.fill, o.fill, o.fill));
                    QPen pen(Qt::black, o.lw);
                    pen.setJoinStyle(Qt::MiterJoin);
                    p.setPen(pen);
                    p.setBrush(Qt::NoBrush);
                    p.drawRect(r);
                }
            }
        }
        p.end();
    }
    QFile::remove(path);
    if (!QFile::rename(tmp, path)) {
        if (error) *error = "could not write " + path + " (is it open in another program?)";
        QFile::remove(tmp);
        return false;
    }
    return true;
}

void FormPDF::ensure(double h) {
    if (y + h > H - BOTTOM) {
        new_page();
        y = TOP;
    }
}

void FormPDF::fit(double x, double yy, QString s, double maxw, double size, int font, QChar align, double gray) {
    while (size > 6 && text_width(s, size, font) > maxw) size -= 0.5;
    while (!s.isEmpty() && text_width(s, size, font) > maxw) s.chop(1);
    if (align == 'c') x += (maxw - text_width(s, size, font)) / 2;
    text(x, yy, s, size, font, gray);
}

QStringList FormPDF::wrap(const QString &text, double maxw, double size, int font) {
    QStringList lines;
    QStringList paras = splitlines(text);
    if (paras.isEmpty()) paras << "";
    for (const auto &para : paras) {
        QString line;
        for (const auto &word : split(para)) {
            QString trial = (line + " " + word).trimmed();
            if (!line.isEmpty() && text_width(trial, size, font) > maxw) {
                lines << line;
                line = word;
            } else {
                line = trial;
            }
        }
        lines << line;
    }
    return lines;
}

void FormPDF::title(const QString &line1, const QString &line2) {
    ensure(56);
    double cx = LEFT + WIDTH / 2;
    struct T { QString s; double size, dy; };
    for (const T &t : {T{line1, 12, 12}, T{line2, 20, 36}}) text(cx - text_width(t.s, t.size, 2) / 2, y + t.dy, t.s, t.size, 2);
    y += 48;
}

void FormPDF::cell_row(const QList<Cell> &cells, double min_h) {
    double h = min_h;
    for (const auto &c : cells) h = std::max(h, 16.0 + 13 * c.lines.size());
    ensure(h);
    double x = LEFT;
    for (const auto &c : cells) {
        rect(x, y, c.w, h);
        fit(x + 3, y + 8, c.label, c.w - 5, 6.5, 1, 'l', 0.35);
        for (int i = 0; i < c.lines.size(); ++i) fit(x + 4, y + 24 + 13 * i, c.lines[i], c.w - 8);
        x += c.w;
    }
    y += h;
}

void FormPDF::strip(const QString &t, double h) {
    ensure(h + 22);
    rect(LEFT, y, WIDTH, h, 0.88);
    text(LEFT + 4, y + 10, t, 8, 2);
    y += h;
}

void FormPDF::word_grid(const QStringList &words, int min_rows) {
    int cols = 5;
    double rh = 22, cw = WIDTH / cols;
    int rows = std::max<int>(min_rows, (words.size() + cols - 1) / cols);
    for (int r = 0; r < rows; ++r) {
        ensure(rh);
        for (int c = 0; c < cols; ++c) {
            double x = LEFT + c * cw;
            rect(x, y, cw, rh);
            int i = r * cols + c;
            if (i < words.size()) fit(x + 3, y + 15, words[i], cw - 6, 10.5, 2, 'c');
        }
        y += rh;
    }
}

FormPDF build_radiogram_pdf(const Rec &r0) {
    Rec rec = emails_atsign(r0);
    FormPDF pdf;
    pdf.footer = APP_TITLE;
    const double L = FormPDF::LEFT, W = FormPDF::WIDTH, R = L + W;
    const double pad = 8, x0 = L + pad, x1 = R - pad;
    double top = pdf.y;

    QString s = QString::fromUtf8("ARRL — the national association for Amateur Radio");
    pdf.text(L + (W - text_width(s, 13, 2)) / 2, top + 22, s, 13, 2);
    s = "R A D I O G R A M";
    pdf.text(L + (W - text_width(s, 34, 2)) / 2, top + 58, s, 34, 2);
    double y = top + 70;
    pdf.line(L, y, R, y, 1.2);

    HxPairs hxp = hx_pairs(rec.value("hx_code"), rec.value("hx_value"));
    QStringList hx;
    for (const auto &p : hxp) hx << hx_group(p.first, p.second);
    if (hx.isEmpty()) hx << "";
    auto m = match("ARL\\s*(.*)$", rec.value("check_text"));
    QStringList check_lines = (m.hasMatch() && !m.captured(1).trimmed().isEmpty())
                                  ? QStringList{"ARL", m.captured(1).trimmed()}
                                  : QStringList{rec.value("check_text")};
    struct C { QString label; QStringList values; double w; };
    QList<C> cells = {{"NUMBER", {rec.value("number")}, 50}, {"PRECEDENCE", {rec.value("precedence")}, 66},
                      {"HX", hx, 56}, {"STATION OF ORIGIN", {rec.value("station_origin")}, 86},
                      {"CHECK", check_lines, 34}, {"PLACE OF ORIGIN", {rec.value("place_origin")}, 139},
                      {"TIME FILED", {rec.value("time_filed")}, 45}, {"DATE", {""}, 0}};
    double used = 0;
    for (const auto &c : cells) used += c.w;
    cells.last() = {"DATE", {rec.value("date_filed")}, (x1 - x0) - used};
    int maxv = 0;
    for (const auto &c : cells) maxv = std::max<int>(maxv, c.values.size());
    double rh = 30 + 12 * (maxv - 1);
    double x = x0;
    for (int i = 0; i < cells.size(); ++i) {
        const C &c = cells[i];
        if (i) pdf.line(x, y, x, y + rh);
        pdf.fit(x + 3, y + 9, c.label, c.w - 5, 6.5, 1, 'l', 0.3);
        double size = (c.label == "HX" && c.values.size() > 1) ? 9 : 10.5;
        for (int k = 0; k < c.values.size(); ++k) pdf.fit(x + 3, y + 24 + 12 * k, c.values[k], c.w - 6, size, 2);
        x += c.w;
    }
    y += rh;
    pdf.line(x0, y, x1, y, 0.75);

    double box_x = x0 + 50 + 66 + 56 + 86;
    double box_w = x1 - box_x;
    double lw = box_x - x0 - 10;
    QStringList to_lines;
    for (const char *k : {"to_name", "to_street", "to_city"}) if (!rec.value(k).isEmpty()) to_lines << rec.value(k);
    double ty = y + 10;
    pdf.text(x0, ty, "TO", 7.5, 1, 0.3);
    ty += 4;
    for (const auto &line : to_lines) {
        ty += 13;
        pdf.fit(x0 + 4, ty, line, lw - 4);
    }
    ty = std::max(ty + 18, y + 64);
    // the values start after the longest title, whatever the PDF font
    double vx = std::max(66.0, text_width("PHONE NUMBER", 7.5, 1) + 6);
    pdf.text(x0, ty, "PHONE NUMBER", 7.5, 1, 0.3);
    pdf.fit(x0 + vx, ty, rec.value("to_phone"), lw - vx);
    ty += 15;
    pdf.text(x0, ty, "E-MAIL", 7.5, 1, 0.3);
    pdf.fit(x0 + vx, ty, rec.value("to_email"), lw - vx);
    QStringList hand = !rec.value("handling").isEmpty() ? FormPDF::wrap(rec.value("handling"), lw - 70, 8.5, 1) : QStringList();
    for (int i = 0; i < hand.size(); ++i) {
        ty += 12;
        if (i == 0) pdf.text(x0, ty, "OP NOTE", 7.5, 1, 0.3);
        pdf.fit(x0 + 66, ty, hand[i], lw - 66, 8.5, 1);
    }

    double by = y + 4, bh = 108;
    pdf.rect(box_x, by, box_w, bh, -1, 0.9);
    s = "THIS RADIO MESSAGE WAS RECEIVED AT";
    pdf.text(box_x + (box_w - text_width(s, 7.5, 1)) / 2, by + 11, s, 7.5, 1, 0.2);
    auto blank = [&](const QString &label, const QString &value, double xa, double xb, double yy) {
        pdf.text(xa, yy, label, 7.5, 1, 0.2);
        double xs = xa + text_width(label, 7.5, 1) + 3;
        pdf.line(xs, yy + 2, xb, yy + 2, 0.5);
        pdf.fit(xs + 2, yy, value, xb - xs - 4, 9.5, 2);
    };
    double bx0 = box_x + 5, bx1 = box_x + box_w - 5;
    double mid = box_x + box_w * 0.62;
    blank("AMATEUR STATION", rec.value("rx_station"), bx0, mid - 4, by + 28);
    blank("PHONE", rec.value("rx_phone"), mid, bx1, by + 28);
    blank("NAME", rec.value("rx_name"), bx0, bx1, by + 45);
    blank("E-MAIL", rec.value("rx_email"), bx0, bx1, by + 62);
    blank("STREET", rec.value("rx_street"), bx0, bx1, by + 79);
    blank("CITY, STATE, ZIP", rec.value("rx_city"), bx0, bx1, by + 96);
    y = std::max(ty + 8, by + bh + 8);

    QStringList words = split(rec.value("body"));
    int rows = std::max<int>(5, (words.size() + 4) / 5);
    double gap = 12;
    double cw = ((x1 - x0) - 4 * gap) / 5;
    for (int r = 0; r < rows; ++r) {
        if (y + 22 > SimplePDF::H - FormPDF::BOTTOM - 60) {
            pdf.new_page();
            y = FormPDF::TOP;
        }
        y += 20;
        for (int c = 0; c < 5; ++c) {
            double xs = x0 + c * (cw + gap);
            pdf.line(xs, y + 3, xs + cw, y + 3, 0.6);
            int i = r * 5 + c;
            if (i < words.size()) pdf.fit(xs, y, words[i], cw, 10.5, 2, 'c');
        }
    }
    y += 10;

    QString plain = !words.isEmpty() ? plain_english(rec.value("body")) : QString();
    if (!plain.isEmpty()) {
        QStringList lines = FormPDF::wrap(plain, x1 - x0 - 84, 9.5, 1);
        if (y + 14 + 12 * lines.size() > SimplePDF::H - FormPDF::BOTTOM - 60) {
            pdf.new_page();
            y = FormPDF::TOP;
        }
        y += 6;
        for (int k = 0; k < lines.size(); ++k) {
            y += 12;
            if (k == 0) pdf.text(x0, y, "PLAIN ENGLISH", 7.5, 1, 0.3);
            pdf.text(x0 + 80, y, lines[k], 9.5, 1);
        }
        y += 4;
    }

    QStringList sig;
    for (const auto &line : splitlines(rec.value("signature"))) if (!line.trimmed().isEmpty()) sig << line;
    if (sig.isEmpty()) sig << "";
    for (int i = 0; i < sig.size(); ++i) {
        y += 16;
        if (i == 0) pdf.text(x0, y, "SIGNATURE", 7.5, 1, 0.3);
        pdf.line(x0 + 50, y + 3, x1, y + 3, 0.5);
        pdf.fit(x0 + 54, y, sig[i], x1 - x0 - 58);
    }
    if (!rec.value("sig_op_note").isEmpty()) {
        y += 14;
        pdf.text(x0, y, "OP NOTE", 7.5, 1, 0.3);
        pdf.fit(x0 + 54, y, rec.value("sig_op_note"), x1 - x0 - 58, 9.5, 1);
    }
    y += 12;

    double half = x0 + (x1 - x0) / 2;
    QStringList hx_lines;
    for (const auto &p : hxp) hx_lines += FormPDF::wrap(hx_meaning(p.first, p.second), x1 - half - 6, 8.5, 1);
    double hx_h = !hx_lines.isEmpty() ? (14 + 11 * hx_lines.size()) : 0;
    double strip_h = std::max(84.0, 37 + hx_h + 12);
    if (y + strip_h + 8 > SimplePDF::H - FormPDF::BOTTOM) {
        pdf.new_page();
        y = FormPDF::TOP;
    }
    pdf.line(x0, y, x1, y, 0.9);
    pdf.line(half, y, half, y + strip_h, 0.6);
    struct S { double xa, xb; QString label, who, net, dt; };
    for (const S &st : {S{x0, half - 6, "REC'D", rec.value("rcvd_from"), rec.value("rcvd_net"), rec.value("rcvd_dt")},
                        S{half + 6, x1, "SENT", rec.value("sent_to"), rec.value("sent_net"), rec.value("sent_dt")}}) {
        double width = st.xb - st.xa;
        pdf.text(st.xa + 38, y + 9, st.label == "REC'D" ? "FROM" : "TO", 7, 1, 0.3);
        pdf.text(st.xa + width * 0.42, y + 9, "NET", 7, 1, 0.3);
        pdf.text(st.xa + width * 0.62, y + 9, "DATE / TIME", 7, 1, 0.3);
        pdf.text(st.xa, y + 22, st.label, 8.5, 2);
        pdf.fit(st.xa + 38, y + 22, st.who, width * 0.42 - 40);
        pdf.fit(st.xa + width * 0.42, y + 22, st.net, width * 0.19);
        pdf.fit(st.xa + width * 0.62, y + 22, st.dt, width * 0.38);
        pdf.line(st.xa, y + 26, st.xb, y + 26, 0.5);
    }
    QString note = "This message was handled free of charge by a licensed Amateur Radio operator, whose station is "
                   "shown in the box above. No payment may be accepted by an Amateur Radio operator. A reply may be "
                   "sent through the Amateur Radio operator who delivered this message to you. More about Amateur "
                   "Radio: www.arrl.org.";
    QStringList nl = FormPDF::wrap(note, half - x0 - 8, 7, 1);
    for (int i = 0; i < nl.size(); ++i) pdf.text(x0, y + 37 + 9 * i, nl[i], 7, 1);
    double hy = y + 37;
    if (!hx_lines.isEmpty()) {
        pdf.text(half + 6, hy, hxp.size() > 1 ? "HX HANDLING INSTRUCTIONS" : "HX HANDLING INSTRUCTION", 7, 1, 0.3);
        for (const auto &line : hx_lines) {
            hy += 11;
            pdf.fit(half + 6, hy, line, x1 - half - 6, 8.5, 1);
        }
        hy += 14;
    }
    pdf.text(half + 6, hy, "Prepared with " + APP_TITLE, 7, 1, 0.45);
    y += strip_h;

    QStringList orig = record_rows(rec, "orig"), dlvd = record_rows(rec, "dlvd");
    if (!orig.isEmpty() || !dlvd.isEmpty()) {
        double rec_h = 16 + 11 * std::max(orig.size(), dlvd.size());
        if (y + rec_h + 8 > SimplePDF::H - FormPDF::BOTTOM) {
            pdf.new_page();
            y = FormPDF::TOP;
        }
        pdf.line(x0, y, x1, y, 0.9);
        pdf.line(half, y, half, y + rec_h, 0.6);
        struct Rr { double xa, xb; QString title; QStringList rows; };
        for (const Rr &rr : {Rr{x0, half - 6, "ORIG - FROM - DATE/TIME", orig}, Rr{half + 6, x1, "DLVD - TO - DATE/TIME", dlvd}}) {
            pdf.text(rr.xa, y + 10, rr.title, 7, 1, 0.3);
            for (int k = 0; k < rr.rows.size(); ++k) pdf.fit(rr.xa, y + 22 + 11 * k, rr.rows[k], rr.xb - rr.xa, 9, 1);
        }
        y += rec_h;
    }
    if (pdf.pages.size() == 1) pdf.rect(L, top, W, y + 6 - top, -1, 1.2);
    pdf.y = y + 6;
    pdf.footer = "";
    return pdf;
}

FormPDF build_ics213_pdf(const Rec &rec) {
    FormPDF pdf;
    pdf.footer = APP_TITLE;
    pdf.title("GENERAL MESSAGE", "ICS 213");
    auto person = [](const QString &name, const QString &position) {
        QStringList l = {name};
        if (!position.isEmpty()) l << "POSITION: " + position;
        return l;
    };
    pdf.cell_row({{80, "NUMBER", {rec.value("number")}}, {90, "PRECEDENCE", {rec.value("precedence")}},
                  {70, "CHECK", {rec.value("msg_check")}}, {300, "1  INCIDENT NAME (OPTIONAL)", {rec.value("incident_name")}}});
    pdf.cell_row({{270, "2  TO (NAME AND POSITION)", person(rec.value("to_name"), rec.value("to_position"))},
                  {270, "3  FROM (NAME AND POSITION)", person(rec.value("from_name"), rec.value("from_position"))}}, 46);
    pdf.cell_row({{360, "4  SUBJECT", {rec.value("subject")}}, {90, "5  DATE", {rec.value("date_filed")}},
                  {90, "6  TIME", {rec.value("time_filed")}}});
    pdf.strip("7  MESSAGE");
    pdf.word_grid(split(rec.value("message")));
    pdf.cell_row({{170, "8  APPROVED BY - NAME", {rec.value("approved_name")}}, {150, "SIGNATURE", {rec.value("approved_sig")}},
                  {150, "POSITION / TITLE", {rec.value("approved_position")}},
                  {70, "MSG SENT", {!rec.value("msg_sent").isEmpty() ? "YES" : ""}}});
    pdf.strip("9  REPLY" + (!rec.value("reply_check").isEmpty() ? "        CHECK: " + rec.value("reply_check") : QString()));
    pdf.word_grid(split(rec.value("reply")));
    pdf.cell_row({{150, "10  REPLIED BY - NAME", {rec.value("replied_name")}},
                  {140, "POSITION / TITLE", {rec.value("replied_position")}},
                  {140, "SIGNATURE", {rec.value("replied_sig")}}, {110, "DATE / TIME", {rec.value("replied_dt")}}});
    return pdf;
}

FormPDF build_ics309_pdf(const Ics309Info &info, const QList<LogEntry> &entries) {
    FormPDF pdf;
    pdf.footer = APP_TITLE;
    pdf.title("COMMUNICATIONS LOG", "ICS 309");
    double W = FormPDF::WIDTH;
    pdf.cell_row({{W * 0.4, "1. INCIDENT NAME", {info.incident}},
                  {W * 0.6, "2. OPERATIONAL PERIOD (DATE/TIME)", {"FROM " + info.from + "   TO " + info.to}}});
    pdf.cell_row({{W * 0.5, "3. RADIO NET NAME OR POSITION/TACTICAL CALL", {info.net}},
                  {W * 0.5, "4. RADIO OPERATOR (NAME, CALL SIGN)", {info.operator_}}});
    pdf.strip("5. COMMUNICATIONS LOG");
    QList<QPair<double, QString>> cols = {{84, "DATE/TIME"}, {70, "FROM: CALL SIGN / ID"}, {40, "MSG #"},
                                          {70, "TO: CALL SIGN / ID"}, {40, "MSG #"}, {W - 304, "MESSAGE"}};
    auto header = [&]() {
        pdf.ensure(18);
        double x = FormPDF::LEFT;
        for (const auto &c : cols) {
            pdf.rect(x, pdf.y, c.first, 16, 0.94);
            pdf.fit(x + 2, pdf.y + 11, c.second, c.first - 4, 6.5, 2);
            x += c.first;
        }
        pdf.y += 16;
    };
    header();
    QList<LogEntry> list = entries;
    if (list.isEmpty()) list << LogEntry{QDateTime(), "", "", "", "", "", "(no messages in this period)"};
    for (const auto &e : list) {
        QStringList msg = FormPDF::wrap(e.message, cols.last().first - 6, 8.5, 1);
        double h = std::max(16.0, 6 + 11.0 * msg.size());
        if (pdf.y + h > SimplePDF::H - FormPDF::BOTTOM) {
            pdf.new_page();
            pdf.y = FormPDF::TOP;
            header();
        }
        double x = FormPDF::LEFT;
        QStringList values = {e.time, e.from, e.from_nr, e.to, e.to_nr};
        for (int i = 0; i < values.size(); ++i) {
            pdf.rect(x, pdf.y, cols[i].first, h);
            pdf.fit(x + 2, pdf.y + 11, values[i], cols[i].first - 4, 8.5, 1);
            x += cols[i].first;
        }
        pdf.rect(x, pdf.y, cols.last().first, h);
        for (int i = 0; i < msg.size(); ++i) pdf.text(x + 3, pdf.y + 11 + 11 * i, msg[i], 8.5, 1);
        pdf.y += h;
    }
    pdf.y += 6;
    pdf.cell_row({{W * 0.6, "6. PREPARED BY (NAME, CALL SIGN)", {info.operator_}},
                  {W * 0.4, "DATE/TIME PREPARED", {info.prepared}}});
    return pdf;
}

QString format_ics213(const Rec &rec) {
    QStringList mwords = split(rec.value("message")), rwords = split(rec.value("reply"));
    int col = 8;
    for (const auto &w : mwords + rwords) col = std::max<int>(col, w.size());
    col += 2;
    int width = PREVIEW_WIDTH;
    auto fill = [&](const Units &u) { return wl_fill(u, width, "   ", true); };
    QStringList lines = {QString(width, '='), center("ICS 213 - GENERAL MESSAGE", width), QString(width, '='), "PREAMBLE"};
    lines += fill({{"NUMBER:", rec.value("number")}, {"PREC:", rec.value("precedence")}, {"CHECK:", rec.value("msg_check")},
                   {"DATE:", rec.value("date_filed")}, {"TIME:", rec.value("time_filed")}});
    lines += fill({{"INCIDENT NAME:", rec.value("incident_name")}});
    lines += fill({{"TO:", rec.value("to_name")}, {"POSITION:", rec.value("to_position")}});
    lines += fill({{"FROM:", rec.value("from_name")}, {"POSITION:", rec.value("from_position")}});
    lines += fill({{"SUBJECT:", rec.value("subject")}});
    lines << QString(width, '-');
    lines += word_grid_rows(mwords, "MESSAGE:", col, width);
    lines += fill({{"APPROVED BY (NAME):", rec.value("approved_name")}, {"SIGNATURE:", rec.value("approved_sig")},
                   {"POSITION/TITLE:", rec.value("approved_position")}});
    if (!rec.value("msg_sent").isEmpty()) lines += fill({{"MSG SENT:", "YES"}});
    lines << QString(width, '-');
    lines += fill({{"REPLY CHECK:", rec.value("reply_check")}});
    lines += word_grid_rows(rwords, "REPLY:", col, width);
    lines += fill({{"REPLIED BY (NAME):", rec.value("replied_name")}, {"POSITION/TITLE:", rec.value("replied_position")},
                   {"SIGNATURE:", rec.value("replied_sig")}, {"DATE/TIME:", rec.value("replied_dt")}});
    lines << QString(width, '=');
    return fit_lines(lines, width).join('\n') + "\n";
}

bool open_file(const QString &path) { return QDesktopServices::openUrl(QUrl::fromLocalFile(path)); }

QPair<QString, bool> create_form_pdf(SimplePDF &pdf, const QString &db_path, QString name, QString *error) {
    name = safe_name(name);
    QString folder = QDir(QFileInfo(db_path).absolutePath()).filePath("PDFs");
    QDir().mkpath(folder);
    if (!QFileInfo(folder).isDir() || !QFileInfo(folder).isWritable()) folder = QDir::tempPath();
    QString path = QDir(folder).filePath(name);
    QString err;
    if (!pdf.save(path, &err)) {
        QFileInfo fi(path);
        path = QDir(fi.absolutePath()).filePath(fi.completeBaseName() + "_" + QTime::currentTime().toString("HHmmss") + "." +
                                                fi.suffix());
        if (!pdf.save(path, &err)) {
            if (error) *error = err;
            return {QString(), false};
        }
    }
    path = QDir::toNativeSeparators(path);
    return {path, open_file(path)};
}
