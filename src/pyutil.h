// Small helpers that give C++/Qt the string behaviour the original Python code relied on.
#pragma once
#include <QString>
#include <QStringList>
#include <QRegularExpression>
#include <QHash>
#include <QMap>
#include <QList>
#include <functional>

namespace py {

// A pattern is turned into a QRegularExpression once and kept, so code that runs often
// (every word of a message, every net in a list) does not rebuild the same pattern each time.
inline QRegularExpression cached_re(const QString &pattern, QRegularExpression::PatternOptions o = {}) {
    thread_local QHash<QString, QRegularExpression> cache[2];
    auto &c = cache[o == QRegularExpression::NoPatternOption ? 0 : 1];
    auto it = c.constFind(pattern);
    if (it != c.constEnd() && it->patternOptions() == o) return *it;
    if (c.size() > 400) c.clear();   // only fixed patterns are expected; keep it small anyway
    QRegularExpression re(pattern, o);
    c.insert(pattern, re);
    return re;
}

// str.split() with no argument: split on runs of whitespace, no empty parts
inline QStringList split(const QString &s) {
    static const QRegularExpression ws(QStringLiteral("\\s+"));
    return s.split(ws, Qt::SkipEmptyParts);
}
// " ".join(...)
inline QString join(const QStringList &l, const QString &sep = QStringLiteral(" ")) {
    return l.join(sep);
}
// " ".join(s.split())
inline QString squash(const QString &s) { return split(s).join(QLatin1Char(' ')); }

inline bool isdigit(const QString &s) {
    if (s.isEmpty()) return false;
    for (QChar c : s) if (!c.isDigit()) return false;
    return true;
}
inline bool isalpha(const QString &s) {
    if (s.isEmpty()) return false;
    for (QChar c : s) if (!c.isLetter()) return false;
    return true;
}
inline bool isalnumc(QChar c) { return c.isLetterOrNumber(); }
inline bool isspacec(QChar c) { return c.isSpace(); }
inline bool hasSpace(const QString &s) {
    for (QChar c : s) if (c.isSpace()) return true;
    return false;
}
// s[a:b] with Python slicing rules (negative indexes, clamping)
inline QString slice(const QString &s, qsizetype a, qsizetype b) {
    qsizetype n = s.size();
    if (a < 0) a += n;
    if (b < 0) b += n;
    a = qBound<qsizetype>(0, a, n);
    b = qBound<qsizetype>(0, b, n);
    if (b <= a) return QString();
    return s.mid(a, b - a);
}
inline QString sliceFrom(const QString &s, qsizetype a) { return slice(s, a, s.size()); }
inline QString lastChars(const QString &s, qsizetype n) { return s.size() <= n ? s : s.right(n); }
inline QStringList lslice(const QStringList &l, qsizetype a, qsizetype b) {
    qsizetype n = l.size();
    if (a < 0) a += n;
    if (b < 0) b += n;
    a = qBound<qsizetype>(0, a, n);
    b = qBound<qsizetype>(0, b, n);
    if (b <= a) return {};
    return l.mid(a, b - a);
}
inline QStringList lsliceFrom(const QStringList &l, qsizetype a) { return lslice(l, a, l.size()); }

// re.fullmatch
inline QRegularExpressionMatch fullmatch(const QString &pattern, const QString &s,
                                         QRegularExpression::PatternOptions o = {}) {
    return cached_re(QRegularExpression::anchoredPattern(pattern), o).match(s);
}
inline bool full(const QString &pattern, const QString &s) { return fullmatch(pattern, s).hasMatch(); }
// re.match (anchored at the start only)
inline QRegularExpressionMatch match(const QString &pattern, const QString &s) {
    return cached_re(QStringLiteral("\\A(?:") + pattern + QStringLiteral(")")).match(s);
}
// re.search
inline QRegularExpressionMatch search(const QString &pattern, const QString &s) {
    return cached_re(pattern).match(s);
}
inline QString sub(const QString &pattern, const QString &repl, QString s) {
    return s.replace(cached_re(pattern), repl);
}
// re.sub with a function
inline QString subf(const QString &pattern, const QString &s,
                    const std::function<QString(const QRegularExpressionMatch &)> &f) {
    QRegularExpression re = cached_re(pattern);
    QString out;
    qsizetype last = 0;
    auto it = re.globalMatch(s);
    while (it.hasNext()) {
        auto m = it.next();
        out += s.mid(last, m.capturedStart() - last);
        out += f(m);
        last = m.capturedEnd();
    }
    out += s.mid(last);
    return out;
}
inline QString rstrip(const QString &s) {
    qsizetype n = s.size();
    while (n > 0 && s.at(n - 1).isSpace()) --n;
    return s.left(n);
}
inline QString lstrip(const QString &s) {
    qsizetype i = 0;
    while (i < s.size() && s.at(i).isSpace()) ++i;
    return s.mid(i);
}
inline QString center(const QString &s, int width) {
    // Python str.center: extra padding goes on the right when odd... (CPython puts the
    // extra space on the left when the total padding is odd and width is odd)
    int n = s.size();
    if (width <= n) return s;
    int marg = width - n;
    int left = marg / 2 + (marg & width & 1);
    return QString(left, QLatin1Char(' ')) + s + QString(marg - left, QLatin1Char(' '));
}
inline QString ljust(const QString &s, int width) {
    return s.size() >= width ? s : s + QString(width - s.size(), QLatin1Char(' '));
}
inline QString rjust(const QString &s, int width) {
    return s.size() >= width ? s : QString(width - s.size(), QLatin1Char(' ')) + s;
}
inline QStringList splitlines(const QString &s) {
    QString t = s;
    t.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    t.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    QStringList l = t.split(QLatin1Char('\n'));
    if (!l.isEmpty() && l.last().isEmpty()) l.removeLast();
    return l;
}
// textwrap.wrap(text, width, subsequent_indent, break_long_words=True, break_on_hyphens=False)
QStringList wrap(const QString &text, int width, const QString &initial = QString(),
                 const QString &subsequent = QString());
// textwrap.fill
inline QString fill(const QString &text, int width) { return wrap(text, width).join(QLatin1Char('\n')); }

inline int toInt(const QString &s) { return s.toInt(); }

} // namespace py

using Rec = QMap<QString, QString>;
