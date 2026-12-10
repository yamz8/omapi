#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QUuid>
#include <QtTest>

#include "backend.h"
#include "history.h"
#include "theme.h"
#include "translator.h"

namespace {

QQuickItem *item(QQuickItem *from, const QString &name) {
    if (!from)
        return nullptr;
    for (QQuickItem *child : from->childItems()) {
        if (child->objectName() == name)
            return child;
        if (QQuickItem *found = item(child, name))
            return found;
    }
    return nullptr;
}

class LocalHttp : public QObject {
public:
    QTcpServer server;
    std::function<QByteArray(const QByteArray &)> respond;
    bool answer = true;

    LocalHttp() {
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
            if (!answer)
                return;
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

QVariantMap historyRow(const Backend &backend, int index) {
    return backend.history().at(index).toMap();
}

QString requestId(const QString &collectionPath) {
    QFile file(collectionPath);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    const QJsonArray requests = QJsonDocument::fromJson(file.readAll()).object().value(QStringLiteral("requests")).toArray();
    return requests.isEmpty() ? QString() : requests.at(0).toObject().value(QStringLiteral("id")).toString();
}

struct EnvGuard {
    QByteArray name;
    bool had = false;
    QByteArray old;
    EnvGuard(const char *key, const char *value) : name(key) {
        had = qEnvironmentVariableIsSet(key);
        if (had)
            old = qgetenv(key);
        qputenv(key, value);
    }
    ~EnvGuard() {
        if (had)
            qputenv(name, old);
        else
            qunsetenv(name);
    }
};

} // namespace

class HistoryUiTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() { QQuickStyle::setStyle("Material"); }

    void finishedSendAppendsBesideTheCollection() {
        LocalHttp http;
        QVERIFY(http.server.isListening());
        http.respond = [](const QByteArray &) {
            return httpResponse(200, "OK", "Content-Type: application/json\r\n", "{\"ok\":true}");
        };
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString collection = dir.filePath(QStringLiteral("collection.json"));
        Backend backend(collection);
        backend.addRequest();
        backend.setMethod(QStringLiteral("POST"));
        backend.setUrl(http.url("/v1/users"));
        backend.send();
        QTRY_VERIFY(backend.hasResponse());
        QVERIFY(backend.saveNow());

        const QString path = dir.filePath(QStringLiteral("history.json"));
        const QVector<HistoryEntry> stored = readHistory(path);
        QCOMPARE(stored.size(), 1);
        QCOMPARE(backend.history().size(), 1);
        const QVariantMap row = historyRow(backend, 0);
        const QString id = row.value(QStringLiteral("id")).toString();
        QVERIFY(!id.contains(QLatin1Char('{')));
        QCOMPARE(QUuid::fromString(id).toString(QUuid::WithoutBraces), id);
        QCOMPARE(row.value(QStringLiteral("requestId")).toString(), requestId(collection));
        QCOMPARE(row.value(QStringLiteral("method")).toString(), QStringLiteral("POST"));
        QCOMPARE(row.value(QStringLiteral("url")).toString(), backend.finalUrl());
        QVERIFY(row.value(QStringLiteral("url")).toString().contains(QStringLiteral("/v1/users")));
        QCOMPARE(row.value(QStringLiteral("status")).toInt(), 200);
        QCOMPARE(row.value(QStringLiteral("error")).toString(), QString());
        QVERIFY(row.value(QStringLiteral("elapsedMs")).toInt() >= 0);
        const QString sentAt = row.value(QStringLiteral("sentAt")).toString();
        QVERIFY(QRegularExpression(QStringLiteral("^\\d{4}-\\d{2}-\\d{2}T\\d{2}:\\d{2}:\\d{2}")).match(sentAt).hasMatch());
        const QDateTime when = QDateTime::fromString(sentAt, Qt::ISODate);
        QVERIFY(when.isValid());
        QVERIFY(qAbs(when.secsTo(QDateTime::currentDateTime())) < 120);
        QCOMPARE(stored.at(0).id, id);
        QCOMPARE(stored.at(0).url, backend.finalUrl());
    }

    void redirectIsOneEntryAtTheFinalUrl() {
        LocalHttp http;
        QVERIFY(http.server.isListening());
        http.respond = [](const QByteArray &request) {
            if (request.contains("GET /start "))
                return httpResponse(302, "Found", "Location: /landed\r\n", {});
            return httpResponse(200, "OK", "Content-Type: text/plain\r\n", "landed");
        };
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Backend backend(dir.filePath(QStringLiteral("collection.json")));
        backend.addRequest();
        backend.setUrl(http.url("/start"));
        backend.send();
        QTRY_VERIFY(backend.hasResponse());
        QCOMPARE(backend.status(), 200);
        QVERIFY(backend.finalUrl().contains(QStringLiteral("/landed")));
        QVERIFY(backend.url().contains(QStringLiteral("/start")));
        QCOMPARE(backend.history().size(), 1);
        QCOMPARE(historyRow(backend, 0).value(QStringLiteral("url")).toString(), backend.finalUrl());
        QCOMPARE(historyRow(backend, 0).value(QStringLiteral("status")).toInt(), 200);
        QCOMPARE(historyRow(backend, 0).value(QStringLiteral("error")).toString(), QString());
    }

    void failedSendKeepsTheRequestUrlAndError() {
        QTcpServer closed;
        QVERIFY(closed.listen(QHostAddress::LocalHost, 0));
        const int port = closed.serverPort();
        closed.close();
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Backend backend(dir.filePath(QStringLiteral("collection.json")));
        backend.addRequest();
        backend.variables()->add(QStringLiteral("host"), QStringLiteral("127.0.0.1"));
        const QString requestUrl = QStringLiteral("http://{{host}}:%1/missing").arg(port);
        backend.setUrl(requestUrl);
        backend.send();
        QTRY_COMPARE(backend.errorCode(), QStringLiteral("network"));
        QCOMPARE(backend.history().size(), 1);
        const QVariantMap row = historyRow(backend, 0);
        QCOMPARE(row.value(QStringLiteral("url")).toString(), requestUrl);
        QCOMPARE(row.value(QStringLiteral("status")).toInt(), 0);
        QCOMPARE(row.value(QStringLiteral("method")).toString(), QStringLiteral("GET"));
        QVERIFY(!row.value(QStringLiteral("error")).toString().isEmpty());
        QCOMPARE(readHistory(dir.filePath(QStringLiteral("history.json"))).size(), 1);
    }

    void cancelAndValidationDoNotRecord() {
        LocalHttp http;
        QVERIFY(http.server.isListening());
        http.answer = false;
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Backend backend(dir.filePath(QStringLiteral("collection.json")));
        backend.addRequest();
        backend.send();
        QCOMPARE(backend.errorCode(), QStringLiteral("empty-url"));
        QCOMPARE(backend.history().size(), 0);

        backend.setTimeoutMs(5000);
        backend.setUrl(http.url("/slow"));
        backend.send();
        QVERIFY(backend.busy());
        backend.cancel();
        QVERIFY(!backend.busy());
        QTest::qWait(100);
        QCOMPARE(backend.history().size(), 0);
        QVERIFY(!QFile::exists(dir.filePath(QStringLiteral("history.json"))));
    }

    void lookHarnessDoesNotReadOrWriteHistory() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        HistoryEntry planted;
        planted.id = QStringLiteral("planted");
        planted.url = QStringLiteral("https://example.com/secret");
        planted.method = QStringLiteral("GET");
        QVERIFY(appendHistory(dir.filePath(QStringLiteral("history.json")), planted));

        EnvGuard shot("OMARCHY_LOOK_SCREENSHOT", "1");
        Backend backend(dir.filePath(QStringLiteral("collection.json")));
        // The picture shows made-up sends, never the ones on disk.
        const int shown = backend.history().size();
        QVERIFY(shown > 0);
        for (const QVariant &row : backend.history())
            QVERIFY(!row.toMap().value(QStringLiteral("url")).toString().contains(QStringLiteral("secret")));
        backend.setTimeoutMs(300);
        backend.setUrl(QStringLiteral("http://127.0.0.1:9/look"));
        backend.send();
        QTRY_VERIFY(!backend.busy());
        QCOMPARE(backend.history().size(), shown);
        const QVector<HistoryEntry> stored = readHistory(dir.filePath(QStringLiteral("history.json")));
        QCOMPARE(stored.size(), 1);
        QCOMPARE(stored.at(0).id, QStringLiteral("planted"));
    }

    void historyLoadsOnStartupAndClears() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("history.json"));
        HistoryEntry older;
        older.id = QStringLiteral("older");
        older.method = QStringLiteral("GET");
        older.url = QStringLiteral("https://example.com/older");
        older.status = 200;
        older.sentAt = QStringLiteral("2026-12-01T01:00:00");
        HistoryEntry newer;
        newer.id = QStringLiteral("newer");
        newer.method = QStringLiteral("DELETE");
        newer.url = QStringLiteral("https://example.com/newer");
        newer.status = 204;
        newer.error = QStringLiteral("gone");
        QVERIFY(appendHistory(path, older));
        QVERIFY(appendHistory(path, newer));

        Backend backend(dir.filePath(QStringLiteral("collection.json")));
        QCOMPARE(backend.history().size(), 2);
        QCOMPARE(historyRow(backend, 0).value(QStringLiteral("id")).toString(), QStringLiteral("older"));
        QCOMPARE(historyRow(backend, 1).value(QStringLiteral("url")).toString(), QStringLiteral("https://example.com/newer"));
        QCOMPARE(historyRow(backend, 1).value(QStringLiteral("error")).toString(), QStringLiteral("gone"));

        backend.clearHistory();
        QCOMPARE(backend.history().size(), 0);
        QCOMPARE(readHistory(path).size(), 0);

        backend.addRequest();
        backend.setUrl(QStringLiteral("ftp://example.com/nope"));
        backend.send();
        QCOMPARE(backend.errorCode(), QStringLiteral("bad-url"));
        QCOMPARE(backend.history().size(), 0);
    }

    void paneOpensWithShortcutAndClickCopiesUrl() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString olderUrl = QStringLiteral("https://example.com/older");
        const QString newerUrl = QStringLiteral("https://example.com/newer");
        HistoryEntry older;
        older.id = QStringLiteral("older");
        older.method = QStringLiteral("PUT");
        older.url = olderUrl;
        older.status = 200;
        older.sentAt = QStringLiteral("2026-12-01T01:00:00");
        HistoryEntry newer;
        newer.id = QStringLiteral("newer");
        newer.method = QStringLiteral("POST");
        newer.url = newerUrl;
        newer.status = 201;
        newer.sentAt = QStringLiteral("2026-12-01T02:00:00");
        QVERIFY(appendHistory(dir.filePath(QStringLiteral("history.json")), older));
        QVERIFY(appendHistory(dir.filePath(QStringLiteral("history.json")), newer));

        QString qmlPath = QFINDTESTDATA("../src/Main.qml");
        if (qmlPath.isEmpty())
            qmlPath = QFileInfo(QStringLiteral("../src/Main.qml")).absoluteFilePath();
        QVERIFY2(QFile::exists(qmlPath), qPrintable(qmlPath));
        const QString sources = QFileInfo(qmlPath).absolutePath();

        // Module tests do not link the resources, so the window and catalogs
        // are read from the source tree. The app itself still loads qrc:/.
        Translator translator(dir.filePath(QStringLiteral("language")), sources + QStringLiteral("/i18n"));
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        Backend backend(dir.filePath(QStringLiteral("collection.json")));
        QCOMPARE(backend.history().size(), 2);

        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const QQmlError &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty(QStringLiteral("translator"), &translator);
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        engine.rootContext()->setContextProperty(QStringLiteral("backend"), &backend);
        engine.load(QUrl::fromLocalFile(qmlPath));
        QVERIFY2(!engine.rootObjects().isEmpty(), qPrintable(warnings.join('\n')));
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));

        bool listed = false;
        const QVariantList shortcuts = window->property("shortcuts").toList();
        for (const QVariant &entry : shortcuts) {
            if (entry.toMap().value(QStringLiteral("keys")).toString().contains(QStringLiteral("Ctrl+Shift+H")))
                listed = true;
        }
        QVERIFY(listed);

        auto *pane = window->findChild<QObject *>(QStringLiteral("historyPane"));
        QVERIFY(pane);
        QTest::keyClick(window, Qt::Key_H, Qt::ControlModifier | Qt::ShiftModifier);
        QTRY_VERIFY(pane->property("opened").toBool());

        auto *content = pane->property("contentItem").value<QQuickItem *>();
        QVERIFY(content);
        auto *empty = item(content, QStringLiteral("historyEmpty"));
        QVERIFY(empty);
        QVERIFY(!empty->isVisible());
        QVERIFY(!empty->property("text").toString().isEmpty());

        QQuickItem *row = nullptr;
        QTRY_VERIFY((row = item(content, QStringLiteral("historyRow"))));
        QCOMPARE(row->property("entryUrl").toString(), newerUrl);
        QCOMPARE(row->property("entryMethod").toString(), QStringLiteral("POST"));
        QCOMPARE(row->property("entryStatus").toInt(), 201);

        // Nothing is selected, so the click must not invent or delete a request.
        const QPoint rowPos = row->mapToScene(QPointF(row->width() / 2, row->height() / 2)).toPoint();
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, rowPos);
        QCOMPARE(backend.requestCount(), 0);
        QCOMPARE(backend.history().size(), 2);

        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!pane->property("visible").toBool());

        QTest::keyClick(window, Qt::Key_N, Qt::ControlModifier);
        QCOMPARE(backend.requestCount(), 1);
        backend.setName(QStringLiteral("Kept"));
        QCOMPARE(backend.currentIndex(), 0);

        QTest::keyClick(window, Qt::Key_H, Qt::ControlModifier | Qt::ShiftModifier);
        QTRY_VERIFY(pane->property("opened").toBool());
        row = nullptr;
        QTRY_VERIFY((row = item(content, QStringLiteral("historyRow"))));
        const QPoint again = row->mapToScene(QPointF(row->width() / 2, row->height() / 2)).toPoint();
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, again);
        QCOMPARE(backend.requestCount(), 1);
        QCOMPARE(backend.currentIndex(), 0);
        QCOMPARE(backend.name(), QStringLiteral("Kept"));
        QCOMPARE(backend.method(), QStringLiteral("GET"));
        QCOMPARE(backend.url(), newerUrl);

        auto *clear = item(content, QStringLiteral("historyClear"));
        QVERIFY(clear);
        const QPoint clearPos = clear->mapToScene(QPointF(clear->width() / 2, clear->height() / 2)).toPoint();
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, clearPos);
        QTRY_COMPARE(backend.history().size(), 0);
        QVERIFY(empty->isVisible());
        QVERIFY(!empty->property("text").toString().isEmpty());
        QCOMPARE(readHistory(dir.filePath(QStringLiteral("history.json"))).size(), 0);
        QCOMPARE(backend.requestCount(), 1);

        QFile readme(QFINDTESTDATA("../README.md"));
        QVERIFY(readme.open(QIODevice::ReadOnly));
        QVERIFY(QString::fromUtf8(readme.readAll()).contains(QStringLiteral("Ctrl+Shift+H")));

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }
};

QTEST_MAIN(HistoryUiTests)
#include "module_history_ui.moc"
