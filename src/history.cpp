#include "history.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

namespace {

// Enough to scroll back through a session of sends, and no more: the file
// would otherwise grow without limit.
constexpr int kMaxEntries = 200;

QJsonObject toJson(const HistoryEntry &entry) {
    return {{QStringLiteral("id"), entry.id},
            {QStringLiteral("requestId"), entry.requestId},
            {QStringLiteral("method"), entry.method},
            {QStringLiteral("url"), entry.url},
            {QStringLiteral("status"), entry.status},
            {QStringLiteral("elapsedMs"), entry.elapsedMs},
            {QStringLiteral("sentAt"), entry.sentAt},
            {QStringLiteral("error"), entry.error}};
}

HistoryEntry fromJson(const QJsonObject &object) {
    HistoryEntry entry;
    entry.id = object.value(QStringLiteral("id")).toString();
    entry.requestId = object.value(QStringLiteral("requestId")).toString();
    entry.method = object.value(QStringLiteral("method")).toString();
    entry.url = object.value(QStringLiteral("url")).toString();
    entry.status = object.value(QStringLiteral("status")).toInt();
    entry.elapsedMs = object.value(QStringLiteral("elapsedMs")).toInt();
    entry.sentAt = object.value(QStringLiteral("sentAt")).toString();
    entry.error = object.value(QStringLiteral("error")).toString();
    return entry;
}

// true when the file is missing, empty, or a JSON array. false when it exists
// but cannot be read as one, so the caller can refuse to replace it.
bool readEntries(const QString &path, QVector<HistoryEntry> *entries) {
    if (!QFile::exists(path))
        return true;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    const QByteArray bytes = file.readAll();
    if (bytes.trimmed().isEmpty())
        return true;
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(bytes, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isArray())
        return false;
    for (const QJsonValue &value : document.array()) {
        if (value.isObject())
            entries->append(fromJson(value.toObject()));
    }
    return true;
}

} // namespace

QVector<HistoryEntry> readHistory(const QString &path) {
    QVector<HistoryEntry> entries;
    if (!readEntries(path, &entries))
        return {};
    return entries;
}

bool appendHistory(const QString &path, const HistoryEntry &entry) {
    QVector<HistoryEntry> entries;
    if (!readEntries(path, &entries))
        return false;
    entries.append(entry);
    if (entries.size() > kMaxEntries)
        entries.remove(0, entries.size() - kMaxEntries);

    // The history file may be the first thing written under its folder.
    if (!QDir().mkpath(QFileInfo(path).absolutePath()))
        return false;

    QJsonArray array;
    for (const HistoryEntry &item : entries)
        array.append(toJson(item));

    // Direct write is off so a directory that cannot hold a temp file fails
    // the save instead of truncating the history and rewriting it in place.
    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    const QByteArray data = QJsonDocument(array).toJson(QJsonDocument::Indented);
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit())
        return false;
    // Private to the user: it can hold tokens in URLs and session cookies.
    QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    return true;
}
