#include "db.h"
#include "sqlite3.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QVariant>
#include <optional>

using namespace py;

quint32 Database::crc32(const QByteArray &data) {
    static quint32 table[256];
    static bool init = false;
    if (!init) {
        for (quint32 i = 0; i < 256; ++i) {
            quint32 c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            table[i] = c;
        }
        init = true;
    }
    quint32 crc = 0xFFFFFFFFu;
    for (char ch : data) crc = table[(crc ^ quint8(ch)) & 0xFF] ^ (crc >> 8);
    return crc ^ 0xFFFFFFFFu;
}

QStringList Database::norm(const Rec &rec, const QStringList &columns) {
    QStringList out;
    for (const auto &c : columns) {
        if (NOT_IN_KEY.contains(c)) continue;
        QString v = squash(rec.value(c).toUpper());
        if (KEY_IF_FILLED.contains(c)) {
            if (!v.isEmpty()) out << c + "=" + v;
        } else {
            out << v;
        }
    }
    return out;
}

qint64 Database::crc(const Rec &rec, const QStringList &columns, int salt) {
    QString text = norm(rec, columns).join(QChar(0x1f));
    if (salt) text += QChar(0x1e) + QString::number(salt);
    return qint64(crc32(text.toUtf8()));
}

static QString errmsg(sqlite3 *c) { return QString::fromUtf8(sqlite3_errmsg(c)); }

Database::Database(const QString &p) : path(p) {
    if (sqlite3_open_v2(QFileInfo(p).absoluteFilePath().toUtf8().constData(), &conn,
                        SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr) != SQLITE_OK) {
        QString m = conn ? errmsg(conn) : QString("cannot open");
        if (conn) sqlite3_close(conn);
        conn = nullptr;
        throw DbError(m.toStdString());
    }
    // a file that is not a database shows up on the first read
    bool fresh = query("SELECT name FROM sqlite_master WHERE type='table' AND name='radiograms'").isEmpty();
    make_table("radiograms", COLUMNS);
    if (fresh) {
        exec(QString("PRAGMA user_version = %1").arg(KEY_VERSION));
    } else {
        QSet<QString> have = table_columns("radiograms");
        int version = query("PRAGMA user_version").value(0).value("user_version").toInt();
        if (!have.contains("crc") || version < KEY_VERSION) rebuild_keys();
    }
    make_table("ics213", ICS_COLUMNS);
    exec("CREATE TABLE IF NOT EXISTS notes (id INTEGER PRIMARY KEY AUTOINCREMENT, "
         "title TEXT DEFAULT '', body TEXT DEFAULT '', created TEXT, updated TEXT)");
    if (!table_columns("notes").contains("locked")) exec("ALTER TABLE notes ADD COLUMN locked TEXT DEFAULT ''");
    exec("CREATE TABLE IF NOT EXISTS nts_nets (id INTEGER PRIMARY KEY AUTOINCREMENT, created TEXT, updated TEXT)");
    {
        QSet<QString> have = table_columns("nts_nets");
        for (const auto &c : NET_FIELDS)
            if (!have.contains(c)) exec("ALTER TABLE nts_nets ADD COLUMN " + c + " TEXT DEFAULT ''");
    }
    exec("CREATE TABLE IF NOT EXISTS net_log (id INTEGER PRIMARY KEY AUTOINCREMENT, net_id INTEGER, "
         "log_date TEXT DEFAULT '', log_time TEXT DEFAULT '', sent TEXT DEFAULT '', rcvd TEXT DEFAULT '', "
         "notes TEXT DEFAULT '', created TEXT)");
    exec("CREATE TABLE IF NOT EXISTS app_meta (key TEXT PRIMARY KEY, value TEXT DEFAULT '')");
    commit();
}

const QStringList Database::NET_FIELDS = {"region", "state", "name", "abbrev", "freq", "mode", "times", "zone",
                                          "days", "status", "contacted", "remarks", "source", "seed",
                                          "favorite", "link"};

QList<Rec> Database::net_log_list(std::optional<qint64> net_id) {
    if (net_id) return query("SELECT * FROM net_log WHERE net_id=? ORDER BY log_date DESC, log_time DESC, id DESC", {*net_id});
    return query("SELECT * FROM net_log ORDER BY log_date DESC, log_time DESC, id DESC");
}

qint64 Database::net_log_store(const Rec &rec, std::optional<qint64> id) {
    QVariantList args = {rec.value("net_id").toLongLong(), rec.value("log_date"), rec.value("log_time"),
                         rec.value("sent"), rec.value("rcvd"), rec.value("notes")};
    if (id) {
        args << *id;
        exec("UPDATE net_log SET net_id=?, log_date=?, log_time=?, sent=?, rcvd=?, notes=? WHERE id=?", args);
        commit();
        return *id;
    }
    args << now();
    exec("INSERT INTO net_log (net_id, log_date, log_time, sent, rcvd, notes, created) VALUES (?, ?, ?, ?, ?, ?, ?)", args);
    qint64 rid = last_rowid();
    commit();
    return rid;
}

void Database::net_log_delete(qint64 id) {
    exec("DELETE FROM net_log WHERE id=?", {id});
    commit();
}

QList<Rec> Database::net_list() { return query("SELECT * FROM nts_nets ORDER BY id"); }

qint64 Database::net_store(const Rec &rec, std::optional<qint64> id) {
    QString nw = now();
    QVariantList args;
    for (const auto &c : NET_FIELDS) args << rec.value(c);
    if (id) {
        QStringList sets;
        for (const auto &c : NET_FIELDS) sets << c + "=?";
        args << nw << *id;
        exec("UPDATE nts_nets SET " + sets.join(", ") + ", updated=? WHERE id=?", args);
        if (changes()) {
            commit();
            return *id;
        }
        args.removeLast();
        args.removeLast();
    }
    QStringList marks;
    for (int i = 0; i < NET_FIELDS.size() + 2; ++i) marks << "?";
    args << nw << nw;
    exec("INSERT INTO nts_nets (" + NET_FIELDS.join(", ") + ", created, updated) VALUES (" + marks.join(", ") + ")", args);
    qint64 rid = last_rowid();
    commit();
    return rid;
}

void Database::net_delete(qint64 id) {
    exec("DELETE FROM nts_nets WHERE id=?", {id});
    exec("DELETE FROM net_log WHERE net_id=?", {id});
    commit();
}

QString Database::meta(const QString &key) {
    auto rows = query("SELECT value FROM app_meta WHERE key=?", {key});
    return rows.isEmpty() ? QString() : rows[0].value("value");
}

void Database::set_meta(const QString &key, const QString &value) {
    exec("INSERT OR REPLACE INTO app_meta (key, value) VALUES (?, ?)", {key, value});
    commit();
}

Database::~Database() {
    if (conn) {
        commit();
        sqlite3_close(conn);
    }
}

// Python's sqlite3 module opens a transaction before INSERT / UPDATE / DELETE and keeps it
// until commit(); the same is done here so that a failure can be rolled back.
void Database::begin() {
    if (!in_tx) {
        sqlite3_exec(conn, "BEGIN", nullptr, nullptr, nullptr);
        in_tx = true;
    }
}
void Database::commit() {
    if (in_tx) {
        sqlite3_exec(conn, "COMMIT", nullptr, nullptr, nullptr);
        in_tx = false;
    }
}

static void bindAll(sqlite3_stmt *st, const QVariantList &args) {
    for (int i = 0; i < args.size(); ++i) {
        const QVariant &v = args[i];
        if (v.isNull()) sqlite3_bind_null(st, i + 1);
        else if (v.typeId() == QMetaType::LongLong || v.typeId() == QMetaType::Int)
            sqlite3_bind_int64(st, i + 1, v.toLongLong());
        else {
            QByteArray b = v.toString().toUtf8();
            sqlite3_bind_text(st, i + 1, b.constData(), b.size(), SQLITE_TRANSIENT);
        }
    }
}

void Database::exec(const QString &sql, const QVariantList &args) {
    QString up = sql.trimmed().toUpper();
    if (up.startsWith("INSERT") || up.startsWith("UPDATE") || up.startsWith("DELETE") || up.startsWith("REPLACE"))
        begin();
    else if (!up.startsWith("PRAGMA USER_VERSION =") && !up.startsWith("SELECT"))
        commit();   // DDL runs outside a transaction (as Python's sqlite3 does)
    sqlite3_stmt *st = nullptr;
    QByteArray s = sql.toUtf8();
    if (sqlite3_prepare_v2(conn, s.constData(), -1, &st, nullptr) != SQLITE_OK) throw DbError(errmsg(conn).toStdString());
    bindAll(st, args);
    int rc = sqlite3_step(st);
    while (rc == SQLITE_ROW) rc = sqlite3_step(st);
    sqlite3_finalize(st);
    if (rc != SQLITE_DONE) throw DbError(errmsg(conn).toStdString());
}

QList<Rec> Database::query(const QString &sql, const QVariantList &args) {
    QList<Rec> rows;
    sqlite3_stmt *st = nullptr;
    QByteArray s = sql.toUtf8();
    if (sqlite3_prepare_v2(conn, s.constData(), -1, &st, nullptr) != SQLITE_OK) throw DbError(errmsg(conn).toStdString());
    bindAll(st, args);
    int rc;
    while ((rc = sqlite3_step(st)) == SQLITE_ROW) {
        Rec r;
        int n = sqlite3_column_count(st);
        for (int i = 0; i < n; ++i) {
            QString name = QString::fromUtf8(sqlite3_column_name(st, i));
            const unsigned char *t = sqlite3_column_text(st, i);
            r[name] = t ? QString::fromUtf8(reinterpret_cast<const char *>(t), sqlite3_column_bytes(st, i)) : QString();
        }
        rows << r;
    }
    sqlite3_finalize(st);
    if (rc != SQLITE_DONE) throw DbError(errmsg(conn).toStdString());
    return rows;
}

qint64 Database::changes() { return sqlite3_changes(conn); }
qint64 Database::last_rowid() { return sqlite3_last_insert_rowid(conn); }

QSet<QString> Database::table_columns(const QString &table) {
    QSet<QString> s;
    for (const auto &r : query("PRAGMA table_info(" + table + ")")) s.insert(r.value("name"));
    return s;
}

void Database::make_table(const QString &name, const QStringList &columns) {
    QStringList cols;
    for (const auto &c : columns) cols << c + " TEXT DEFAULT ''";
    exec("CREATE TABLE IF NOT EXISTS " + name + " (crc INTEGER PRIMARY KEY, " + cols.join(", ") +
         ", created TEXT, updated TEXT)");
    QSet<QString> have = table_columns(name);
    for (const auto &c : columns)
        if (!have.contains(c)) exec("ALTER TABLE " + name + " ADD COLUMN " + c + " TEXT DEFAULT ''");
}

static void backup_conn(sqlite3 *src, const QString &dest) {
    sqlite3 *out = nullptr;
    if (sqlite3_open(QFileInfo(dest).absoluteFilePath().toUtf8().constData(), &out) != SQLITE_OK) {
        QString m = out ? errmsg(out) : QString("cannot open");
        if (out) sqlite3_close(out);
        throw DbError(m.toStdString());
    }
    sqlite3_backup *b = sqlite3_backup_init(out, "main", src, "main");
    if (!b) {
        QString m = errmsg(out);
        sqlite3_close(out);
        throw DbError(m.toStdString());
    }
    sqlite3_backup_step(b, -1);
    sqlite3_backup_finish(b);
    int rc = sqlite3_errcode(out);
    QString m = errmsg(out);
    sqlite3_close(out);
    if (rc != SQLITE_OK) throw DbError(m.toStdString());
}

void Database::rebuild_keys() {
    commit();
    QString bak = path + ".before_crc.bak";
    int n = 1;
    while (QFileInfo::exists(bak)) {
        ++n;
        bak = QString("%1.before_crc%2.bak").arg(path).arg(n);
    }
    backup_conn(conn, bak);
    QList<Rec> old_rows = query("SELECT * FROM radiograms ORDER BY updated, rowid");
    int merged = 0;
    QMap<qint64, Rec> stored;
    try {
        begin();
        sqlite3_exec(conn, "ALTER TABLE radiograms RENAME TO radiograms_old", nullptr, nullptr, nullptr);
        QStringList cols;
        for (const auto &c : COLUMNS) cols << c + " TEXT DEFAULT ''";
        sqlite3_exec(conn, ("CREATE TABLE IF NOT EXISTS radiograms (crc INTEGER PRIMARY KEY, " + cols.join(", ") +
                            ", created TEXT, updated TEXT)").toUtf8().constData(), nullptr, nullptr, nullptr);
        QStringList marks;
        for (int i = 0; i < COLUMNS.size() + 3; ++i) marks << "?";
        QString ins = "INSERT OR REPLACE INTO radiograms (crc, " + COLUMNS.join(", ") + ", created, updated) VALUES (" +
                      marks.join(", ") + ")";
        for (const Rec &r : old_rows) {
            Rec rec;
            for (const auto &c : COLUMNS) rec[c] = r.value(c);
            int salt = 0;
            qint64 key;
            while (true) {
                key = crc_of(rec, salt);
                if (!stored.contains(key) || same_content(stored.value(key), rec)) break;
                ++salt;
            }
            if (stored.contains(key)) ++merged;
            stored[key] = rec;
            QVariantList args = {key};
            for (const auto &c : COLUMNS) args << rec.value(c);
            args << r.value("created") << r.value("updated");
            sqlite3_stmt *st = nullptr;
            sqlite3_prepare_v2(conn, ins.toUtf8().constData(), -1, &st, nullptr);
            bindAll(st, args);
            int rc = sqlite3_step(st);
            sqlite3_finalize(st);
            if (rc != SQLITE_DONE) throw DbError(errmsg(conn).toStdString());
        }
        if (sqlite3_exec(conn, "DROP TABLE radiograms_old", nullptr, nullptr, nullptr) != SQLITE_OK)
            throw DbError(errmsg(conn).toStdString());
        commit();
        sqlite3_exec(conn, QString("PRAGMA user_version = %1").arg(KEY_VERSION).toUtf8().constData(), nullptr, nullptr,
                     nullptr);
    } catch (...) {
        sqlite3_exec(conn, "ROLLBACK", nullptr, nullptr, nullptr);
        in_tx = false;
        throw;
    }
    QString note = "This data file was updated for this version of the program (each radiogram is keyed by a "
                   "CRC-32 made from all of its text, including the new 'received at' fields). A copy of the old "
                   "file was saved as:\n" + bak;
    if (merged)
        note += QString("\n\n%1 radiogram(s) were identical to another one in every field; only the most recently "
                        "updated of each was kept.").arg(merged);
    migration_note = note;
}

static QStringList table_data_columns(const QString &table) {
    if (table == "notes") return {"title", "body", "locked"};
    return table == "ics213" ? ICS_COLUMNS : COLUMNS;
}

QString Database::first_date(const QString &table) {
    auto rows = query("SELECT MIN(substr(created, 1, 10)) AS d FROM " + table + " WHERE created != ''");
    return rows.isEmpty() ? QString() : rows[0].value("d");
}

int Database::export_table(const QString &table, const QString &dest, const QString &from, const QString &to,
                           const QList<qint64> *only) {
    commit();
    QStringList cols = table_data_columns(table);
    cols.prepend(table == "notes" ? "id" : "crc");
    cols << "created" << "updated";
    if (QFileInfo::exists(dest) && !QFile::remove(dest))
        throw DbError(("Could not replace " + QDir::toNativeSeparators(dest) + " (is it open in another program?)").toStdString());
    { Database out(dest); }   // a new, empty data file with every table
    exec("ATTACH DATABASE ? AS ex", {QFileInfo(dest).absoluteFilePath()});
    int n = 0;
    try {
        QString list = cols.join(", ");
        QString where;
        QVariantList args;
        if (only) {
            QStringList ids;
            for (qint64 k : *only) ids << QString::number(k);
            where = " WHERE " + QString(table == "notes" ? "id" : "crc") + " IN (" + (ids.isEmpty() ? "NULL" : ids.join(",")) + ")";
        } else if (!from.isEmpty() || !to.isEmpty()) {
            where = " WHERE substr(created, 1, 10) BETWEEN ? AND ?";
            args << (from.isEmpty() ? QString("0000-00-00") : from) << (to.isEmpty() ? QString("9999-99-99") : to);
        }
        exec("INSERT INTO ex." + table + " (" + list + ") SELECT " + list + " FROM main." + table + where, args);
        n = int(changes());
        commit();
    } catch (...) {
        sqlite3_exec(conn, "ROLLBACK", nullptr, nullptr, nullptr);
        in_tx = false;
        sqlite3_exec(conn, "DETACH DATABASE ex", nullptr, nullptr, nullptr);
        throw;
    }
    exec("DETACH DATABASE ex");
    return n;
}

Database::ImportResult Database::import_table(const QString &table, const QString &src) {
    if (QFileInfo(src).canonicalFilePath() == QFileInfo(path).canonicalFilePath())
        throw DbError("That is the data file now in use; choose another file.");
    commit();
    // read the other file on its own connection, read-only, so it is never changed
    sqlite3 *in = nullptr;
    if (sqlite3_open_v2(QFileInfo(src).absoluteFilePath().toUtf8().constData(), &in, SQLITE_OPEN_READONLY, nullptr) !=
        SQLITE_OK) {
        QString m = in ? errmsg(in) : QString("cannot open");
        if (in) sqlite3_close(in);
        throw DbError(m.toStdString());
    }
    QList<Rec> rows;
    QString err;
    sqlite3_stmt *st = nullptr;
    QByteArray sql = ("SELECT * FROM " + table).toUtf8();
    if (sqlite3_prepare_v2(in, sql.constData(), -1, &st, nullptr) != SQLITE_OK) {
        err = errmsg(in);
    } else {
        int rc;
        while ((rc = sqlite3_step(st)) == SQLITE_ROW) {
            Rec r;
            for (int i = 0; i < sqlite3_column_count(st); ++i) {
                const unsigned char *t = sqlite3_column_text(st, i);
                r[QString::fromUtf8(sqlite3_column_name(st, i))] =
                    t ? QString::fromUtf8(reinterpret_cast<const char *>(t), sqlite3_column_bytes(st, i)) : QString();
            }
            rows << r;
        }
        if (rc != SQLITE_DONE) err = errmsg(in);
        sqlite3_finalize(st);
    }
    sqlite3_close(in);
    if (!err.isEmpty()) {
        if (err.contains("no such table"))
            err = "This file has no " + QString(table == "notes" ? "notes" : table == "ics213" ? "ICS 213 messages" : "radiograms") + ".";
        else if (err.contains("not a database") || err.contains("file is not"))
            err = "This file is not an OpenRadioGram data file.";
        throw DbError(err.toStdString());
    }

    ImportResult res;
    QString nw = now();
    QStringList cols = table_data_columns(table);
    QMap<QString, QString> books;   // book numbers in the other file -> new ones here
    try {
        for (const Rec &r : rows) {
            QString created = r.value("created").isEmpty() ? nw : r.value("created");
            QString updated = r.value("updated").isEmpty() ? created : r.value("updated");
            if (table == "notes") {
                QString title = r.value("title"), body = r.value("body");
                if (!query("SELECT id FROM notes WHERE title=? AND body=?", {title, body}).isEmpty()) {
                    ++res.already;
                    continue;
                }
                exec("INSERT INTO notes (title, body, locked, created, updated) VALUES (?, ?, ?, ?, ?)",
                     {title, body, r.value("locked"), created, updated});
                ++res.added;
                continue;
            }
            Rec rec;
            for (const auto &c : cols) rec[c] = r.value(c);
            qint64 key = crc(rec, cols);
            if (!query("SELECT crc FROM " + table + " WHERE crc=?", {key}).isEmpty()) {
                ++res.already;   // the same message is here already
                continue;
            }
            if (table == "radiograms" && !rec.value("book_id").trimmed().isEmpty()) {
                QString b = rec.value("book_id").trimmed();
                if (!books.contains(b)) books[b] = new_book_id_after(books.values());
                rec["book_id"] = books[b];
            }
            QStringList marks;
            for (int i = 0; i < cols.size() + 3; ++i) marks << "?";
            QVariantList args = {key};
            for (const auto &c : cols) args << rec.value(c);
            args << created << updated;
            exec("INSERT INTO " + table + " (crc, " + cols.join(", ") + ", created, updated) VALUES (" +
                 marks.join(", ") + ")", args);
            ++res.added;
        }
        commit();
    } catch (...) {
        sqlite3_exec(conn, "ROLLBACK", nullptr, nullptr, nullptr);
        in_tx = false;
        throw;
    }
    return res;
}

void Database::backup_to(const QString &dest) {
    commit();
    backup_conn(conn, dest);
}

void Database::restore_from(const QString &src) {
    if (QFileInfo(src).canonicalFilePath() == QFileInfo(path).canonicalFilePath())
        throw DbError("That is the data file now in use; choose a backup.");
    commit();
    sqlite3 *in = nullptr;
    if (sqlite3_open_v2(QFileInfo(src).absoluteFilePath().toUtf8().constData(), &in, SQLITE_OPEN_READONLY, nullptr) !=
        SQLITE_OK) {
        QString m = in ? errmsg(in) : QString("cannot open");
        if (in) sqlite3_close(in);
        throw DbError(m.toStdString());
    }
    // copy every page of the backup over this file, on this file's own connection
    sqlite3_backup *b = sqlite3_backup_init(conn, "main", in, "main");
    if (!b) {
        QString m = errmsg(conn);
        sqlite3_close(in);
        throw DbError(m.toStdString());
    }
    int rc = sqlite3_backup_step(b, -1);
    sqlite3_backup_finish(b);
    sqlite3_close(in);
    if (rc != SQLITE_DONE) throw DbError(errmsg(conn).toStdString());
}

bool Database::count_records(const QString &file, Counts &out) {
    out = Counts();
    if (!QFileInfo(file).isFile()) return false;
    sqlite3 *in = nullptr;
    if (sqlite3_open_v2(QFileInfo(file).absoluteFilePath().toUtf8().constData(), &in, SQLITE_OPEN_READONLY, nullptr) !=
        SQLITE_OK) {
        if (in) sqlite3_close(in);
        return false;
    }
    auto count = [in](const char *table, bool &ok) {
        int n = 0;
        sqlite3_stmt *st = nullptr;
        QByteArray sql = QByteArray("SELECT COUNT(*) FROM ") + table;
        if (sqlite3_prepare_v2(in, sql.constData(), -1, &st, nullptr) == SQLITE_OK) {
            if (sqlite3_step(st) == SQLITE_ROW) n = sqlite3_column_int(st, 0);
            else ok = false;
        } else {
            ok = false;
        }
        sqlite3_finalize(st);
        return n;
    };
    bool has_rg = true, ignore = true;
    out.radiograms = count("radiograms", has_rg);
    out.ics213 = count("ics213", ignore);
    out.notes = count("notes", ignore);
    sqlite3_close(in);
    return has_rg;
}

QString Database::now() { return QDateTime::currentDateTime().toString("yyyy-MM-ddTHH:mm:ss"); }

qint64 Database::store_in(const QString &table, const QStringList &columns, const Rec &rec, std::optional<qint64> old_key) {
    qint64 key = crc(rec, columns);
    QString nw = now(), created = nw;
    if (old_key) {
        auto rows = query("SELECT created FROM " + table + " WHERE crc=?", {*old_key});
        if (!rows.isEmpty() && !rows[0].value("created").isEmpty()) created = rows[0].value("created");
        exec("DELETE FROM " + table + " WHERE crc=?", {*old_key});
    }
    QStringList marks;
    for (int i = 0; i < columns.size() + 3; ++i) marks << "?";
    QVariantList args = {key};
    for (const auto &c : columns) args << rec.value(c);
    args << created << nw;
    exec("INSERT OR REPLACE INTO " + table + " (crc, " + columns.join(", ") + ", created, updated) VALUES (" +
         marks.join(", ") + ")", args);
    commit();
    return key;
}

std::optional<Rec> Database::get_from(const QString &table, qint64 key) {
    auto rows = query("SELECT * FROM " + table + " WHERE crc=?", {key});
    if (rows.isEmpty()) return std::nullopt;
    return rows[0];
}

void Database::delete_from(const QString &table, qint64 key) {
    exec("DELETE FROM " + table + " WHERE crc=?", {key});
    commit();
}

QList<Rec> Database::list_from(const QString &table, const QString &term, const QStringList &fields) {
    QString where;
    QVariantList args;
    if (!term.isEmpty()) {
        QStringList parts;
        for (const auto &f : fields) { parts << f + " LIKE ? ESCAPE '\\'"; args << wildcard_like(term); }
        where = " WHERE " + parts.join(" OR ");
    }
    return query("SELECT * FROM " + table + where + " ORDER BY created DESC, crc DESC", args);
}

qint64 Database::store(const Rec &rec, std::optional<qint64> old_key) {
    // every date keeps its year: this year when none was given
    // (a record saved before years were kept: the year it was first saved in)
    Rec r = rec;
    QString created;
    if (old_key) {
        auto rows = query("SELECT created FROM radiograms WHERE crc=?", {*old_key});
        if (!rows.isEmpty()) created = rows[0].value("created");
    }
    auto year_for = [&](const QString &date) {
        QString y = guess_year(date, created);
        return y.isEmpty() ? QString::number(QDate::currentDate().year()) : y;
    };
    if (!r.value("date_filed").trimmed().isEmpty() && r.value("date_filed_year").isEmpty())
        r["date_filed_year"] = year_for(r.value("date_filed"));
    for (const auto &[dt, yk] : QList<QPair<QString, QString>>{{"rcvd_dt", "rcvd_year"}, {"sent_dt", "sent_year"}}) {
        QString date = split_log_date_time(r.value(dt)).first;
        if (r.value(yk).isEmpty() && !date.isEmpty()) r[yk] = year_for(date);
    }
    return store_in("radiograms", COLUMNS, r, old_key);
}
std::optional<Rec> Database::get(qint64 key) { return get_from("radiograms", key); }

void Database::set_locked(qint64 key, bool locked, const QString &table, const QString &key_col) {
    exec("UPDATE " + table + " SET locked = ? WHERE " + key_col + " = ?", {locked ? "X" : "", key});
    commit();
}

void Database::remove(qint64 key) { delete_from("radiograms", key); }

void Database::set_book(qint64 key, const QString &book_id) {
    exec("UPDATE radiograms SET book_id = ? WHERE crc = ?", {book_id, key});
    commit();
}

QList<Rec> Database::book_members(const QString &book_id) {
    return query("SELECT * FROM radiograms WHERE book_id = ?", {book_id});
}

QString Database::new_book_id() { return new_book_id_after({}); }

// a book number not used here and not in taken (numbers handed out but not yet stored)
QString Database::new_book_id_after(const QStringList &taken) {
    int mx = 0;
    for (const auto &t : taken) {
        auto m = BOOK_RE.match(t);
        if (m.hasMatch()) mx = std::max(mx, m.captured(1).toInt());
    }
    for (const auto &r : query("SELECT DISTINCT book_id FROM radiograms WHERE book_id != ''")) {
        auto m = BOOK_RE.match(r.value("book_id"));
        if (m.hasMatch()) mx = std::max(mx, m.captured(1).toInt());
    }
    return QString("B%1").arg(mx + 1);
}

QList<Rec> Database::list(const QString &term) {
    return list_from("radiograms", term,
                     {"number", "to_name", "body", "station_origin", "place_origin", "rcvd_from", "sent_to",
                      "date_filed", "date_filed_year"});
}

qint64 Database::ics_store(const Rec &rec, std::optional<qint64> old_key) { return store_in("ics213", ICS_COLUMNS, rec, old_key); }
std::optional<Rec> Database::ics_get(qint64 key) { return get_from("ics213", key); }
void Database::ics_delete(qint64 key) { delete_from("ics213", key); }
QList<Rec> Database::ics_list(const QString &term) {
    return list_from("ics213", term, {"number", "incident_name", "to_name", "from_name", "subject", "message", "reply"});
}

qint64 Database::note_store(const QString &title, const QString &body, std::optional<qint64> id) {
    QString nw = now();
    if (id) {
        exec("UPDATE notes SET title=?, body=?, updated=? WHERE id=?", {title, body, nw, *id});
        if (changes()) {
            commit();
            return *id;
        }
    }
    exec("INSERT INTO notes (title, body, created, updated) VALUES (?, ?, ?, ?)", {title, body, nw, nw});
    qint64 rid = last_rowid();
    commit();
    return rid;
}

void Database::note_delete(qint64 id) {
    exec("DELETE FROM notes WHERE id=?", {id});
    commit();
}

std::optional<Rec> Database::note_get(qint64 id) {
    auto rows = query("SELECT * FROM notes WHERE id=?", {id});
    if (rows.isEmpty()) return std::nullopt;
    return rows[0];
}

QList<Rec> Database::note_list(const QString &term) {
    QString where;
    QVariantList args;
    if (!term.isEmpty()) {
        where = " WHERE title LIKE ? ESCAPE '\\' OR body LIKE ? ESCAPE '\\'";
        args = {wildcard_like(term), wildcard_like(term)};
    }
    return query("SELECT * FROM notes" + where + " ORDER BY updated DESC, id DESC", args);
}
