// PDF output: forms laid out in points and written with Qt's PDF writer, which embeds the
// chosen font. Port of SimplePDF / FormPDF.
#pragma once
#include "core.h"
#include <QByteArray>

QStringList font_choices();                       // the one font list of View > Fonts
QString known_font(const QString &name, const QString &fallback);
QString default_pdf_family();
void set_pdf_family(const QString &family);
QString pdf_family();
double text_width(const QString &s, double size, int font = 1);

struct PdfOp {
    enum Kind { Text, Line, Rect } kind = Text;
    double x = 0, y = 0, w = 0, h = 0, size = 10, gray = 0, lw = 0.75, fill = -1;
    int font = 1;
    QString s;
};

class SimplePDF {
public:
    static constexpr double W = 612, H = 792;   // US Letter
    QList<QList<PdfOp>> pages;
    QString footer;
    int cur = 0;
    SimplePDF();
    virtual ~SimplePDF() = default;
    void new_page();
    void text(double x, double y, const QString &s, double size = 10, int font = 1, double gray = 0.0);
    void line(double x1, double y1, double x2, double y2, double lw = 0.75);
    void rect(double x, double y, double w, double h, double fill = -1, double lw = 0.75);
    bool save(const QString &path, QString *error = nullptr);
protected:
    QList<PdfOp> &ops() { return pages[cur]; }
};

class FormPDF : public SimplePDF {
public:
    static constexpr double LEFT = 36, WIDTH = 540, TOP = 40, BOTTOM = 46;
    double y = TOP;
    void ensure(double h);
    void fit(double x, double y, QString s, double maxw, double size = 10.5, int font = 2, QChar align = 'l',
             double gray = 0.0);
    static QStringList wrap(const QString &text, double maxw, double size = 10.5, int font = 2);
    void title(const QString &line1, const QString &line2);
    struct Cell { double w; QString label; QStringList lines; };
    void cell_row(const QList<Cell> &cells, double min_h = 32);
    void strip(const QString &text, double h = 14);
    void word_grid(const QStringList &words, int min_rows = 5);
};

FormPDF build_radiogram_pdf(const Rec &rec);
FormPDF build_ics213_pdf(const Rec &rec);
FormPDF build_ics309_pdf(const Ics309Info &info, const QList<LogEntry> &entries);
QString format_ics213(const Rec &rec);

bool open_file(const QString &path);
// Save pdf in a PDFs folder next to the data file (or the temporary folder) and open it.
// Returns the path ("" and error filled when it could not be made) and whether it opened.
QPair<QString, bool> create_form_pdf(SimplePDF &pdf, const QString &db_path, QString name, QString *error);
