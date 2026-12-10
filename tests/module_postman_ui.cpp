#include <QDir>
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
#include <QTemporaryDir>
#include <QtTest>

#include "backend.h"
#include "docs.h"
#include "filepicker.h"
#include "folders.h"
#include "pairmodel.h"
#include "postman.h"
#include "theme.h"
#include "translator.h"

namespace {

bool writeFile(const QString &path, const QByteArray &contents) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

QByteArray readFile(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

QString pair(const PairModel *model, int row, int role) {
    return model->data(model->index(row), role).toString();
}

QJsonObject collectionJson() {
    QJsonObject token{{QStringLiteral("key"), QStringLiteral("token")},
                      {QStringLiteral("value"), QStringLiteral("sekrit")},
                      {QStringLiteral("type"), QStringLiteral("string")}};
    QJsonObject auth{{QStringLiteral("type"), QStringLiteral("bearer")},
                     {QStringLiteral("bearer"), QJsonArray{token}}};
    QJsonObject meRequest{{QStringLiteral("method"), QStringLiteral("get")},
                          {QStringLiteral("url"), QStringLiteral("https://example.com/v1/me")},
                          {QStringLiteral("body"),
                           QJsonObject{{QStringLiteral("mode"), QStringLiteral("raw")},
                                       {QStringLiteral("raw"), QStringLiteral("{\"id\":1}")}}},
                          {QStringLiteral("auth"), auth}};
    QJsonObject me{{QStringLiteral("name"), QStringLiteral("Me")}, {QStringLiteral("request"), meRequest}};
    QJsonObject unnamed{{QStringLiteral("name"), QString()},
                        {QStringLiteral("request"), QStringLiteral("https://example.com/anon")}};
    QJsonObject account{{QStringLiteral("name"), QStringLiteral("Account")},
                        {QStringLiteral("item"), QJsonArray{me, unnamed}}};
    QJsonObject skipped{{QStringLiteral("name"), QStringLiteral("Skipped")},
                        {QStringLiteral("request"), QStringLiteral("https://example.com/skipped")}};
    QJsonObject blank{{QStringLiteral("name"), QString()}, {QStringLiteral("item"), QJsonArray{skipped}}};
    QJsonObject ping{{QStringLiteral("name"), QStringLiteral("Ping")},
                     {QStringLiteral("request"), QStringLiteral("https://example.com/ping")}};
    QJsonObject info{{QStringLiteral("name"), QStringLiteral("Users")},
                     {QStringLiteral("schema"),
                      QStringLiteral("https://schema.getpostman.com/json/collection/v2.1.0/collection.json")}};
    QJsonObject host{{QStringLiteral("key"), QStringLiteral("host")},
                     {QStringLiteral("value"), QStringLiteral("https://example.com")}};
    return {{QStringLiteral("info"), info},
            {QStringLiteral("item"), QJsonArray{ping, blank, account}},
            {QStringLiteral("variable"), QJsonArray{host}}};
}

QString sourceQml() {
    const QString beside = QCoreApplication::applicationDirPath() + QStringLiteral("/../src/Main.qml");
    if (QFile::exists(beside))
        return beside;
    return QFileInfo(__FILE__).absolutePath() + QStringLiteral("/../src/Main.qml");
}

QQuickItem *item(QQuickItem *from, const QString &name) {
    for (auto *child : from->childItems()) {
        if (child->objectName() == name)
            return child;
        if (auto *found = item(child, name))
            return found;
    }
    return nullptr;
}

} // namespace

// Answers the open and save dialogs the way a user would.
class FakePicker : public FilePicker {
public:
    QUrl answer;
    bool dismiss = false;
    bool fail = false;
    QStringList asked;

    void open(const QString &, const QString &, const QStringList &patterns) override {
        asked << "open " + patterns.join(' ');
        reply();
    }
    void save(const QString &, const QString &suggestedName, const QString &, const QStringList &patterns) override {
        asked << "save " + suggestedName + ' ' + patterns.join(' ');
        reply();
    }

private:
    void reply() {
        if (fail)
            emit failed("no portal");
        else if (!dismiss)
            emit selected(answer);
    }
};

class PostmanUiModule : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() { QQuickStyle::setStyle("Material"); }

    void importAddsAFolderAndKeepsWhatWasThere() {
        QTemporaryDir dir;
        const QString collection = dir.filePath("collection.json");
        const QString postman = dir.filePath("users.postman.json");
        QVERIFY(writeFile(postman, QJsonDocument(collectionJson()).toJson(QJsonDocument::Compact)));

        Backend backend(collection);
        backend.addRequest();
        backend.setName("Keep");
        backend.setUrl("https://old.example/keep");
        backend.variables()->add("old", "mine");
        backend.variables()->add("host", "https://mine.example");
        QVERIFY(backend.saveNow());

        QVERIFY(backend.importPostmanFile(postman));
        QCOMPARE(backend.errorCode(), QString());
        // What was saved is still there, and the collection is beside it in
        // folders: Users, the unnamed one, and Account.
        QCOMPARE(backend.requestCount(), 5);
        QCOMPARE(backend.folderCount(), 3);
        const QVariantList folders = backend.folders();
        QCOMPARE(folders.at(0).toMap().value("name").toString(), QString("Users"));
        QCOMPARE(folders.at(0).toMap().value("parentId").toString(), QString());
        QCOMPARE(folders.at(2).toMap().value("name").toString(), QString("Account"));
        QCOMPARE(folders.at(2).toMap().value("parentId").toString(), folders.at(0).toMap().value("id").toString());

        // The first imported request is open, in the collection's folder.
        QCOMPARE(backend.currentIndex(), 1);
        QCOMPARE(backend.name(), QString("Ping"));
        QCOMPARE(backend.url(), QString("https://example.com/ping"));
        QCOMPARE(backend.currentRequestFolderId(), folders.at(0).toMap().value("id").toString());
        backend.setCurrentIndex(0);
        QCOMPARE(backend.name(), QString("Keep"));
        backend.setCurrentIndex(2);
        QCOMPARE(backend.name(), QString("Skipped"));
        backend.setCurrentIndex(3);
        QCOMPARE(backend.name(), QString("Me"));
        QCOMPARE(backend.method(), QString("GET"));
        QCOMPARE(backend.url(), QString("https://example.com/v1/me"));
        QCOMPARE(backend.auth(), QString("bearer"));
        QCOMPARE(backend.token(), QString("sekrit"));
        QCOMPARE(backend.body(), QString("{\"id\":1}"));
        QCOMPARE(backend.currentRequestFolderId(), folders.at(2).toMap().value("id").toString());

        // A variable that was already set keeps its value.
        QCOMPARE(backend.variables()->rowCount(), 2);
        QCOMPARE(pair(backend.variables(), 1, PairModel::KeyRole), QString("host"));
        QCOMPARE(pair(backend.variables(), 1, PairModel::ValueRole), QString("https://mine.example"));

        Backend again(collection);
        QCOMPARE(again.requestCount(), 5);
        QCOMPARE(again.folderCount(), 3);
        again.setCurrentIndex(3);
        QCOMPARE(again.name(), QString("Me"));
        QCOMPARE(again.token(), QString("sekrit"));

        // A second import of the same file is a second copy, not a collision.
        QVERIFY(again.importPostmanFile(postman));
        QCOMPARE(again.requestCount(), 9);
        QCOMPARE(again.folderCount(), 6);
    }

    void everyBodyAndAuthSurvivesExportAndImport() {
        Request form;
        form.name = "Form";
        form.method = "POST";
        form.url = "https://example.com/form";
        form.bodyMode = "form";
        form.formFields = {{"name", "Ada", true}, {"skip", "me", false}};
        form.auth = "apikey";
        form.apiKeyName = "X-Api-Key";
        form.apiKeyValue = "k";
        form.apiKeyIn = "query";
        Request parts = form;
        parts.name = "Parts";
        parts.bodyMode = "multipart";
        parts.auth = "basic";
        parts.username = "ada";
        parts.password = "pw";
        Request query;
        query.name = "Query";
        query.method = "POST";
        query.url = "https://example.com/graphql";
        query.bodyMode = "graphql";
        query.body = "{ users { name } }";
        query.graphqlVariables = "{\"n\":1}";
        query.auth = "oauth";
        query.token = "t";
        query.oauthTokenUrl = "https://example.com/token";
        query.oauthClientId = "id";
        query.oauthClientSecret = "secret";
        query.oauthScope = "read";

        CollectionNode folder;
        folder.folder = true;
        folder.name = "Inside";
        for (const Request &request : {parts, query}) {
            CollectionNode node;
            node.name = request.name;
            node.request = request;
            folder.children.append(node);
        }
        CollectionNode loose;
        loose.name = form.name;
        loose.request = form;

        const PostmanImport back = importPostman(exportPostman({folder, loose}, {}));
        QCOMPARE(back.error, QString());
        const QVector<CollectionNode> top = back.items.at(0).children;
        QCOMPARE(top.size(), 2);
        QVERIFY(top.at(0).folder);
        QCOMPARE(top.at(0).name, QString("Inside"));
        const Request gotParts = top.at(0).children.at(0).request;
        QCOMPARE(gotParts.bodyMode, QString("multipart"));
        QCOMPARE(gotParts.formFields.size(), 2);
        QCOMPARE(gotParts.formFields.at(0).value, QString("Ada"));
        QVERIFY(!gotParts.formFields.at(1).included);
        QCOMPARE(gotParts.auth, QString("basic"));
        QCOMPARE(gotParts.password, QString("pw"));
        const Request gotQuery = top.at(0).children.at(1).request;
        QCOMPARE(gotQuery.bodyMode, QString("graphql"));
        QCOMPARE(gotQuery.body, query.body);
        QCOMPARE(gotQuery.graphqlVariables, query.graphqlVariables);
        QCOMPARE(gotQuery.auth, QString("oauth"));
        QCOMPARE(gotQuery.token, QString("t"));
        QCOMPARE(gotQuery.oauthTokenUrl, query.oauthTokenUrl);
        QCOMPARE(gotQuery.oauthClientId, QString("id"));
        QCOMPARE(gotQuery.oauthClientSecret, QString("secret"));
        QCOMPARE(gotQuery.oauthScope, QString("read"));
        const Request gotForm = top.at(1).request;
        QCOMPARE(gotForm.bodyMode, QString("form"));
        QCOMPARE(gotForm.formFields.at(0).key, QString("name"));
        QCOMPARE(gotForm.auth, QString("apikey"));
        QCOMPARE(gotForm.apiKeyName, QString("X-Api-Key"));
        QCOMPARE(gotForm.apiKeyValue, QString("k"));
        QCOMPARE(gotForm.apiKeyIn, QString("query"));
    }

    void authIsInheritedFromTheFolderAndTheCollection() {
        // Single quotes stand in for double ones: moc cannot read a raw string.
        const QByteArray json = QByteArray(
            "{'info': {'name': 'Inherit'},"
            " 'auth': {'type': 'bearer', 'bearer': [{'key': 'token', 'value': 'top'}]},"
            " 'item': ["
            "  {'name': 'Uses the collection', 'request': {'method': 'GET', 'url': 'https://example.com/a'}},"
            "  {'name': 'Folder', 'auth': {'type': 'basic', 'basic': [{'key': 'username', 'value': 'ada'}]},"
            "   'item': ["
            "    {'name': 'Uses the folder', 'request': {'method': 'GET', 'url': 'https://example.com/b'}},"
            "    {'name': 'Has none', 'request': {'method': 'GET', 'url': 'https://example.com/c',"
            "     'auth': {'type': 'noauth'}}}"
            "   ]}"
            " ]}").replace('\'', '"');
        const PostmanImport imported = importPostman(json);
        QCOMPARE(imported.error, QString());
        const QVector<CollectionNode> top = imported.items.at(0).children;
        QCOMPARE(top.at(0).request.auth, QString("bearer"));
        QCOMPARE(top.at(0).request.token, QString("top"));
        QCOMPARE(top.at(1).children.at(0).request.auth, QString("basic"));
        QCOMPARE(top.at(1).children.at(0).request.username, QString("ada"));
        QCOMPARE(top.at(1).children.at(1).request.auth, QString("none"));
    }

    void badFileSetsPostmanErrorAndLeavesTheCollection() {
        QTemporaryDir dir;
        const QString collection = dir.filePath("collection.json");
        Backend backend(collection);
        backend.addRequest();
        backend.setName("Keep");
        backend.variables()->add("old", "stay");
        QVERIFY(backend.saveNow());

        const QString broken = dir.filePath("broken.json");
        QVERIFY(writeFile(broken, "{"));
        QVERIFY(!backend.importPostmanFile(broken));
        QCOMPARE(backend.errorCode(), QString("postman"));
        QCOMPARE(backend.errorDetail(), importPostman("{").error);
        QCOMPARE(backend.requestCount(), 1);
        QCOMPARE(backend.name(), QString("Keep"));
        QCOMPARE(backend.variables()->rowCount(), 1);
        QVERIFY(readFile(collection).contains("Keep"));

        QVERIFY(!backend.importPostmanFile(dir.filePath("missing.json")));
        QCOMPARE(backend.errorCode(), QString("postman"));
        QVERIFY(!backend.errorDetail().isEmpty());
        QCOMPARE(backend.name(), QString("Keep"));
        QVERIFY(readFile(collection).contains("Keep"));
    }

    void exportWritesPostmanAndMarkdown() {
        QTemporaryDir dir;
        Backend backend(dir.filePath("collection.json"));
        backend.addRequest();
        backend.setName("List");
        backend.setMethod("POST");
        backend.setUrl("https://example.com/v1/users");
        backend.setBody("{\"name\":\"Ada\"}");
        backend.variables()->add("host", "https://example.com");
        const int header = backend.headers()->rowCount() - 1;
        backend.headers()->setValue(header, "application/xml");

        const QString postman = dir.filePath("out/omapi.postman.json");
        QVERIFY(backend.exportPostmanFile(postman));
        QCOMPARE(backend.errorCode(), QString());
        const QJsonObject root = QJsonDocument::fromJson(readFile(postman)).object();
        QCOMPARE(root.value("info").toObject().value("name").toString(), QString("Omapi"));
        QCOMPARE(root.value("info").toObject().value("schema").toString(),
                 QString("https://schema.getpostman.com/json/collection/v2.1.0/collection.json"));
        const QJsonArray items = root.value("item").toArray();
        QCOMPARE(items.size(), 1);
        const QJsonObject item = items.at(0).toObject();
        QVERIFY(item.contains("request"));
        QVERIFY(!item.value("item").isArray());
        QCOMPARE(item.value("name").toString(), QString("List"));
        const QJsonObject request = item.value("request").toObject();
        QCOMPARE(request.value("method").toString(), QString("POST"));
        QVERIFY(request.value("url").toObject().value("raw").toString().contains("https://example.com/v1/users"));
        QVERIFY(readFile(postman).contains("application/xml"));
        QVERIFY(readFile(postman).contains("Ada"));
        QCOMPARE(root.value("variable").toArray().at(0).toObject().value("key").toString(), QString("host"));

        Backend round(dir.filePath("round.json"));
        round.addRequest();
        round.setName("Old");
        QVERIFY(round.importPostmanFile(postman));
        QCOMPARE(round.requestCount(), 2);
        QCOMPARE(round.currentFolderName(), QString("Omapi"));
        QCOMPARE(round.name(), QString("List"));
        QCOMPARE(round.method(), QString("POST"));
        QCOMPARE(round.url(), QString("https://example.com/v1/users"));
        QCOMPARE(round.body(), QString("{\"name\":\"Ada\"}"));
        QCOMPARE(pair(round.variables(), 0, PairModel::KeyRole), QString("host"));

        const QString markdown = dir.filePath("out/omapi.md");
        QVERIFY(backend.exportDocsFile(markdown));
        CollectionNode node;
        node.folder = false;
        node.name = backend.name();
        node.request = Request();
        node.request.name = backend.name();
        node.request.method = backend.method();
        node.request.url = backend.url();
        node.request.body = backend.body();
        node.request.headers = backend.headers()->pairs();
        node.request.params = backend.params()->pairs();
        const QString expected = collectionMarkdown({node}, backend.variables()->pairs());
        QCOMPARE(QString::fromUtf8(readFile(markdown)), expected);
        QVERIFY(expected.contains("POST"));
        QVERIFY(expected.contains("https://example.com/v1/users"));
        QVERIFY(expected.contains("host"));
    }

    void exportFailureDoesNotReplaceAnExistingFile() {
        QTemporaryDir dir;
        Backend backend(dir.filePath("collection.json"));
        backend.addRequest();
        backend.setName("List");
        backend.setUrl("https://example.com/list");

        const QString blocked = dir.filePath("blocked");
        QVERIFY(writeFile(blocked, "keep"));
        QVERIFY(!backend.exportPostmanFile(blocked + "/out.json"));
        QCOMPARE(backend.errorCode(), QString("export"));
        QVERIFY(!backend.errorDetail().isEmpty());
        QCOMPARE(readFile(blocked), QByteArray("keep"));
        QVERIFY(!QFile::exists(blocked + "/out.json"));

        const QString docs = dir.filePath("docs.md");
        QVERIFY(writeFile(docs, "keep"));
        QVERIFY(QFile::setPermissions(dir.path(), QFileDevice::ReadOwner | QFileDevice::ExeOwner));
        QVERIFY(!backend.exportDocsFile(docs));
        QVERIFY(QFile::setPermissions(dir.path(),
                                      QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner));
        QCOMPARE(backend.errorCode(), QString("export"));
        QCOMPARE(readFile(docs), QByteArray("keep"));

        QVERIFY(backend.exportPostmanFile(dir.filePath("ok.json")));
        QCOMPARE(backend.errorCode(), QString());
    }

    void shortcutsAskForAFileAndADismissedDialogDoesNothing() {
        QTemporaryDir dir;
        Translator translator(dir.filePath("language"));
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        Backend backend(dir.filePath("collection.json"));
        FakePicker picker;
        backend.setFilePicker(&picker);
        const QString postman = dir.filePath("users.postman.json");
        QVERIFY(writeFile(postman, QJsonDocument(collectionJson()).toJson(QJsonDocument::Compact)));

        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl::fromLocalFile(sourceQml()));
        QVERIFY2(!engine.rootObjects().isEmpty(), qPrintable(warnings.join('\n')));
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));

        QStringList actions;
        const QVariantList rows = window->property("shortcuts").toList();
        for (const QVariant &row : rows) {
            const QVariantMap map = row.toMap();
            actions << map.value(QStringLiteral("keys")).toString() + QLatin1Char('=')
                           + map.value(QStringLiteral("action")).toString();
        }
        const QString listed = actions.join('\n');
        QVERIFY2(listed.contains("Ctrl+Shift+O"), qPrintable(listed));
        QVERIFY(listed.contains("Ctrl+Shift+P"));
        QVERIFY(listed.contains("Ctrl+Shift+K"));
        QVERIFY(listed.contains("Import a Postman collection"));
        QVERIFY(listed.contains("Export a Postman collection"));
        QVERIFY(listed.contains("Export a Markdown document"));

        // Closing the dialog chooses nothing, and nothing happens.
        picker.dismiss = true;
        QTest::keyClick(window, Qt::Key_O, Qt::ControlModifier | Qt::ShiftModifier);
        QCOMPARE(picker.asked, QStringList{"open *.json"});
        QCOMPARE(backend.requestCount(), 0);

        picker.dismiss = false;
        picker.answer = QUrl::fromLocalFile(postman);
        QTest::keyClick(window, Qt::Key_O, Qt::ControlModifier | Qt::ShiftModifier);
        QCOMPARE(backend.requestCount(), 4);
        QCOMPARE(backend.name(), QString("Ping"));
        QCOMPARE(backend.errorCode(), QString());

        const QString exported = dir.filePath("from-dialog.postman.json");
        picker.dismiss = true;
        picker.answer = QUrl::fromLocalFile(exported);
        QTest::keyClick(window, Qt::Key_P, Qt::ControlModifier | Qt::ShiftModifier);
        QCOMPARE(picker.asked.last(), QString("save omapi.postman_collection.json *.json"));
        QVERIFY(!QFile::exists(exported));

        picker.dismiss = false;
        QTest::keyClick(window, Qt::Key_P, Qt::ControlModifier | Qt::ShiftModifier);
        QVERIFY(QFile::exists(exported));
        QVERIFY(readFile(exported).contains("https://example.com/ping"));
        // The folders are written as folders.
        const QJsonArray items = QJsonDocument::fromJson(readFile(exported)).object().value("item").toArray();
        QCOMPARE(items.at(0).toObject().value("name").toString(), QString("Users"));
        QVERIFY(items.at(0).toObject().value("item").isArray());

        const QString markdown = dir.filePath("from-dialog.md");
        picker.answer = QUrl::fromLocalFile(markdown);
        QTest::keyClick(window, Qt::Key_K, Qt::ControlModifier | Qt::ShiftModifier);
        QCOMPARE(picker.asked.last(), QString("save omapi.md *.md"));
        QVERIFY(readFile(markdown).contains("https://example.com/ping"));
        QVERIFY(readFile(markdown).contains("Users"));

        // A desktop with no file dialog says so in the window.
        picker.fail = true;
        QTest::keyClick(window, Qt::Key_O, Qt::ControlModifier | Qt::ShiftModifier);
        QCOMPARE(backend.errorCode(), QString("picker"));
        auto *error = item(window->contentItem(), "errorLabel");
        QVERIFY(error);
        QVERIFY(error->property("text").toString().contains("no portal"));

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }
};

QTEST_MAIN(PostmanUiModule)
#include "module_postman_ui.moc"
