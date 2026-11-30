#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtTest>

#include "docs.h"
#include "environments.h"
#include "folders.h"
#include "history.h"
#include "postman.h"

namespace {

CollectionNode requestNode(const QString &id, const QString &name, const QString &method, const QString &url) {
    CollectionNode node;
    node.id = id;
    node.name = name;
    node.request.id = id;
    node.request.name = name;
    node.request.method = method;
    node.request.url = url;
    return node;
}

} // namespace

class CollectionModule : public QObject {
    Q_OBJECT

private slots:
    void flattenFolderWithTwoRequests() {
        CollectionNode folder;
        folder.id = QStringLiteral("users");
        folder.name = QStringLiteral("Users");
        folder.folder = true;
        folder.children = {requestNode(QStringLiteral("list"), QStringLiteral("List"), QStringLiteral("GET"),
                                       QStringLiteral("https://example.com/users")),
                           requestNode({}, QStringLiteral("Create"), QStringLiteral("POST"),
                                       QStringLiteral("https://example.com/users"))};

        // A nested request keeps its own name. It is not "Users / Nested / Inner".
        CollectionNode inner = requestNode(QStringLiteral("inner"), QStringLiteral("Inner"), QStringLiteral("DELETE"),
                                            QStringLiteral("https://example.com/users/1"));
        CollectionNode nested;
        nested.id = QStringLiteral("nested");
        nested.name = QStringLiteral("Nested");
        nested.folder = true;
        nested.children = {inner};
        folder.children.append(nested);

        const QVector<Request> flat = flatten({folder});
        QCOMPARE(flat.size(), 3);
        QCOMPARE(flat.at(0).name, QStringLiteral("List"));
        QCOMPARE(flat.at(0).method, QStringLiteral("GET"));
        QCOMPARE(flat.at(1).name, QStringLiteral("Create"));
        QCOMPARE(flat.at(1).id, QString());
        QCOMPARE(flat.at(2).name, QStringLiteral("Inner"));
        QCOMPARE(flat.at(2).url, QStringLiteral("https://example.com/users/1"));

        QVector<CollectionNode> roots{folder};
        CollectionNode *found = findById(roots, QStringLiteral("inner"));
        QVERIFY(found);
        QCOMPARE(found->request.method, QStringLiteral("DELETE"));
        QVERIFY(findById(roots, QStringLiteral("users"))->folder);
        QVERIFY(!findById(roots, QStringLiteral("missing")));

        // Depth-first visits the parent before its child, so a shared id is the parent.
        CollectionNode child;
        child.id = QStringLiteral("same");
        child.request.name = QStringLiteral("child");
        CollectionNode parent;
        parent.id = QStringLiteral("same");
        parent.folder = true;
        parent.children = {child};
        QVector<CollectionNode> shared{parent};
        QVERIFY(findById(shared, QStringLiteral("same"))->folder);
    }

    void substituteActiveOverGlobalAndMissing() {
        Environment dev;
        dev.id = QStringLiteral("dev");
        dev.variables = {{QStringLiteral("host"), QStringLiteral("https://dev.example"), true},
                         {QStringLiteral("token"), QStringLiteral("disabled-token"), false},
                         {QStringLiteral("nested"), QStringLiteral("{{nope}}"), true}};
        Environment prod;
        prod.id = QStringLiteral("prod");
        prod.variables = {{QStringLiteral("host"), QStringLiteral("https://prod.example"), true}};
        const QVector<Pair> globals = {{QStringLiteral("host"), QStringLiteral("https://global.example"), true},
                                       {QStringLiteral("token"), QStringLiteral("global-token"), true},
                                       {QStringLiteral("spaced"), QStringLiteral("ok"), true}};

        QStringList missing;
        const QString out = substituteScoped(QStringLiteral("{{host}}|{{token}}|{{ spaced }}|{{nope}}|{{nested}}"),
                                              {dev, prod}, QStringLiteral("dev"), globals, &missing);
        QCOMPARE(out, QStringLiteral("https://dev.example|global-token|ok|{{nope}}|{{nope}}"));
        QCOMPARE(missing, QStringList({QStringLiteral("nope")}));

        // A null list is the caller's way to say it does not care which names were missing.
        QCOMPARE(substituteScoped(QStringLiteral("pre {{host"), {}, {}, {}, nullptr), QStringLiteral("pre {{host"));
    }

    void importPostmanFolderAndBearerThenExportContainsUrl() {
        const QString url = QStringLiteral("https://example.com/v1/me");
        QJsonObject collection;
        {
        QJsonObject token;
        token.insert(QStringLiteral("key"), QStringLiteral("token"));
        token.insert(QStringLiteral("value"), QStringLiteral("sekrit"));
        token.insert(QStringLiteral("type"), QStringLiteral("string"));
        QJsonObject auth;
        auth.insert(QStringLiteral("type"), QStringLiteral("bearer"));
        auth.insert(QStringLiteral("bearer"), QJsonArray{token});
        QJsonObject header;
        header.insert(QStringLiteral("key"), QStringLiteral("Accept"));
        header.insert(QStringLiteral("value"), QStringLiteral("application/json"));
        QJsonObject body;
        body.insert(QStringLiteral("mode"), QStringLiteral("raw"));
        body.insert(QStringLiteral("raw"), QStringLiteral("{\"id\":1}"));
        QJsonObject request;
        request.insert(QStringLiteral("method"), QStringLiteral("GET"));
        request.insert(QStringLiteral("header"), QJsonArray{header});
        request.insert(QStringLiteral("url"), QJsonObject{{QStringLiteral("raw"), url}});
        request.insert(QStringLiteral("body"), body);
        request.insert(QStringLiteral("auth"), auth);
        QJsonObject me;
        me.insert(QStringLiteral("name"), QStringLiteral("Me"));
        me.insert(QStringLiteral("request"), request);
        me.insert(QStringLiteral("event"), QJsonArray{QJsonObject{{QStringLiteral("listen"), QStringLiteral("test")}}});
        me.insert(QStringLiteral("protocolProfileBehavior"), QJsonObject{{QStringLiteral("disableBodyPruning"), true}});
        QJsonObject account;
        account.insert(QStringLiteral("name"), QStringLiteral("Account"));
        account.insert(QStringLiteral("item"), QJsonArray{me});
        QJsonObject info;
        info.insert(QStringLiteral("name"), QStringLiteral("Users"));
        info.insert(QStringLiteral("schema"),
                    QStringLiteral("https://schema.getpostman.com/json/collection/v2.1.0/collection.json"));
        QJsonObject host;
        host.insert(QStringLiteral("key"), QStringLiteral("host"));
        host.insert(QStringLiteral("value"), QStringLiteral("https://example.com"));
        collection.insert(QStringLiteral("info"), info);
        collection.insert(QStringLiteral("item"), QJsonArray{account});
        collection.insert(QStringLiteral("event"),
                          QJsonArray{QJsonObject{{QStringLiteral("listen"), QStringLiteral("prerequest")}}});
        collection.insert(QStringLiteral("protocolProfileBehavior"), QJsonObject());
        collection.insert(QStringLiteral("variable"), QJsonArray{host});
        }

        const PostmanImport imported = importPostman(QJsonDocument(collection).toJson(QJsonDocument::Compact));
        QVERIFY2(imported.error.isEmpty(), qPrintable(imported.error));
        QCOMPARE(imported.items.size(), 1);
        QVERIFY(imported.items.at(0).folder);
        QCOMPARE(imported.items.at(0).name, QStringLiteral("Users"));
        QCOMPARE(imported.items.at(0).children.size(), 1);
        const CollectionNode &account = imported.items.at(0).children.at(0);
        QVERIFY(account.folder);
        QCOMPARE(account.name, QStringLiteral("Account"));
        QCOMPARE(account.children.size(), 1);
        const Request &request = account.children.at(0).request;
        QCOMPARE(request.name, QStringLiteral("Me"));
        QCOMPARE(request.method, QStringLiteral("GET"));
        QCOMPARE(request.url, url);
        QCOMPARE(request.auth, QStringLiteral("bearer"));
        QCOMPARE(request.token, QStringLiteral("sekrit"));
        QCOMPARE(request.body, QStringLiteral("{\"id\":1}"));
        QCOMPARE(request.headers.size(), 1);
        QCOMPARE(request.headers.at(0).key, QStringLiteral("Accept"));
        QCOMPARE(imported.variables.size(), 1);
        QCOMPARE(imported.variables.at(0).key, QStringLiteral("host"));

        const QByteArray exported = exportPostman(imported.items, imported.variables);
        QVERIFY2(exported.contains(url.toUtf8()), exported.constData());
        const QJsonObject again = QJsonDocument::fromJson(exported).object();
        QCOMPARE(again.value(QStringLiteral("info")).toObject().value(QStringLiteral("name")).toString(),
                 QStringLiteral("Omapi"));
        QCOMPARE(again.value(QStringLiteral("info")).toObject().value(QStringLiteral("schema")).toString(),
                 QStringLiteral("https://schema.getpostman.com/json/collection/v2.1.0/collection.json"));
        QVERIFY(again.value(QStringLiteral("item")).isArray());
    }

    void importPostmanReadsTheOtherShapes() {
        QJsonObject ping;
        ping.insert(QStringLiteral("name"), QStringLiteral("Ping"));
        ping.insert(QStringLiteral("request"), QStringLiteral("https://example.com/ping?q=1"));

        QJsonObject active;
        active.insert(QStringLiteral("key"), QStringLiteral("active"));
        active.insert(QStringLiteral("value"), QStringLiteral("true"));
        active.insert(QStringLiteral("disabled"), true);
        QJsonObject url;
        url.insert(QStringLiteral("protocol"), QStringLiteral("https"));
        url.insert(QStringLiteral("host"), QJsonArray{QStringLiteral("api"), QStringLiteral("example"), QStringLiteral("com")});
        url.insert(QStringLiteral("path"), QJsonArray{QStringLiteral("v1"), QStringLiteral("login")});
        url.insert(QStringLiteral("query"), QJsonArray{active});
        QJsonObject username;
        username.insert(QStringLiteral("key"), QStringLiteral("username"));
        username.insert(QStringLiteral("value"), QStringLiteral("ada"));
        QJsonObject password;
        password.insert(QStringLiteral("key"), QStringLiteral("password"));
        password.insert(QStringLiteral("value"), QStringLiteral("secret"));
        QJsonObject auth;
        auth.insert(QStringLiteral("type"), QStringLiteral("basic"));
        auth.insert(QStringLiteral("basic"), QJsonArray{username, password});
        QJsonObject loginRequest;
        loginRequest.insert(QStringLiteral("method"), QStringLiteral("post"));
        loginRequest.insert(QStringLiteral("header"), QStringLiteral("X-Trace: demo\nAccept: text/plain"));
        loginRequest.insert(QStringLiteral("url"), url);
        loginRequest.insert(QStringLiteral("auth"), auth);
        QJsonObject login;
        login.insert(QStringLiteral("name"), QStringLiteral("Login"));
        login.insert(QStringLiteral("request"), loginRequest);

        QJsonObject off;
        off.insert(QStringLiteral("key"), QStringLiteral("off"));
        off.insert(QStringLiteral("value"), QStringLiteral("no"));
        off.insert(QStringLiteral("disabled"), true);
        QJsonObject collection;
        collection.insert(QStringLiteral("info"), QJsonObject{{QStringLiteral("name"), QStringLiteral("Other")}});
        collection.insert(QStringLiteral("item"), QJsonArray{ping, login});
        collection.insert(QStringLiteral("variable"), QJsonArray{off});

        const PostmanImport imported = importPostman(QJsonDocument(collection).toJson(QJsonDocument::Compact));
        QVERIFY2(imported.error.isEmpty(), qPrintable(imported.error));
        const QVector<Request> flat = flatten(imported.items);
        QCOMPARE(flat.size(), 2);
        QCOMPARE(flat.at(0).url, QStringLiteral("https://example.com/ping?q=1"));
        QCOMPARE(flat.at(0).method, QStringLiteral("GET"));
        QCOMPARE(flat.at(0).params.size(), 1);
        QCOMPARE(flat.at(0).params.at(0).key, QStringLiteral("q"));
        QCOMPARE(flat.at(1).method, QStringLiteral("POST"));
        QCOMPARE(flat.at(1).url, QStringLiteral("https://api.example.com/v1/login"));
        QCOMPARE(flat.at(1).auth, QStringLiteral("basic"));
        QCOMPARE(flat.at(1).username, QStringLiteral("ada"));
        QCOMPARE(flat.at(1).password, QStringLiteral("secret"));
        QCOMPARE(flat.at(1).headers.size(), 2);
        QCOMPARE(flat.at(1).headers.at(0).key, QStringLiteral("X-Trace"));
        QCOMPARE(flat.at(1).params.size(), 1);
        QVERIFY(!flat.at(1).params.at(0).included);
        QCOMPARE(imported.variables.size(), 1);
        QVERIFY(!imported.variables.at(0).included);

        const PostmanImport broken = importPostman("{");
        QVERIFY(!broken.error.isEmpty());
        QVERIFY(broken.items.isEmpty());
        QVERIFY(!importPostman("[]").error.isEmpty());
    }

    void historyAppendAndRead() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("history.json"));
        QCOMPARE(readHistory(path).size(), 0);

        HistoryEntry first;
        first.id = QStringLiteral("h1");
        first.requestId = QStringLiteral("r1");
        first.method = QStringLiteral("POST");
        first.url = QStringLiteral("https://example.com/users");
        first.status = 201;
        first.elapsedMs = 42;
        first.sentAt = QStringLiteral("2026-12-01T12:00:00Z");
        first.error = QStringLiteral("nope");
        QVERIFY(appendHistory(path, first));

        HistoryEntry second;
        second.id = QStringLiteral("h2");
        second.method = QStringLiteral("GET");
        second.url = QStringLiteral("https://example.com/health");
        second.status = 200;
        second.elapsedMs = 5;
        QVERIFY(appendHistory(path, second));

        const QVector<HistoryEntry> entries = readHistory(path);
        QCOMPARE(entries.size(), 2);
        QCOMPARE(entries.at(0).id, QStringLiteral("h1"));
        QCOMPARE(entries.at(0).requestId, QStringLiteral("r1"));
        QCOMPARE(entries.at(0).method, QStringLiteral("POST"));
        QCOMPARE(entries.at(0).url, QStringLiteral("https://example.com/users"));
        QCOMPARE(entries.at(0).status, 201);
        QCOMPARE(entries.at(0).elapsedMs, 42);
        QCOMPARE(entries.at(0).sentAt, QStringLiteral("2026-12-01T12:00:00Z"));
        QCOMPARE(entries.at(0).error, QStringLiteral("nope"));
        QCOMPARE(entries.at(1).id, QStringLiteral("h2"));
        QCOMPARE(entries.at(1).url, QStringLiteral("https://example.com/health"));
    }

    void historyCapsAtTwoHundred() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("history.json"));
        for (int i = 0; i < 205; ++i) {
            HistoryEntry entry;
            entry.id = QString::number(i);
            QVERIFY(appendHistory(path, entry));
        }
        const QVector<HistoryEntry> entries = readHistory(path);
        QCOMPARE(entries.size(), 200);
        QCOMPARE(entries.first().id, QStringLiteral("5"));
        QCOMPARE(entries.last().id, QStringLiteral("204"));
    }

    void docsContainMethodAndUrl() {
        CollectionNode request = requestNode(QStringLiteral("list"), QStringLiteral("List"), QStringLiteral("GET"),
                                              QStringLiteral("https://example.com/users"));
        request.request.headers = {{QStringLiteral("Accept"), QStringLiteral("application/json"), true}};
        request.request.body = QStringLiteral("{\"name\":\"Ada\"}");

        CollectionNode folder;
        folder.folder = true;
        folder.name = QStringLiteral("Users");
        folder.children = {request};

        const QString markdown = collectionMarkdown({folder}, {{QStringLiteral("host"), QStringLiteral("https://api.example"), true}});
        QVERIFY(markdown.contains(QStringLiteral("# Users")));
        QVERIFY(markdown.contains(QStringLiteral("## List")));
        QVERIFY(markdown.contains(QStringLiteral("GET")));
        QVERIFY(markdown.contains(QStringLiteral("https://example.com/users")));
        QVERIFY(markdown.contains(QStringLiteral("Accept")));
        QVERIFY(markdown.contains(QStringLiteral("Ada")));
        QVERIFY(markdown.contains(QStringLiteral("host")));
        QVERIFY(!markdown.contains(QLatin1Char('<')));
    }
};

QTEST_MAIN(CollectionModule)
#include "module_collection.moc"
