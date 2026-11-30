#pragma once

#include <QByteArray>
#include <QNetworkCookieJar>
#include <QString>

// Cookies stored as JSON. The path is always passed in. An empty path does
// not fall back to the home directory, so a test cannot overwrite the user's
// jar, and this type never opens the collection.
class CookieJar : public QNetworkCookieJar {
public:
    explicit CookieJar(const QString &path = {}, QObject *parent = nullptr);

    // Read and write the path from the constructor. save uses QSaveFile with
    // direct write off so a directory that cannot hold a temp file fails
    // instead of truncating the jar.
    bool load();
    bool save() const;

    QByteArray toJson() const;
    bool readJson(const QByteArray &bytes);

    QString path() const { return m_path; }

private:
    QString m_path;
};
