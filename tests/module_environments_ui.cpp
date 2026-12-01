#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QtTest>

#include "backend.h"

namespace {

// A one-shot HTTP server on 127.0.0.1. Records the request and answers once
// the headers have arrived. A GET has no body, so the header break is enough.
class LocalHttp : public QObject {
public:
    QTcpServer server;
    QByteArray captured;

    LocalHttp() {
        server.listen(QHostAddress::LocalHost, 0);
        connect(&server, &QTcpServer::newConnection, this, [this] {
            while (server.hasPendingConnections())
                take(server.nextPendingConnection());
        });
    }

    QString url(const QString &path = "/") const {
        return QStringLiteral("http://127.0.0.1:%1%2").arg(server.serverPort()).arg(path);
    }

private:
    void take(QTcpSocket *sock) {
        connect(sock, &QTcpSocket::readyRead, sock, [this, sock] {
            if (sock->property("done").toBool())
                return;
            if (!sock->peek(sock->bytesAvailable()).contains("\r\n\r\n"))
                return;
            sock->setProperty("done", true);
            captured = sock->readAll();
            const QByteArray payload = "{\"ok\":true}";
            const QByteArray response = "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: "
                + QByteArray::number(payload.size()) + "\r\nConnection: close\r\n\r\n" + payload;
            sock->write(response);
            sock->disconnectFromHost();
        });
    }
};

bool writeFile(const QString &path, const QByteArray &bytes) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}

} // namespace

class EnvironmentsUi : public QObject {
    Q_OBJECT

private slots:
    void sendUsesActiveEnvironmentBeforeGlobals() {
        LocalHttp http;
        QVERIFY(http.server.isListening());
        QTemporaryDir dir;
        Backend backend(dir.filePath("collection.json"));
        backend.addRequest();
        backend.variables()->add(QStringLiteral("path"), QStringLiteral("from-global"));
        backend.variables()->add(QStringLiteral("token"), QStringLiteral("global-token"));
        backend.addEnvironment();
        backend.environmentVariables()->add(QStringLiteral("path"), QStringLiteral("from-env"));
        backend.headers()->add(QStringLiteral("X-Token"), QStringLiteral("{{token}}"));

        const QString typed = http.url(QStringLiteral("/{{path}}"));
        backend.setUrl(typed);
        backend.send();
        QTRY_VERIFY(backend.hasResponse());
        QVERIFY(http.captured.startsWith("GET /from-env HTTP/1.1"));
        QVERIFY(http.captured.contains("X-Token: global-token"));
        // Switching the environment does not rewrite the request text.
        QCOMPARE(backend.url(), typed);

        http.captured.clear();
        backend.setActiveEnvironmentIndex(0);
        QCOMPARE(backend.url(), typed);
        backend.send();
        QTRY_VERIFY(backend.hasResponse());
        QVERIFY(http.captured.startsWith("GET /from-global HTTP/1.1"));
    }

    void substitutePrefersActiveAndSkipsDisabled() {
        QTemporaryDir dir;
        Backend backend(dir.filePath("collection.json"));
        backend.variables()->add(QStringLiteral("host"), QStringLiteral("global.example"));
        backend.variables()->add(QStringLiteral("token"), QStringLiteral("global-token"));
        backend.addEnvironment();
        backend.setActiveEnvironmentName(QStringLiteral("Dev"));
        backend.environmentVariables()->add(QStringLiteral("host"), QStringLiteral("dev.example"));
        backend.environmentVariables()->add(QStringLiteral("token"), QStringLiteral("hidden"));
        backend.environmentVariables()->setIncluded(1, false);
        // The second environment is active and does not define host, so the
        // inactive Dev values are not a fallback.
        backend.addEnvironment();
        backend.setActiveEnvironmentName(QStringLiteral("Prod"));
        QCOMPARE(backend.activeEnvironmentIndex(), 2);

        QStringList missing;
        QCOMPARE(backend.substitute(QStringLiteral("{{host}}|{{token}}|{{nope}}"), &missing),
                 QStringLiteral("global.example|global-token|{{nope}}"));
        QCOMPARE(missing, QStringList({QStringLiteral("nope")}));

        backend.setActiveEnvironmentIndex(1);
        missing.clear();
        QCOMPARE(backend.substitute(QStringLiteral("{{host}}|{{token}}"), &missing),
                 QStringLiteral("dev.example|global-token"));
        QVERIFY(missing.isEmpty());

        // A value is inserted as text. {{token}} inside it is not expanded.
        backend.environmentVariables()->setValue(0, QStringLiteral("{{token}}"));
        QCOMPARE(backend.substitute(QStringLiteral("{{host}}"), nullptr), QStringLiteral("{{token}}"));

        backend.setActiveEnvironmentIndex(0);
        QCOMPARE(backend.substitute(QStringLiteral("{{host}}"), nullptr), QStringLiteral("global.example"));
    }

    void missingActiveEnvironmentKeyUsesGlobals() {
        QTemporaryDir dir;
        const QString path = dir.filePath("collection.json");
        QVERIFY(writeFile(path, R"({
            "version": 1,
            "variables": [{"key": "host", "value": "global.example", "on": true}],
            "environments": [{"id": "dev", "name": "Dev", "variables": [{"key": "host", "value": "dev.example", "on": true}]}],
            "requests": []
        })"));
        Backend backend(path);
        QCOMPARE(backend.environmentNames(), QStringList({QStringLiteral("Dev")}));
        QCOMPARE(backend.activeEnvironmentIndex(), 0);
        QCOMPARE(backend.substitute(QStringLiteral("{{host}}"), nullptr), QStringLiteral("global.example"));
    }

    void unknownActiveIdIsNone() {
        QTemporaryDir dir;
        const QString path = dir.filePath("collection.json");
        QVERIFY(writeFile(path, R"({
            "version": 1,
            "variables": [{"key": "host", "value": "global.example", "on": true}],
            "environments": [{"id": "dev", "name": "Dev", "variables": [{"key": "host", "value": "dev.example", "on": true}]}],
            "activeEnvironment": "missing",
            "requests": []
        })"));
        Backend backend(path);
        QCOMPARE(backend.activeEnvironmentIndex(), 0);
        QCOMPARE(backend.substitute(QStringLiteral("{{host}}"), nullptr), QStringLiteral("global.example"));
    }

    void environmentsRoundTripInTheCollection() {
        QTemporaryDir dir;
        const QString path = dir.filePath("collection.json");
        QString id;
        {
            Backend backend(path);
            backend.variables()->add(QStringLiteral("host"), QStringLiteral("global.example"));
            backend.addEnvironment();
            QCOMPARE(backend.environmentNames().at(0), QStringLiteral("New environment"));
            backend.addEnvironment();
            QCOMPARE(backend.environmentNames().at(1), QStringLiteral("New environment 2"));
            backend.setActiveEnvironmentName(QStringLiteral("Dev"));
            backend.environmentVariables()->add(QStringLiteral("host"), QStringLiteral("dev.example"));
            QVERIFY(backend.saveNow());
            QFile file(path);
            QVERIFY(file.open(QIODevice::ReadOnly));
            const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
            QVERIFY(root.contains(QStringLiteral("environments")));
            QVERIFY(root.contains(QStringLiteral("activeEnvironment")));
            const QJsonArray environments = root.value(QStringLiteral("environments")).toArray();
            QCOMPARE(environments.size(), 2);
            const QJsonObject dev = environments.at(1).toObject();
            QCOMPARE(dev.value(QStringLiteral("name")).toString(), QStringLiteral("Dev"));
            QCOMPARE(dev.value(QStringLiteral("id")).toString(), root.value(QStringLiteral("activeEnvironment")).toString());
            const QJsonObject variable = dev.value(QStringLiteral("variables")).toArray().at(0).toObject();
            QCOMPARE(variable.value(QStringLiteral("key")).toString(), QStringLiteral("host"));
            QCOMPARE(variable.value(QStringLiteral("value")).toString(), QStringLiteral("dev.example"));
            QCOMPARE(variable.value(QStringLiteral("on")).toBool(), true);
        }
        Backend again(path);
        QCOMPARE(again.activeEnvironmentIndex(), 2);
        QCOMPARE(again.substitute(QStringLiteral("{{host}}"), nullptr), QStringLiteral("dev.example"));
        QCOMPARE(again.environmentVariables()->rowCount(), 1);
        again.setActiveEnvironmentIndex(0);
        QVERIFY(again.saveNow());
        QFile cleared(path);
        QVERIFY(cleared.open(QIODevice::ReadOnly));
        const QJsonObject saved = QJsonDocument::fromJson(cleared.readAll()).object();
        QVERIFY(!saved.contains(QStringLiteral("activeEnvironment")));
        QCOMPARE(saved.value(QStringLiteral("environments")).toArray().size(), 2);
    }

    void unknownVariableStillBlocksWhenAnEnvironmentIsActive() {
        QTemporaryDir dir;
        Backend backend(dir.filePath("collection.json"));
        backend.addRequest();
        backend.addEnvironment();
        backend.environmentVariables()->add(QStringLiteral("host"), QStringLiteral("dev.example"));
        backend.setUrl(QStringLiteral("http://127.0.0.1:9/{{missing}}"));
        backend.send();
        QCOMPARE(backend.errorCode(), QStringLiteral("unknown-variable"));
        QCOMPARE(backend.errorDetail(), QStringLiteral("missing"));
        QVERIFY(!backend.busy());
    }
};

QTEST_MAIN(EnvironmentsUi)
#include "module_environments_ui.moc"
