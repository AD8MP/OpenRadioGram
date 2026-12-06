#include "consts.h"
#include <QJsonDocument>
#include <QHash>

extern const unsigned char ORG_CONSTS_JSON[];
extern const unsigned int ORG_CONSTS_JSON_LEN;

namespace consts {

static const QJsonObject &root() {
    static QJsonObject obj = QJsonDocument::fromJson(
        QByteArray(reinterpret_cast<const char *>(ORG_CONSTS_JSON), int(ORG_CONSTS_JSON_LEN))).object();
    return obj;
}

QJsonValue get(const char *name) { return root().value(QLatin1String(name)); }
QString str(const char *name) { return get(name).toString(); }
int integer(const char *name) { return get(name).toInt(); }

QStringList toStrList(const QJsonValue &v) {
    QStringList out;
    for (const auto &x : v.toArray()) out << x.toString();
    return out;
}
QStringList strList(const char *name) { return toStrList(get(name)); }
QSet<QString> strSet(const char *name) {
    QSet<QString> s;
    for (const auto &x : strList(name)) s.insert(x);
    return s;
}
QList<QPair<QJsonValue, QJsonValue>> dictItems(const QJsonValue &v) {
    QList<QPair<QJsonValue, QJsonValue>> out;
    for (const auto &kv : v.toObject().value(QStringLiteral("__dict__")).toArray()) {
        auto a = kv.toArray();
        out.append({a.at(0), a.at(1)});
    }
    return out;
}
QList<QPair<QJsonValue, QJsonValue>> dictItems(const char *name) { return dictItems(get(name)); }
QList<QPair<QString, QString>> strPairs(const char *name) {
    QList<QPair<QString, QString>> out;
    for (const auto &kv : dictItems(name)) out.append({kv.first.toVariant().toString(), kv.second.toString()});
    return out;
}
QMap<QString, QString> strMap(const char *name) {
    QMap<QString, QString> m;
    for (const auto &kv : strPairs(name)) m.insert(kv.first, kv.second);
    return m;
}

} // namespace consts
