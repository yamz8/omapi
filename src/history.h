#pragma once

#include <QString>
#include <QVector>

// One sent request. The file is a JSON array of these objects, oldest first,
// with the fields id, requestId, method, url, status, elapsedMs, sentAt, and
// error. It never grows past 200 entries.
struct HistoryEntry {
    QString id;
    QString requestId;
    QString method;
    QString url;
    int status = 0;
    int elapsedMs = 0;
    QString sentAt;
    QString error;
};

// Append one entry, creating the file if it does not exist yet. Returns false
// when the file cannot be read or written. A file that is not a JSON array is
// left untouched, the same way a corrupt collection is not overwritten.
bool appendHistory(const QString &path, const HistoryEntry &entry);

// The entries in the file, oldest first. A missing file is an empty list: the
// first run has no history yet, and that is not a failure.
QVector<HistoryEntry> readHistory(const QString &path);
