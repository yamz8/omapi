#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QClipboard>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QtTest>

#include "backend.h"
#include "theme.h"
#include "translator.h"

namespace {

bool write(const QString &path, const QByteArray &contents) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

int lines(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().count('\n') : 0;
}

// The window's item with this objectName. What a Repeater, ListView or Loader
// makes isn't a QObject child of the window, so findChild never finds it; walk
// the items instead. Popups aren't items: find those with findChild.
QQuickItem *item(QQuickItem *from, const QString &name) {
    for (auto *child : from->childItems()) {
        if (child->objectName() == name)
            return child;
        if (auto *found = item(child, name))
            return found;
    }
    return nullptr;
}

// A hyprctl that answers with response.json beside it and counts its calls.
QString fakeHyprctl(const QString &directory) {
    const QString command = directory + "/hyprctl";
    write(command, "#!/bin/bash\necho >> '" + directory.toUtf8() + "/calls'\ncat '" + directory.toUtf8()
                       + "/response.json'\n");
    QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return command;
}

QJsonObject readCatalog(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

// The placeholders in a text, sorted: %1 to %99, and the count (%n, %Ln).
QStringList placeholders(const QString &text) {
    static const QRegularExpression placeholder("%L?(?:[1-9][0-9]?|n)");
    QStringList found;
    for (auto it = placeholder.globalMatch(text); it.hasNext();)
        found << it.next().captured();
    found.sort();
    return found;
}

// Every text the sources hand to qsTr() or tr(), and whether a call passes it
// a count. It walks the code a token at a time, so a string never hides a
// comment or the other way round, C++'s adjacent literals join, and QML's
// single quotes count. A text that isn't a literal can't be in a catalog.
QMap<QString, bool> translatables(const QString &folder, QStringList *problems) {
    QMap<QString, bool> found;
    for (const QFileInfo &info : QDir(folder).entryInfoList({"*.qml", "*.js", "*.cpp", "*.h"}, QDir::Files)) {
        QFile file(info.filePath());
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QString code = QString::fromUtf8(file.readAll());
        qsizetype i = 0;
        auto literal = [&](QString *text) {
            const QChar quote = code[i++];
            for (; i < code.size() && code[i] != quote; ++i) {
                if (code[i] == '\\' && i + 1 < code.size()) {
                    const QChar escaped = code[++i];
                    const int digits = escaped == 'u' ? 4 : escaped == 'x' ? 2 : 0;
                    bool hex = false;
                    const ushort unit = code.mid(i + 1, digits).toUShort(&hex, 16);
                    if (digits && hex) {
                        *text += QChar(unit);
                        i += digits;
                    } else {
                        *text += escaped == 'n' ? QChar('\n') : escaped == 't' ? QChar('\t') : escaped;
                    }
                } else {
                    *text += code[i];
                }
            }
            ++i;
        };
        auto skipSpace = [&] {
            while (i < code.size() && code[i].isSpace())
                ++i;
        };
        while (i < code.size()) {
            const QChar c = code[i];
            if (code.mid(i, 2) == "//") {
                i = code.indexOf('\n', i);
                if (i < 0)
                    break;
            } else if (code.mid(i, 2) == "/*") {
                i = code.indexOf("*/", i + 2);
                if (i < 0)
                    break;
                i += 2;
            } else if (c == '"' || c == '\'') {
                QString skipped;
                literal(&skipped);
            } else if (c.isLetter() || c == '_') {
                const qsizetype start = i;
                while (i < code.size() && (code[i].isLetterOrNumber() || code[i] == '_'))
                    ++i;
                const QString word = code.mid(start, i - start);
                skipSpace();
                if ((word != "qsTr" && word != "tr") || i >= code.size() || code[i] != '(')
                    continue;
                ++i;
                skipSpace();
                if (i >= code.size() || (code[i] != '"' && code[i] != '\'')) {
                    *problems << info.fileName() + ": not a literal: " + code.mid(start, 40);
                    continue;
                }
                QString text;
                do {
                    literal(&text);
                    skipSpace();
                } while (i < code.size() && code[i] == '"');
                // The arguments after the text, to the call's closing parenthesis.
                int depth = 0, commas = 0;
                while (i < code.size()) {
                    const QChar d = code[i];
                    if (d == '"' || d == '\'') {
                        QString skipped;
                        literal(&skipped);
                        continue;
                    }
                    if (d == '(' || d == '[' || d == '{')
                        ++depth;
                    else if ((d == ')' || d == ']' || d == '}') && depth-- == 0)
                        break;
                    else if (d == ',' && depth == 0)
                        ++commas;
                    ++i;
                }
                found[text] = found.value(text) || commas >= 2;
            } else {
                ++i;
            }
        }
    }
    return found;
}

// A one-shot HTTP server on 127.0.0.1. It records the request and, unless
// respond is false, answers once the headers and Content-Length body arrive.
class LocalHttp : public QObject {
public:
    QTcpServer server;
    QByteArray captured;
    int status = 200;
    QByteArray payload = "{\"ok\":true}";
    bool respond = true;

    LocalHttp() {
        server.listen(QHostAddress::LocalHost, 0);
        connect(&server, &QTcpServer::newConnection, &server, [this] {
            QTcpSocket *sock = server.nextPendingConnection();
            auto *buf = new QByteArray;
            connect(sock, &QObject::destroyed, &server, [buf] { delete buf; });
            connect(sock, &QTcpSocket::readyRead, sock, [this, sock, buf] {
                if (sock->property("done").toBool())
                    return;
                buf->append(sock->readAll());
                const int headerEnd = buf->indexOf("\r\n\r\n");
                if (headerEnd < 0)
                    return;
                int length = 0;
                for (const QByteArray &line : buf->left(headerEnd).split('\n')) {
                    if (line.toLower().startsWith("content-length:"))
                        length = line.mid(line.indexOf(':') + 1).trimmed().toInt();
                }
                if (buf->size() < headerEnd + 4 + length)
                    return;
                sock->setProperty("done", true);
                captured = *buf;
                if (!respond)
                    return;
                const QByteArray reason = status == 404 ? "Not Found" : "OK";
                const QByteArray response = "HTTP/1.1 " + QByteArray::number(status) + " " + reason + "\r\n"
                    "Content-Type: application/json\r\n"
                    "Content-Length: " + QByteArray::number(payload.size()) + "\r\n"
                    "Connection: close\r\n\r\n" + payload;
                sock->write(response);
                sock->disconnectFromHost();
            });
        });
    }

    QString url(const QString &path = "/") const {
        return QStringLiteral("http://127.0.0.1:%1%2").arg(server.serverPort()).arg(path);
    }
};

QString pair(const PairModel *model, int row, int role) {
    return model->data(model->index(row), role).toString();
}

} // namespace

class OmapiTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() { QQuickStyle::setStyle("Material"); }

    void newRequestStartsBlank() {
        QTemporaryDir dir;
        Backend backend(dir.filePath("collection.json"));
        QCOMPARE(backend.addRequest(), 0);
        QCOMPARE(backend.requestCount(), 1);
        QCOMPARE(backend.method(), QString("GET"));
        QCOMPARE(backend.url(), QString());
        QCOMPARE(backend.headers()->rowCount(), 1);
        QCOMPARE(pair(backend.headers(), 0, PairModel::KeyRole), QString("Accept"));
    }

    void urlAndParamsStayInStep() {
        QTemporaryDir dir;
        Backend backend(dir.filePath("collection.json"));
        backend.addRequest();
        backend.setUrl("{{host}}/v1/users?active=true&q=hello%20world#top");
        QCOMPARE(backend.params()->rowCount(), 2);
        QCOMPARE(pair(backend.params(), 0, PairModel::KeyRole), QString("active"));
        QCOMPARE(pair(backend.params(), 1, PairModel::ValueRole), QString("hello world"));
        QCOMPARE(backend.url(), QString("{{host}}/v1/users?active=true&q=hello%20world#top"));

        backend.params()->setValue(0, "false");
        QCOMPARE(backend.url(), QString("{{host}}/v1/users?active=false&q=hello%20world#top"));
        backend.params()->setIncluded(1, false);
        QCOMPARE(backend.url(), QString("{{host}}/v1/users?active=false#top"));
        backend.params()->add("page", "2");
        QCOMPARE(backend.url(), QString("{{host}}/v1/users?active=false&page=2#top"));
    }

    void unknownVariableDoesNotSend() {
        QTemporaryDir dir;
        Backend backend(dir.filePath("collection.json"));
        backend.addRequest();
        backend.setUrl("http://127.0.0.1:9/{{missing}}");
        backend.send();
        QCOMPARE(backend.errorCode(), QString("unknown-variable"));
        QCOMPARE(backend.errorDetail(), QString("missing"));
        QVERIFY(!backend.busy());
        QVERIFY(!backend.hasResponse());
    }

    void badUrlDoesNotSend() {
        QTemporaryDir dir;
        Backend backend(dir.filePath("collection.json"));
        backend.addRequest();
        backend.send();
        QCOMPARE(backend.errorCode(), QString("empty-url"));
        backend.setUrl("ftp://example.com/a");
        backend.send();
        QCOMPARE(backend.errorCode(), QString("bad-url"));
    }

    void hostWithoutASchemeIsSentOverHttp() {
        // "127.0.0.1:8080/health" is a host and a port, not a scheme.
        LocalHttp http;
        QVERIFY(http.server.isListening());
        QTemporaryDir dir;
        Backend backend(dir.filePath("collection.json"));
        backend.addRequest();
        backend.setUrl(QStringLiteral("127.0.0.1:%1/health").arg(http.server.serverPort()));
        backend.send();
        QTRY_VERIFY(backend.hasResponse());
        QVERIFY(http.captured.startsWith("GET /health HTTP/1.1"));
    }

    void unusedFieldsDoNotBlockTheSend() {
        // A {{name}} left in a token or a body that this send does not use.
        LocalHttp http;
        QVERIFY(http.server.isListening());
        QTemporaryDir dir;
        Backend backend(dir.filePath("collection.json"));
        backend.addRequest();
        backend.setUrl(http.url("/plain"));
        backend.setToken("{{gone}}");
        backend.setBody("{{also_gone}}");
        backend.setBodyMode("form");
        backend.setAuth("none");
        backend.send();
        QCOMPARE(backend.errorCode(), QString());
        QTRY_VERIFY(backend.hasResponse());
    }

    void apiKeyNamedAuthorizationIsSent() {
        LocalHttp http;
        QVERIFY(http.server.isListening());
        QTemporaryDir dir;
        Backend backend(dir.filePath("collection.json"));
        backend.addRequest();
        backend.setUrl(http.url("/keyed"));
        backend.setAuth("apikey");
        backend.setApiKeyName("Authorization");
        backend.setApiKeyValue("Token abc123");
        backend.send();
        QTRY_VERIFY(backend.hasResponse());
        QVERIFY(http.captured.contains("Authorization: Token abc123"));
    }

    void queryApiKeyStaysOutOfHistory() {
        LocalHttp http;
        QVERIFY(http.server.isListening());
        QTemporaryDir dir;
        Backend backend(dir.filePath("collection.json"));
        backend.addRequest();
        backend.setUrl(http.url("/keyed?page=2#top"));
        backend.setAuth("apikey");
        backend.setApiKeyName("api_key");
        backend.setApiKeyValue("hunter2");
        backend.setApiKeyIn("query");
        backend.send();
        QTRY_VERIFY(backend.hasResponse());
        QVERIFY(http.captured.startsWith("GET /keyed?page=2&api_key=hunter2 HTTP/1.1"));
        QFile history(dir.filePath("history.json"));
        QVERIFY(history.open(QIODevice::ReadOnly));
        const QByteArray stored = history.readAll();
        QVERIFY(stored.contains("page=2"));
        QVERIFY(!stored.contains("hunter2"));
        // The collection and the history hold secrets, so only the user reads them.
        QVERIFY(backend.saveNow());
        const auto others = QFileDevice::ReadGroup | QFileDevice::WriteGroup | QFileDevice::ReadOther | QFileDevice::WriteOther;
        QVERIFY(!(QFile::permissions(dir.filePath("history.json")) & others));
        QVERIFY(!(QFile::permissions(dir.filePath("collection.json")) & others));
    }

    void redirectToAnotherHostDropsTheToken() {
        // localhost and 127.0.0.1 are two hosts to a client, as two sites are.
        LocalHttp target;
        QVERIFY(target.server.isListening());
        QTcpServer first;
        QVERIFY(first.listen(QHostAddress::LocalHost, 0));
        const QByteArray location = "http://localhost:" + QByteArray::number(target.server.serverPort()) + "/landed";
        connect(&first, &QTcpServer::newConnection, &first, [&first, location] {
            QTcpSocket *sock = first.nextPendingConnection();
            connect(sock, &QTcpSocket::readyRead, sock, [sock, location] {
                if (!sock->peek(65536).contains("\r\n\r\n"))
                    return;
                sock->readAll();
                sock->write("HTTP/1.1 302 Found\r\nLocation: " + location + "\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
                sock->disconnectFromHost();
            });
        });
        QTemporaryDir dir;
        Backend backend(dir.filePath("collection.json"));
        backend.addRequest();
        backend.setUrl(QStringLiteral("http://127.0.0.1:%1/start").arg(first.serverPort()));
        backend.setAuth("bearer");
        backend.setToken("sekrit");
        backend.send();
        QVERIFY(backend.busy());
        QSignalSpy busy(&backend, &Backend::busyChanged);
        QTRY_VERIFY(backend.hasResponse());
        QVERIFY(target.captured.startsWith("GET /landed HTTP/1.1"));
        QVERIFY(!target.captured.contains("sekrit"));
        QVERIFY(!target.captured.toLower().contains("authorization:"));
        // Busy the whole way: it drops once, at the end, not between the hops.
        QCOMPARE(busy.count(), 1);
        QVERIFY(!backend.busy());
    }

    void copiedSnippetIsWhatASendWouldSend() {
        QTemporaryDir dir;
        Backend backend(dir.filePath("collection.json"));
        backend.addRequest();
        backend.variables()->add("host", "https://api.example.com");
        backend.setUrl("{{host}}/v1/session");
        backend.setMethod("POST");
        backend.setBodyMode("form");
        backend.formFields()->add("name", "Ada Lovelace");
        backend.setAuth("apikey");
        backend.setApiKeyName("X-Api-Key");
        backend.setApiKeyValue("example-key");
        backend.copyRequestAs("curl");
        const QString copied = QGuiApplication::clipboard()->text();
        QVERIFY2(copied.contains("https://api.example.com/v1/session"), qPrintable(copied));
        QVERIFY2(copied.contains("X-Api-Key: example-key"), qPrintable(copied));
        QVERIFY2(copied.contains("name=Ada"), qPrintable(copied));
        QVERIFY2(copied.contains("application/x-www-form-urlencoded"), qPrintable(copied));
    }

    void otherMethodsAndEscapesSurviveAnImport() {
        QTemporaryDir dir;
        const QString file = dir.filePath("collection.json");
        {
            Backend backend(file);
            backend.addRequest();
            QVERIFY(backend.importCurlCommand(
                "curl -X PROPFIND https://example.com/dav -d $'caf\\u00e9 \\U0001F600 \\101'"));
            QCOMPARE(backend.method(), QString("PROPFIND"));
            QCOMPARE(backend.body(), QString::fromUtf8("caf\u00e9 \U0001F600 A"));
            // The Python snippet hands a body like that over as bytes.
            backend.copyRequestAs("python");
            QVERIFY(QGuiApplication::clipboard()->text().contains(".encode(\"utf-8\")"));
            backend.setMethod("not a method");
            QCOMPARE(backend.method(), QString("PROPFIND"));
            QVERIFY(backend.saveNow());
        }
        Backend again(file);
        again.setCurrentIndex(again.requestCount() - 1);
        QCOMPARE(again.method(), QString("PROPFIND"));
    }

    void latin1TextIsReadAsText() {
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        connect(&server, &QTcpServer::newConnection, &server, [&server] {
            QTcpSocket *sock = server.nextPendingConnection();
            connect(sock, &QTcpSocket::readyRead, sock, [sock] {
                if (!sock->peek(65536).contains("\r\n\r\n"))
                    return;
                sock->readAll();
                sock->write("HTTP/1.1 200 OK\r\nContent-Type: text/plain; charset=ISO-8859-1\r\n"
                            "Content-Length: 4\r\nConnection: close\r\n\r\ncaf\xe9");
                sock->disconnectFromHost();
            });
        });
        QTemporaryDir dir;
        Backend backend(dir.filePath("collection.json"));
        backend.addRequest();
        backend.setUrl(QStringLiteral("http://127.0.0.1:%1/").arg(server.serverPort()));
        backend.send();
        QTRY_VERIFY(backend.hasResponse());
        QVERIFY(!backend.binary());
        QCOMPARE(backend.responseBody(), QString::fromUtf8("caf\u00e9"));
    }

    void untickedParamSurvivesTypingInTheUrl() {
        QTemporaryDir dir;
        Backend backend(dir.filePath("collection.json"));
        backend.addRequest();
        backend.setUrl("https://example.com/list?page=1&debug=1&size=20");
        QCOMPARE(backend.params()->rowCount(), 3);
        backend.params()->setIncluded(1, false);
        QCOMPARE(backend.url(), QString("https://example.com/list?page=1&size=20"));
        // Typing in the URL changes the ticked rows and leaves the other be.
        backend.setUrl("https://example.com/list?page=2&size=20&sort=name");
        const QVector<Pair> rows = backend.params()->pairs();
        QCOMPARE(rows.size(), 4);
        QCOMPARE(rows.at(0).value, QString("2"));
        QCOMPARE(rows.at(1).key, QString("debug"));
        QVERIFY(!rows.at(1).included);
        QCOMPARE(rows.at(2).key, QString("size"));
        QCOMPARE(rows.at(3).key, QString("sort"));
        backend.params()->setIncluded(1, true);
        QCOMPARE(backend.url(), QString("https://example.com/list?page=2&debug=1&size=20&sort=name"));
    }

    void cookieRowIsSentWithTheStoredCookies() {
        // The first answer sets a cookie. The second send still carries the
        // row the user wrote, and the stored cookie after it.
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        QList<QByteArray> seen;
        connect(&server, &QTcpServer::newConnection, &server, [&server, &seen] {
            QTcpSocket *sock = server.nextPendingConnection();
            connect(sock, &QTcpSocket::readyRead, sock, [sock, &seen] {
                if (!sock->peek(65536).contains("\r\n\r\n"))
                    return;
                seen.append(sock->readAll());
                sock->write("HTTP/1.1 200 OK\r\nSet-Cookie: srv=1; Path=/\r\nContent-Length: 2\r\nConnection: close\r\n\r\n{}");
                sock->disconnectFromHost();
            });
        });
        QTemporaryDir dir;
        Backend backend(dir.filePath("collection.json"));
        backend.addRequest();
        backend.setUrl(QStringLiteral("http://127.0.0.1:%1/a").arg(server.serverPort()));
        backend.headers()->add("Cookie", "mine=abc");
        backend.send();
        QTRY_VERIFY(backend.hasResponse());
        backend.send();
        QTRY_COMPARE(seen.size(), 2);
        QTRY_VERIFY(backend.hasResponse());
        QVERIFY2(seen.at(0).contains("Cookie: mine=abc\r\n"), seen.at(0).constData());
        QVERIFY2(seen.at(1).contains("Cookie: mine=abc; srv=1\r\n"), seen.at(1).constData());
    }

    void sendGetsJsonFromLocalServer() {
        LocalHttp http;
        QVERIFY(http.server.isListening());
        http.payload = "{\"name\":\"Ada\"}";
        QTemporaryDir dir;
        Backend backend(dir.filePath("collection.json"));
        backend.addRequest();
        backend.variables()->add("host", "127.0.0.1");
        backend.variables()->add("port", QString::number(http.server.serverPort()));
        backend.setUrl("http://{{host}}:{{port}}/v1/users");
        backend.setMethod("POST");
        backend.setBody("{\"name\":\"Ada\"}");
        backend.setContentType("application/json");
        backend.setAuth("bearer");
        backend.setToken("sekrit");
        backend.headers()->add("X-Trace", "demo");
        backend.send();
        QTRY_VERIFY(backend.hasResponse());
        QCOMPARE(backend.status(), 200);
        QCOMPARE(backend.statusText(), QString("OK"));
        QVERIFY(backend.json());
        QVERIFY(backend.prettyBody().contains("Ada"));
        QVERIFY(backend.responseHeadersText().contains("content-type: application/json"));
        QVERIFY(backend.finalUrl().endsWith("/v1/users"));
        QVERIFY(http.captured.startsWith("POST /v1/users HTTP/1.1"));
        QVERIFY(http.captured.contains("Authorization: Bearer sekrit"));
        QVERIFY(http.captured.contains("Content-Type: application/json"));
        QVERIFY(http.captured.contains("X-Trace: demo"));
        QVERIFY(http.captured.contains("User-Agent: omapi/0.1.1"));
        QVERIFY(http.captured.endsWith("{\"name\":\"Ada\"}"));
        QVERIFY(!backend.busy());
    }

    void bearerOverridesAuthorizationHeader() {
        LocalHttp http;
        QVERIFY(http.server.isListening());
        QTemporaryDir dir;
        Backend backend(dir.filePath("collection.json"));
        backend.addRequest();
        backend.setUrl(http.url("/secure"));
        backend.headers()->add("Authorization", "Basic bm9wZTp5ZXQ=");
        backend.setAuth("basic");
        backend.setUsername("ada");
        backend.setPassword("secret");
        backend.send();
        QTRY_VERIFY(backend.hasResponse());
        const QByteArray basic = "Basic " + QByteArray("ada:secret").toBase64();
        QVERIFY(http.captured.contains("Authorization: " + basic));
        QVERIFY(!http.captured.contains("bm9wZTp5ZXQ="));
    }

    void disabledHeaderIsNotSent() {
        LocalHttp http;
        QVERIFY(http.server.isListening());
        QTemporaryDir dir;
        Backend backend(dir.filePath("collection.json"));
        backend.addRequest();
        backend.setUrl(http.url("/plain"));
        backend.headers()->add("X-Skip", "nope");
        backend.headers()->setIncluded(backend.headers()->rowCount() - 1, false);
        backend.send();
        QTRY_VERIFY(backend.hasResponse());
        QVERIFY(!http.captured.contains("X-Skip"));
    }

    void networkErrorIsReported() {
        QTcpServer closed;
        QVERIFY(closed.listen(QHostAddress::LocalHost, 0));
        const int port = closed.serverPort();
        closed.close();
        QTemporaryDir dir;
        Backend backend(dir.filePath("collection.json"));
        backend.addRequest();
        backend.setUrl(QString("http://127.0.0.1:%1/").arg(port));
        backend.send();
        QTRY_COMPARE(backend.errorCode(), QString("network"));
        QVERIFY(!backend.errorDetail().isEmpty());
        QVERIFY(!backend.hasResponse());
    }

    void timeoutAborts() {
        LocalHttp http;
        QVERIFY(http.server.isListening());
        http.respond = false;
        QTemporaryDir dir;
        Backend backend(dir.filePath("collection.json"));
        backend.setTimeoutMs(200);
        backend.addRequest();
        backend.setUrl(http.url("/slow"));
        backend.send();
        QVERIFY(backend.busy());
        QTRY_COMPARE(backend.errorCode(), QString("timeout"));
        QVERIFY(!backend.busy());
    }

    void httpErrorStillShowsTheBody() {
        LocalHttp http;
        QVERIFY(http.server.isListening());
        http.status = 404;
        http.payload = "{\"error\":\"missing\"}";
        QTemporaryDir dir;
        Backend backend(dir.filePath("collection.json"));
        backend.addRequest();
        backend.setUrl(http.url("/missing"));
        backend.send();
        QTRY_COMPARE(backend.status(), 404);
        QCOMPARE(backend.statusText(), QString("Not Found"));
        QVERIFY(backend.responseBody().contains("missing"));
        QCOMPARE(backend.errorCode(), QString());
    }

    void saveAndReloadRoundTrips() {
        QTemporaryDir dir;
        const QString path = dir.filePath("collection.json");
        {
            Backend backend(path);
            backend.addRequest();
            backend.setName("List");
            backend.setMethod("PUT");
            backend.setUrl("https://example.com/a?x=1");
            backend.setBody("{\"a\":1}");
            backend.setContentType("application/json");
            backend.setAuth("bearer");
            backend.setToken("sekrit");
            backend.variables()->add("host", "example.com");
            QVERIFY(backend.saveNow());
        }
        Backend again(path);
        QCOMPARE(again.requestCount(), 1);
        QCOMPARE(again.name(), QString("List"));
        QCOMPARE(again.method(), QString("PUT"));
        QCOMPARE(again.url(), QString("https://example.com/a?x=1"));
        QCOMPARE(again.body(), QString("{\"a\":1}"));
        QCOMPARE(again.contentType(), QString("application/json"));
        QCOMPARE(again.auth(), QString("bearer"));
        QCOMPARE(again.token(), QString("sekrit"));
        QCOMPARE(again.variables()->rowCount(), 1);
        QCOMPARE(pair(again.variables(), 0, PairModel::KeyRole), QString("host"));
        QCOMPARE(again.params()->rowCount(), 1);
    }

    void corruptCollectionIsNotOverwritten() {
        QTemporaryDir dir;
        const QString path = dir.filePath("collection.json");
        QVERIFY(write(path, "{"));
        Backend backend(path);
        QVERIFY(backend.saveFailed());
        QVERIFY(!backend.saveNow());
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), QByteArray("{"));
    }

    void duplicateAndDelete() {
        QTemporaryDir dir;
        Backend backend(dir.filePath("collection.json"));
        backend.addRequest();
        backend.setName("A");
        backend.addRequest();
        backend.setName("B");
        backend.duplicateRequest();
        QCOMPARE(backend.requestCount(), 3);
        QCOMPARE(backend.name(), QString("B copy"));
        backend.deleteRequest();
        QCOMPARE(backend.requestCount(), 2);
        QCOMPARE(backend.name(), QString("B"));
        backend.deleteRequest();
        backend.deleteRequest();
        QCOMPARE(backend.requestCount(), 0);
        QCOMPARE(backend.currentIndex(), -1);
    }

    void themeFallsBack() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#FFD60A"));
        QCOMPARE(theme.accentForeground(), QColor("black"));
        QVERIFY(!theme.light());
        QCOMPARE(theme.radius(), 0);
        QCOMPARE(theme.textSize(), 12);
    }

    void themeReadsTextSize() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("theme"));
        QVERIFY(write(dir.filePath("theme/shell.toml"), "[font]\nbase-size = 16\n"));
        Theme theme(dir.path());
        QCOMPARE(theme.textSize(), 16);

        QVERIFY(write(dir.filePath("shell.toml"), "[other]\nbase-size = 9\n[font]\nbase-size = 18\n"));
        QTRY_COMPARE(theme.textSize(), 18);
    }

    void themeReadsThePalette() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("theme"));
        QVERIFY(write(dir.path() + "/theme/colors.toml", "mode = \"light\"\n"
                                                         "theme_type = \"dark\"\n"
                                                         "accent = \"#112233\"\n"
                                                         "bg = #fafafa # paper\n"
                                                         "foreground = '#202020'\n"
                                                         "color1 = \"#aa0000\"\n"));

        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#112233"));
        QCOMPARE(theme.accentForeground(), QColor("white"));
        QCOMPARE(theme.background(), QColor("#fafafa"));
        QCOMPARE(theme.foreground(), QColor("#202020"));
        QCOMPARE(theme.colors().value("red").value<QColor>(), QColor("#aa0000"));
        QVERIFY(theme.light());
    }

    void themeAsksHyprlandAgainOnlyWhenItReloads() {
        // The fake Hyprland lives outside the theme directory, whose changes
        // the Theme also follows.
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));

        // Once on start, and once more when the event socket connects.
        Theme theme(dir.path(), nullptr, command, events.fullServerName());
        QTRY_VERIFY(events.hasPendingConnections());
        QLocalSocket *hyprland = events.nextPendingConnection();
        QTRY_COMPARE(lines(hypr.filePath("calls")), 2);
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":10}"));
        QTest::qWait(300);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        // Events arrive in pieces; only a whole configreloaded line counts.
        hyprland->write("activewindow>>kitty,~\nconfigrel");
        hyprland->flush();
        QTest::qWait(100);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        hyprland->write("oaded>>\n");
        QTRY_COMPARE(theme.radius(), 10);
        QCOMPARE(lines(hypr.filePath("calls")), 3);
    }

    void themeReachesHyprlandOnceItListens() {
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        Theme theme(dir.path(), nullptr, command, hypr.filePath("events.sock"));
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":8}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));
        QTRY_VERIFY_WITH_TIMEOUT(events.hasPendingConnections(), 5000);
        QTRY_COMPARE(theme.radius(), 8);
    }

    void translatorFallsBackToEnglish() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("en"));
        QVERIFY(translator.translate("Main", "Save").isNull());
    }

    void translatorFollowsTheLanguageFile() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "pt-BR\n"));
        QVERIFY(write(dir.path() + "/pt.json", R"({"Save": "Guardar", "Open": "Abrir"})"));
        QVERIFY(write(dir.path() + "/pt-BR.json", R"({"Save": "Salvar"})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("pt-BR"));
        QCOMPARE(translator.translate("Main", "Save"), QString("Salvar"));
        QCOMPARE(translator.translate("Main", "Open"), QString("Abrir"));
        QVERIFY(translator.translate("Main", "Quit").isNull());
    }

    void translatorSeesAFirstPick() {
        // Before the first pick there is no ~/.config/omarchy to watch.
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/da.json", R"({"Save": "Gem"})"));
        Translator translator(dir.path() + "/omarchy/language", dir.path());
        QVERIFY(QDir(dir.path()).mkpath("omarchy"));
        QVERIFY(write(dir.path() + "/omarchy/language", "da\n"));
        QTRY_COMPARE(translator.translate("Main", "Save"), QString("Gem"));
    }

    void translatorPicksPluralForms() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "ru\n"));
        QVERIFY(write(dir.path() + "/en.json", R"({"%n clips": {"one": "%n clip", "other": "%n clips"},
                                                   "%n files": {"one": "%n file", "other": "%n files"}})"));
        QVERIFY(write(dir.path() + "/ru.json", R"({"%n clips": {"one": "%n клип", "few": "%n клипа", "many": "%n клипов", "other": "%n клипа"}})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 21), QString("%n клип"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 22), QString("%n клипа"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 25), QString("%n клипов"));
        // An untranslated counted string falls back to English, with English rules.
        QCOMPARE(translator.translate("Main", "%n files", nullptr, 21), QString("%n files"));
    }

    void englishCatalogListsEveryString() {
        // en.json is what translators work from: every text the sources
        // translate is in it, as itself or, when counted, as its English
        // plural forms, and nothing else is.
        const QString sources = QFileInfo(QFINDTESTDATA("../src/Main.qml")).absolutePath();
        QStringList problems;
        const QMap<QString, bool> used = translatables(sources, &problems);
        const QJsonObject english = readCatalog(sources + "/i18n/en.json");
        for (auto it = used.begin(); it != used.end(); ++it) {
            const QJsonValue value = english.value(it.key());
            if (value.isUndefined())
                problems << "missing from en.json: " + it.key();
            else if (it.value() && (value.toObject().keys() != QStringList{"one", "other"}
                                    || value.toObject().value("other").toString() != it.key()))
                problems << "counted, so needs its one and other forms: " + it.key();
            else if (!it.value() && value.toString() != it.key())
                problems << "should be itself: " + it.key();
        }
        for (const QString &key : english.keys())
            if (!used.contains(key))
                problems << "in en.json but no source translates it: " + key;
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void catalogsMatchTheEnglishOne() {
        // A catalog may lack a string (it shows in English meanwhile), but what
        // it has translates something in en.json, with the same placeholders,
        // and a counted string has every form its language uses.
        const QString folder = QFileInfo(QFINDTESTDATA("../src/i18n/en.json")).absolutePath();
        const QJsonObject english = readCatalog(folder + "/en.json");
        QStringList problems;
        for (const QFileInfo &file : QDir(folder).entryInfoList({"*.json"}, QDir::Files)) {
            const QString code = file.completeBaseName();
            const QJsonObject catalog = readCatalog(file.filePath());
            if (catalog.isEmpty())
                problems << code + ": not a JSON object, or empty";
            // Some languages reach a form only at a million ("many" in French).
            QSet<QString> categories{"other", Translator::pluralCategory(code, 1000000)};
            for (long long n = 0; n <= 1000; ++n)
                categories << Translator::pluralCategory(code, n);
            for (auto it = catalog.begin(); it != catalog.end(); ++it) {
                const QString where = code + ": " + it.key() + ": ";
                const QJsonValue source = english.value(it.key());
                if (source.isUndefined()) {
                    problems << where + "not in en.json";
                } else if (source.isString()) {
                    if (!it.value().isString() || it.value().toString().isEmpty())
                        problems << where + "needs a translation";
                    else if (placeholders(it.value().toString()) != placeholders(it.key()))
                        problems << where + "has other placeholders than the English";
                } else {
                    const QJsonObject forms = it.value().toObject();
                    const QStringList wanted = placeholders(source.toObject().value("other").toString());
                    for (const QString &category : categories)
                        if (forms.value(category).toString().isEmpty())
                            problems << where + "needs its " + category + " form";
                    // A form other than "other" may say its number in words.
                    for (auto form = forms.begin(); form != forms.end(); ++form) {
                        const QStringList has = placeholders(form.value().toString());
                        QStringList needed = wanted;
                        if (form.key() != "other")
                            needed.removeIf([&](const QString &p) { return p.endsWith('n') && !has.contains(p); });
                        if (has != needed)
                            problems << where + form.key() + " has other placeholders than the English";
                    }
                }
            }
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void treeShowsFoldersAndStepsThroughRequests() {
        QTemporaryDir dir;
        Translator translator(dir.filePath("language"));
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        Backend backend(dir.filePath("collection.json"));
        backend.addRequest();
        backend.setName("Loose");
        const QString folder = backend.addFolder("Users");
        backend.openFolder(folder);
        backend.addRequest();
        backend.setName("Inside");
        backend.setCurrentIndex(0);

        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));

        // The folder, the request inside it, then the one with no folder.
        auto *list = item(window->contentItem(), "requestList");
        QVERIFY(list);
        QTRY_COMPARE(list->property("count").toInt(), 3);
        auto *folderRow = item(list, "folderRow");
        QVERIFY(folderRow);

        // Ctrl+Up walks the rows that show, across folders.
        QCOMPARE(backend.currentIndex(), 0);
        QTest::keyClick(window, Qt::Key_Up, Qt::ControlModifier);
        QCOMPARE(backend.currentIndex(), 1);
        QCOMPARE(backend.name(), QString("Inside"));
        QTest::keyClick(window, Qt::Key_Down, Qt::ControlModifier);
        QCOMPARE(backend.name(), QString("Loose"));

        // A click folds the folder, and its request leaves the list.
        const QPoint at = folderRow->mapToScene(QPointF(40, folderRow->height() / 2)).toPoint();
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, at);
        QTRY_COMPARE(list->property("count").toInt(), 2);
        QCOMPARE(backend.currentFolderId(), folder);
        QCOMPARE(backend.requestCount(), 2);

        // A click on a request opens it.
        auto *requestRow = item(list, "requestRow");
        QVERIFY(requestRow);
        backend.setCurrentIndex(1);
        const QPoint row = requestRow->mapToScene(QPointF(60, requestRow->height() / 2)).toPoint();
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, row);
        QCOMPARE(backend.name(), QString("Loose"));

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }

    void windowLoadsAndAnswersTheKeyboard() {
        // A temp language, theme, and collection, so the test never depends on
        // the desktop's and never writes the user's saved requests.
        LocalHttp http;
        QVERIFY(http.server.isListening());
        http.payload = "{\"name\":\"Ada\"}";
        QTemporaryDir dir;
        Translator translator(dir.filePath("language"));
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        Backend backend(dir.filePath("collection.json"));

        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));

        auto *empty = item(window->contentItem(), "emptyHint");
        QVERIFY(empty);
        QVERIFY(empty->isVisible());

        QTest::keyClick(window, Qt::Key_N, Qt::ControlModifier);
        QCOMPARE(backend.requestCount(), 1);
        QVERIFY(!empty->isVisible());

        // The caption reads on the accent: black on the fallback yellow.
        auto *button = item(window->contentItem(), "sendButton");
        QVERIFY(button);
        QCOMPARE(button->property("contentItem").value<QQuickItem *>()->property("color").value<QColor>(),
                 theme.accentForeground());

        auto *menuButton = item(window->contentItem(), "menuButton");
        QVERIFY(menuButton);
        QVERIFY(menuButton->isVisible());

        auto *help = window->findChild<QObject *>("help");
        QVERIFY(help);
        QTest::keyClick(window, Qt::Key_F1);
        QTRY_VERIFY(help->property("opened").toBool());
        QTRY_VERIFY(help->property("height").toDouble() > 0);
        QTRY_VERIFY(help->property("height").toDouble() <= window->height() - 32);
        // A Material popup animates out: `opened` drops at once, `visible` after.
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!help->property("visible").toBool());

        backend.setUrl(http.url("/hello"));
        QTest::keyClick(window, Qt::Key_Return, Qt::ControlModifier);
        QTRY_COMPARE(backend.status(), 200);
        auto *status = item(window->contentItem(), "responseStatus");
        QVERIFY(status);
        QCOMPARE(status->property("text").toString(), QString("200"));
        auto *body = item(window->contentItem(), "responseBody");
        QVERIFY(body);
        QVERIFY(body->property("text").toString().contains("Ada"));

        auto *deleteDialog = window->findChild<QObject *>("deleteDialog");
        QVERIFY(deleteDialog);
        QTest::keyClick(window, Qt::Key_Backspace, Qt::ControlModifier | Qt::ShiftModifier);
        QTRY_VERIFY(deleteDialog->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!deleteDialog->property("visible").toBool());
        QCOMPARE(backend.requestCount(), 1);

        // A directory that cannot hold the temp file fails the save, and
        // dismissing the question keeps the window open.
        QVERIFY(QFile::setPermissions(dir.path(), QFileDevice::ReadOwner | QFileDevice::ExeOwner));
        QVERIFY(!backend.saveNow());
        auto *quitDialog = window->findChild<QObject *>("quitDialog");
        QVERIFY(quitDialog);
        QTest::keyClick(window, Qt::Key_Q, Qt::ControlModifier);
        QTRY_VERIFY(quitDialog->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!quitDialog->property("visible").toBool());
        QVERIFY(QFile::setPermissions(dir.path(), QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner));

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }
};

QTEST_MAIN(OmapiTests)
#include "omapi_tests.moc"
