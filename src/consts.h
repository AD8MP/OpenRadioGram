// Access to the program's fixed tables (help text, ARL texts, HX codes, states ...).
// They are taken word for word from the Python program and built into the .exe as JSON.
#pragma once
#include <QJsonValue>
#include <QJsonArray>
#include <QJsonObject>
#include <QStringList>
#include <QList>
#include <QPair>
#include <QMap>
#include <QSet>

namespace consts {
QJsonValue get(const char *name);
QString str(const char *name);
int integer(const char *name);
QStringList strList(const char *name);
QSet<QString> strSet(const char *name);
// a Python dict str -> str, in its original order
QList<QPair<QString, QString>> strPairs(const char *name);
QMap<QString, QString> strMap(const char *name);
// a Python dict: list of [key, value] (values left as JSON)
QList<QPair<QJsonValue, QJsonValue>> dictItems(const char *name);
QList<QPair<QJsonValue, QJsonValue>> dictItems(const QJsonValue &v);
QStringList toStrList(const QJsonValue &v);
} // namespace consts
