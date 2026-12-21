// SQLite storage, the same data file (arrl_radiograms.db) as the Python program.
// Radiograms and ICS 213 messages are keyed by the CRC-32 of all of their text.
#pragma once
#include "core.h"
#include <optional>
#include <stdexcept>

struct sqlite3;

class DbError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

class Database {
public:
    static constexpr int KEY_VERSION = 4;
    QString path;
    QString migration_note;
    explicit Database(const QString &path);   // throws DbError
    ~Database();
    Database(const Database &) = delete;
    Database &operator=(const Database &) = delete;

    static quint32 crc32(const QByteArray &data);
    static QStringList norm(const Rec &rec, const QStringList &columns);
    static qint64 crc(const Rec &rec, const QStringList &columns, int salt = 0);
    static qint64 crc_of(const Rec &rec, int salt = 0) { return crc(rec, COLUMNS, salt); }
    static bool same_content(const Rec &a, const Rec &b) { return norm(a, COLUMNS) == norm(b, COLUMNS); }
    static qint64 ics_crc_of(const Rec &rec) { return crc(rec, ICS_COLUMNS); }
    static bool ics_same_content(const Rec &a, const Rec &b) { return norm(a, ICS_COLUMNS) == norm(b, ICS_COLUMNS); }

    void backup_to(const QString &dest);   // throws DbError
    // Restore: replace everything in this data file with the contents of a backup (any
    // OpenRadioGram .db). The backup is read only and never changed.
    void restore_from(const QString &src);   // throws DbError
    // How many radiograms, ICS 213 messages and notes a data file holds (read only).
    // A missing table counts 0. false if the file cannot be read as a data file.
    struct Counts { int radiograms = 0, ics213 = 0, notes = 0; };
    static bool count_records(const QString &file, Counts &out);

    // Import / Export of one kind of record: table is "radiograms", "ics213" or "notes".
    // Export writes a new data file holding only that table's records (the other tables are
    // there but empty, so the file also opens as a data file). Import reads the table from any
    // data file (an export, a backup, an older data file) and adds the records not here yet.
    struct ImportResult { int added = 0, already = 0; };
    // from / to: "yyyy-MM-dd" dates the records were made, both included; empty for all
    // only: export just these records (radiograms / ICS 213 by key)
    int export_table(const QString &table, const QString &dest, const QString &from = QString(),
                     const QString &to = QString(), const QList<qint64> *only = nullptr);   // throws DbError
    QString first_date(const QString &table);   // "yyyy-MM-dd" of the oldest record, or ""
    ImportResult import_table(const QString &table, const QString &src);    // throws DbError

    // radiograms
    qint64 store(const Rec &rec, std::optional<qint64> old_key = std::nullopt);
    std::optional<Rec> get(qint64 key);
    void set_locked(qint64 key, bool locked, const QString &table = "radiograms", const QString &key_col = "crc");
    void ics_set_locked(qint64 key, bool locked) { set_locked(key, locked, "ics213"); }
    void note_set_locked(qint64 id, bool locked) { set_locked(id, locked, "notes", "id"); }
    void remove(qint64 key);
    void set_book(qint64 key, const QString &book_id);
    QList<Rec> book_members(const QString &book_id);
    QString new_book_id();
    QString new_book_id_after(const QStringList &taken);
    QList<Rec> list(const QString &term = QString());
    // ICS 213
    qint64 ics_store(const Rec &rec, std::optional<qint64> old_key = std::nullopt);
    std::optional<Rec> ics_get(qint64 key);
    void ics_delete(qint64 key);
    QList<Rec> ics_list(const QString &term = QString());
    // notes
    qint64 note_store(const QString &title, const QString &body, std::optional<qint64> id = std::nullopt);
    void note_delete(qint64 id);
    std::optional<Rec> note_get(qint64 id);
    QList<Rec> note_list(const QString &term = QString());
    // NTS and other traffic nets (Nets tab). Table nts_nets, shared with the older Python program:
    // name, abbrev, freq, days, times (HHMM), contacted, remarks (notes), plus region, state,
    // mode, zone, source and seed (the number of a built-in net, so it is added only once).
    static const QStringList NET_FIELDS;
    QList<Rec> net_list();
    qint64 net_store(const Rec &rec, std::optional<qint64> id = std::nullopt);
    void net_delete(qint64 id);   // and its check-in log
    // Check-in log (table net_log): net_id, log_date (yyyy-MM-dd), log_time (HHMM UTC), sent, rcvd
    // (message counts), notes. Newest first; all nets when net_id is not given.
    QList<Rec> net_log_list(std::optional<qint64> net_id = std::nullopt);
    qint64 net_log_store(const Rec &rec, std::optional<qint64> id = std::nullopt);
    void net_log_delete(qint64 id);
    QString meta(const QString &key);
    void set_meta(const QString &key, const QString &value);

private:
    sqlite3 *conn = nullptr;
    void exec(const QString &sql, const QVariantList &args = {});
    QList<Rec> query(const QString &sql, const QVariantList &args = {});
    qint64 changes();
    qint64 last_rowid();
    void commit();
    void begin();
    QSet<QString> table_columns(const QString &table);
    void make_table(const QString &name, const QStringList &columns);
    void rebuild_keys();
    qint64 store_in(const QString &table, const QStringList &columns, const Rec &rec, std::optional<qint64> old_key);
    std::optional<Rec> get_from(const QString &table, qint64 key);
    void delete_from(const QString &table, qint64 key);
    QList<Rec> list_from(const QString &table, const QString &term, const QStringList &fields);
    static QString now();
    bool in_tx = false;
};
