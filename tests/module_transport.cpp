#include <QDateTime>
#include <QFile>
#include <QNetworkCookie>
#include <QNetworkRequest>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTimeZone>
#include <QUrl>
#include <QtTest>

#include <functional>

#include "cookies.h"
#include "curl.h"
#include "redirects.h"

namespace {

// A one-shot HTTP server on 127.0.0.1. followRedirects runs its own event
// loop, so the reply is written from readyRead rather than after the call.
class LocalServer : public QObject {
public:
    QTcpServer server;
    std::function<QByteArray(const QByteArray &)> respond;

    LocalServer() {
        server.listen(QHostAddress::LocalHost, 0);
        connect(&server, &QTcpServer::newConnection, this, [this] {
            while (server.hasPendingConnections())
                take(server.nextPendingConnection());
        });
    }

    QString url(const QString &path) const {
        return QStringLiteral("http://127.0.0.1:%1%2").arg(server.serverPort()).arg(path);
    }

private:
    void take(QTcpSocket *sock) {
        // A child of the socket, so the buffer goes away with the connection
        // instead of leaking when the server is destroyed.
        struct RequestBuffer : QObject {
            QByteArray bytes;
            explicit RequestBuffer(QObject *parent) : QObject(parent) {}
        };
        auto *buf = new RequestBuffer(sock);
        auto reply = [this, sock, buf] {
            if (sock->property("done").toBool())
                return;
            buf->bytes.append(sock->readAll());
            if (!buf->bytes.contains("\r\n\r\n"))
                return;
            sock->setProperty("done", true);
            const QByteArray response = respond ? respond(buf->bytes) : QByteArray();
            qint64 written = 0;
            while (written < response.size()) {
                const qint64 n = sock->write(response.constData() + written, response.size() - written);
                if (n <= 0)
                    break;
                written += n;
            }
            sock->disconnectFromHost();
        };
        connect(sock, &QTcpSocket::readyRead, sock, reply);
        if (sock->bytesAvailable())
            reply();
    }
};

QByteArray httpResponse(int status, const QByteArray &reason, const QByteArray &extra, const QByteArray &payload) {
    return "HTTP/1.1 " + QByteArray::number(status) + " " + reason + "\r\n" + extra + "Content-Length: "
        + QByteArray::number(payload.size()) + "\r\nConnection: close\r\n\r\n" + payload;
}

} // namespace

class TransportTests : public QObject {
    Q_OBJECT

private slots:
    void importCurlFillsMethodUrlHeaderAuthAndBody() {
        const QString command = QStringLiteral(
            "curl -X POST https://example.com/v1 -H 'Accept: application/json' -u ada:secret -d '{\"a\":1}'");
        const CurlImport imported = importCurl(command);
        QVERIFY2(imported.error.isEmpty(), qPrintable(imported.error));
        QCOMPARE(imported.request.method, QStringLiteral("POST"));
        QCOMPARE(imported.request.url, QStringLiteral("https://example.com/v1"));
        QCOMPARE(imported.request.headers.size(), 1);
        QCOMPARE(imported.request.headers.at(0).key, QStringLiteral("Accept"));
        QCOMPARE(imported.request.headers.at(0).value, QStringLiteral("application/json"));
        QVERIFY(imported.request.headers.at(0).included);
        QCOMPARE(imported.request.auth, QStringLiteral("basic"));
        QCOMPARE(imported.request.username, QStringLiteral("ada"));
        QCOMPARE(imported.request.password, QStringLiteral("secret"));
        QCOMPARE(imported.request.body, QStringLiteral("{\"a\":1}"));
    }

    void exportCurlRoundTripsMethodUrlAndHeader() {
        Request request;
        request.method = QStringLiteral("PUT");
        request.url = QStringLiteral("https://example.com/v1/items");
        request.headers.append({QStringLiteral("Accept"), QStringLiteral("application/json"), true});
        request.headers.append({QStringLiteral("X-Note"), QStringLiteral("it's"), true});
        request.headers.append({QStringLiteral("X-Skip"), QStringLiteral("no"), false});
        const QString command = exportCurl(request);
        QVERIFY(!command.contains(QLatin1Char('\n')));
        QVERIFY(!command.contains(QStringLiteral("X-Skip")));
        const CurlImport imported = importCurl(command);
        QVERIFY2(imported.error.isEmpty(), qPrintable(imported.error));
        QCOMPARE(imported.request.method, request.method);
        QCOMPARE(imported.request.url, request.url);
        QCOMPARE(imported.request.headers.size(), 2);
        QCOMPARE(imported.request.headers.at(0).key, QStringLiteral("Accept"));
        QCOMPARE(imported.request.headers.at(0).value, QStringLiteral("application/json"));
        QCOMPARE(imported.request.headers.at(1).key, QStringLiteral("X-Note"));
        QCOMPARE(imported.request.headers.at(1).value, QStringLiteral("it's"));
    }

    void exportCurlPutsParamsOnTheUrl() {
        Request request;
        request.method = QStringLiteral("GET");
        request.url = QStringLiteral("https://example.com/v1#top");
        request.params.append({QStringLiteral("active"), QStringLiteral("true"), true});
        request.params.append({QStringLiteral("skip"), QStringLiteral("1"), false});
        const QString command = exportCurl(request);
        QVERIFY(command.contains(QStringLiteral("https://example.com/v1?active=true#top")));
        QVERIFY(!command.contains(QStringLiteral("skip")));
    }

    void importCurlReadsTheOtherSwitches() {
        const QString command = QStringLiteral(
            "curl --request PATCH --url \"https://example.com/v1\" -A 'omapi/1' --data-raw '{\"a\":1}'");
        const CurlImport imported = importCurl(command);
        QVERIFY2(imported.error.isEmpty(), qPrintable(imported.error));
        QCOMPARE(imported.request.method, QStringLiteral("PATCH"));
        QCOMPARE(imported.request.url, QStringLiteral("https://example.com/v1"));
        QCOMPARE(imported.request.body, QStringLiteral("{\"a\":1}"));
        QCOMPARE(imported.request.headers.size(), 1);
        QCOMPARE(imported.request.headers.at(0).key, QStringLiteral("User-Agent"));
        QCOMPARE(imported.request.headers.at(0).value, QStringLiteral("omapi/1"));
    }

    void snippetsContainUrlAndMethod() {
        Request request;
        request.method = QStringLiteral("PATCH");
        request.url = QStringLiteral("https://example.com/v1/items");
        request.headers.append({QStringLiteral("Accept"), QStringLiteral("application/json"), true});
        const QString python = exportPython(request);
        const QString javascript = exportJavaScript(request);
        QVERIFY(python.contains(QStringLiteral("requests")));
        QVERIFY(python.contains(request.url));
        QVERIFY(python.contains(request.method));
        QVERIFY(javascript.contains(QStringLiteral("fetch")));
        QVERIFY(javascript.contains(request.url));
        QVERIFY(javascript.contains(request.method));
    }

    void followRedirectsRecordsTwoHops() {
        LocalServer http;
        QVERIFY(http.server.isListening());
        const QByteArray payload = QByteArrayLiteral("landed");
        http.respond = [payload](const QByteArray &request) {
            if (request.left(request.indexOf("\r\n")).contains(" /next"))
                return httpResponse(200, "OK", "Content-Type: text/plain\r\n", payload);
            return httpResponse(302, "Found", "Location: /next\r\n", {});
        };

        QNetworkRequest request{QUrl(http.url(QStringLiteral("/start")))};
        const RedirectResult result = followRedirects(request, QByteArrayLiteral("GET"), {});
        QVERIFY2(result.error.isEmpty(), qPrintable(result.error));
        QCOMPARE(result.hops.size(), 2);
        QCOMPARE(result.hops.at(0).status, 302);
        QVERIFY(result.hops.at(0).url.contains(QStringLiteral("/start")));
        QCOMPARE(result.hops.at(1).status, 200);
        QVERIFY(result.hops.at(1).url.contains(QStringLiteral("/next")));
        QCOMPARE(result.status, 200);
        QCOMPARE(result.body, payload);
        bool sawType = false;
        for (const auto &header : result.headers) {
            if (header.first.toLower() == "content-type")
                sawType = header.second.contains("text/plain");
        }
        QVERIFY(sawType);
    }

    void cookieJarSavesAndReloadsOneCookie() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("cookies.json"));
        QNetworkCookie cookie(QByteArrayLiteral("session"), QByteArrayLiteral("abc"));
        cookie.setDomain(QStringLiteral("example.com"));
        cookie.setPath(QStringLiteral("/"));
        cookie.setHttpOnly(true);
        cookie.setExpirationDate(QDateTime(QDate(2030, 1, 2), QTime(3, 4, 5), QTimeZone::UTC));
        {
            CookieJar jar(path);
            QVERIFY(jar.insertCookie(cookie));
            QVERIFY(jar.save());
        }
        QVERIFY(QFile::exists(path));
        QVERIFY(path.startsWith(dir.path()));
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QByteArray json = file.readAll();
        QVERIFY(json.trimmed().startsWith('{'));
        QVERIFY(json.contains("session"));

        CookieJar again(path);
        QVERIFY(again.load());
        const QList<QNetworkCookie> found = again.cookiesForUrl(QUrl(QStringLiteral("http://example.com/")));
        QCOMPARE(found.size(), 1);
        QCOMPARE(found.first().name(), cookie.name());
        QCOMPARE(found.first().value(), cookie.value());
        QCOMPARE(found.first().domain(), cookie.domain());
        QVERIFY(found.first().isHttpOnly());
        QCOMPARE(found.first().expirationDate().toUTC(), cookie.expirationDate().toUTC());
        QVERIFY(!again.readJson(QByteArrayLiteral("{")));

        // An empty path must not invent a file under the home directory.
        CookieJar nowhere;
        QVERIFY(nowhere.path().isEmpty());
        QVERIFY(!nowhere.save());
        QVERIFY(!nowhere.load());
    }

    void badCurlSetsError() {
        const CurlImport wget = importCurl(QStringLiteral("wget https://example.com"));
        QVERIFY(!wget.error.isEmpty());
        QCOMPARE(wget.request.url, QString());

        const CurlImport empty = importCurl(QString());
        QVERIFY(!empty.error.isEmpty());
        QCOMPARE(empty.request.url, QString());

        const CurlImport quote = importCurl(QStringLiteral("curl 'https://example.com"));
        QVERIFY(!quote.error.isEmpty());
        QCOMPARE(quote.request.url, QString());
        QCOMPARE(quote.request.method, QString());
    }

    void getFlagTurnsDataIntoTheQuery() {
        const CurlImport imported = importCurl(QStringLiteral("curl -G https://example.com/search -d 'q=hello world'"));
        QVERIFY2(imported.error.isEmpty(), qPrintable(imported.error));
        QCOMPARE(imported.request.method, QStringLiteral("GET"));
        QCOMPARE(imported.request.url, QStringLiteral("https://example.com/search?q=hello world"));
        QVERIFY(imported.request.body.isEmpty());
    }

    void followRedirectsCapsTheBody() {
        LocalServer http;
        QVERIFY(http.server.isListening());
        const QByteArray payload(1024 * 1024 + 100, 'x');
        http.respond = [payload](const QByteArray &) {
            return httpResponse(200, "OK", "Content-Type: text/plain\r\n", payload);
        };
        QNetworkRequest request{QUrl(http.url(QStringLiteral("/big")))};
        const RedirectResult result = followRedirects(request, QByteArrayLiteral("GET"), {});
        QVERIFY2(result.error.isEmpty(), qPrintable(result.error));
        QCOMPARE(result.status, 200);
        QCOMPARE(result.body.size(), 1024 * 1024);
        QCOMPARE(result.body, QByteArray(1024 * 1024, 'x'));
    }

    void networkErrorStopsTheChain() {
        QTcpServer closed;
        QVERIFY(closed.listen(QHostAddress::LocalHost, 0));
        const int port = closed.serverPort();
        closed.close();
        QNetworkRequest request{QUrl(QStringLiteral("http://127.0.0.1:%1/").arg(port))};
        const RedirectResult result = followRedirects(request, QByteArrayLiteral("GET"), {});
        QVERIFY(!result.error.isEmpty());
        QCOMPARE(result.status, 0);
        QVERIFY(result.body.isEmpty());
    }

    void redirectChainStopsAtTheHopLimit() {
        LocalServer http;
        QVERIFY(http.server.isListening());
        http.respond = [](const QByteArray &) {
            return httpResponse(302, "Found", "Location: /loop\r\n", {});
        };
        QNetworkRequest request{QUrl(http.url(QStringLiteral("/loop")))};
        const RedirectResult result = followRedirects(request, QByteArrayLiteral("GET"), {}, 2);
        QCOMPARE(result.hops.size(), 2);
        QCOMPARE(result.hops.at(0).status, 302);
        QCOMPARE(result.hops.at(1).status, 302);
        QVERIFY(!result.error.isEmpty());
    }
};

QTEST_MAIN(TransportTests)
#include "module_transport.moc"
