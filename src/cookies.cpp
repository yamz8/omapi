#include "cookies.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkCookie>
#include <QSaveFile>

namespace {

// Cookie names and values are bytes, not text. Latin-1 keeps every byte, which
// UTF-8 would replace when the value is not valid text.
QString bytesToJson(const QByteArray &bytes) {
    return QString::fromLatin1(bytes);
}

QByteArray bytesFromJson(const QString &text) {
    return text.toLatin1();
}

QString sameSiteToString(QNetworkCookie::SameSite site) {
    switch (site) {
    case QNetworkCookie::SameSite::None:
        return QStringLiteral("None");
    case QNetworkCookie::SameSite::Lax:
        return QStringLiteral("Lax");
    case QNetworkCookie::SameSite::Strict:
        return QStringLiteral("Strict");
    case QNetworkCookie::SameSite::Default:
        break;
    }
    return QStringLiteral("Default");
}

QNetworkCookie::SameSite sameSiteFromString(const QString &text) {
    if (text.compare(QLatin1String("None"), Qt::CaseInsensitive) == 0)
        return QNetworkCookie::SameSite::None;
    if (text.compare(QLatin1String("Lax"), Qt::CaseInsensitive) == 0)
        return QNetworkCookie::SameSite::Lax;
    if (text.compare(QLatin1String("Strict"), Qt::CaseInsensitive) == 0)
        return QNetworkCookie::SameSite::Strict;
    return QNetworkCookie::SameSite::Default;
}

QDateTime expirationFromJson(const QString &text) {
    QDateTime when = QDateTime::fromString(text, Qt::ISODateWithMs);
    if (!when.isValid())
        when = QDateTime::fromString(text, Qt::ISODate);
    return when;
}

} // namespace

CookieJar::CookieJar(const QString &path, QObject *parent) : QNetworkCookieJar(parent), m_path(path) {
    // A missing file is an empty jar, not a failure the caller has to ignore.
    if (!m_path.isEmpty() && QFile::exists(m_path))
        load();
}

bool CookieJar::load() {
    // No path means do not look anywhere, including the home directory.
    if (m_path.isEmpty() || !QFile::exists(m_path))
        return false;
    QFile file(m_path);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    return readJson(file.readAll());
}

bool CookieJar::save() const {
    // An empty path must not create a file under the home directory.
    if (m_path.isEmpty())
        return false;
    QDir().mkpath(QFileInfo(m_path).absolutePath());
    // Direct write is off so a directory that cannot hold a temp file fails
    // the save instead of truncating the jar and rewriting it in place.
    QSaveFile file(m_path);
    file.setDirectWriteFallback(false);
    const QByteArray data = toJson();
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit())
        return false;
    // Private to the user: it can hold tokens in URLs and session cookies.
    QFile::setPermissions(m_path, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    return true;
}

QByteArray CookieJar::toJson() const {
    QJsonArray cookies;
    for (const QNetworkCookie &cookie : allCookies()) {
        QJsonObject object;
        object.insert(QStringLiteral("name"), bytesToJson(cookie.name()));
        object.insert(QStringLiteral("value"), bytesToJson(cookie.value()));
        object.insert(QStringLiteral("domain"), cookie.domain());
        object.insert(QStringLiteral("path"), cookie.path());
        // A session cookie has no expiry. Writing a null date would reload as
        // a cookie that is already expired and would never be sent.
        if (!cookie.isSessionCookie())
            object.insert(QStringLiteral("expires"), cookie.expirationDate().toUTC().toString(Qt::ISODateWithMs));
        object.insert(QStringLiteral("secure"), cookie.isSecure());
        object.insert(QStringLiteral("httpOnly"), cookie.isHttpOnly());
        object.insert(QStringLiteral("sameSite"), sameSiteToString(cookie.sameSitePolicy()));
        cookies.append(object);
    }
    const QJsonObject root{{QStringLiteral("version"), 1}, {QStringLiteral("cookies"), cookies}};
    return QJsonDocument(root).toJson(QJsonDocument::Indented);
}

bool CookieJar::readJson(const QByteArray &bytes) {
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(bytes, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject())
        return false;
    const QJsonObject root = document.object();
    // A newer file must not be loaded as if we understood it.
    if (root.value(QStringLiteral("version")).toInt(1) > 1)
        return false;

    QList<QNetworkCookie> cookies;
    for (const QJsonValue &value : root.value(QStringLiteral("cookies")).toArray()) {
        const QJsonObject object = value.toObject();
        const QByteArray name = bytesFromJson(object.value(QStringLiteral("name")).toString());
        if (name.isEmpty())
            continue;
        QNetworkCookie cookie(name, bytesFromJson(object.value(QStringLiteral("value")).toString()));
        cookie.setDomain(object.value(QStringLiteral("domain")).toString());
        const QString path = object.value(QStringLiteral("path")).toString();
        if (!path.isEmpty())
            cookie.setPath(path);
        if (object.contains(QStringLiteral("expires"))) {
            const QDateTime when = expirationFromJson(object.value(QStringLiteral("expires")).toString());
            if (when.isValid())
                cookie.setExpirationDate(when);
        }
        cookie.setSecure(object.value(QStringLiteral("secure")).toBool());
        cookie.setHttpOnly(object.value(QStringLiteral("httpOnly")).toBool());
        cookie.setSameSitePolicy(sameSiteFromString(object.value(QStringLiteral("sameSite")).toString()));
        cookies.append(cookie);
    }
    // Replace, do not merge: a cookie deleted from the file must not come back.
    setAllCookies(cookies);
    return true;
}
