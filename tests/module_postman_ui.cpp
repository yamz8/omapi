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

class PostmanUiModule : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() { QQuickStyle::setStyle("Material"); }

    void importReplacesRequestsVariablesAndSaves() {
        QTemporaryDir dir;
        const QString collection = dir.filePath("collection.json");
        const QString postman = dir.filePath("users.postman.json");
        QVERIFY(writeFile(postman, QJsonDocument(collectionJson()).toJson(QJsonDocument::Compact)));

        Backend backend(collection);
        backend.addRequest();
        backend.setName("Keep");
        backend.setUrl("https://old.example/keep");
        backend.variables()->add("old", "gone");
        QVERIFY(backend.saveNow());

        QVERIFY(backend.importPostmanFile(postman));
        QCOMPARE(backend.errorCode(), QString());
        QCOMPARE(backend.requestCount(), 4);
        QCOMPARE(backend.name(), QString("Users / Ping"));
        QCOMPARE(backend.url(), QString("https://example.com/ping"));
        backend.setCurrentIndex(1);
        QCOMPARE(backend.name(), QString("Users / Skipped"));
        QCOMPARE(backend.url(), QString("https://example.com/skipped"));
        backend.setCurrentIndex(2);
        QCOMPARE(backend.name(), QString("Users / Account / Me"));
        QCOMPARE(backend.method(), QString("GET"));
        QCOMPARE(backend.url(), QString("https://example.com/v1/me"));
        QCOMPARE(backend.auth(), QString("bearer"));
        QCOMPARE(backend.token(), QString("sekrit"));
        QCOMPARE(backend.body(), QString("{\"id\":1}"));
        backend.setCurrentIndex(3);
        QCOMPARE(backend.name(), QString("Users / Account"));
        QCOMPARE(backend.url(), QString("https://example.com/anon"));

        QCOMPARE(backend.variables()->rowCount(), 1);
        QCOMPARE(pair(backend.variables(), 0, PairModel::KeyRole), QString("host"));
        QCOMPARE(pair(backend.variables(), 0, PairModel::ValueRole), QString("https://example.com"));

        Backend again(collection);
        QCOMPARE(again.requestCount(), 4);
        QCOMPARE(again.name(), QString("Users / Ping"));
        again.setCurrentIndex(2);
        QCOMPARE(again.name(), QString("Users / Account / Me"));
        QCOMPARE(again.token(), QString("sekrit"));
        QCOMPARE(again.variables()->rowCount(), 1);
        QCOMPARE(pair(again.variables(), 0, PairModel::KeyRole), QString("host"));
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
        QCOMPARE(round.requestCount(), 1);
        QCOMPARE(round.name(), QString("Omapi / List"));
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

    void dialogEnterWritesAndEscapeDoesNot() {
        QTemporaryDir dir;
        Translator translator(dir.filePath("language"));
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        Backend backend(dir.filePath("collection.json"));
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

        auto *importDialog = window->findChild<QObject *>("postmanImportDialog");
        auto *exportDialog = window->findChild<QObject *>("postmanExportDialog");
        auto *docsDialog = window->findChild<QObject *>("docsExportDialog");
        QVERIFY(importDialog);
        QVERIFY(exportDialog);
        QVERIFY(docsDialog);

        QTest::keyClick(window, Qt::Key_O, Qt::ControlModifier | Qt::ShiftModifier);
        QTRY_VERIFY(importDialog->property("opened").toBool());
        auto *importField = importDialog->findChild<QQuickItem *>("pathField");
        QVERIFY(importField);
        QTRY_VERIFY(importField->hasActiveFocus());
        importField->setProperty("text", postman);
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_VERIFY(!importDialog->property("visible").toBool());
        QCOMPARE(backend.requestCount(), 4);
        QCOMPARE(backend.name(), QString("Users / Ping"));

        const QString exported = dir.filePath("from-dialog.postman.json");
        QTest::keyClick(window, Qt::Key_P, Qt::ControlModifier | Qt::ShiftModifier);
        QTRY_VERIFY(exportDialog->property("opened").toBool());
        auto *exportField = exportDialog->findChild<QQuickItem *>("pathField");
        QVERIFY(exportField);
        exportField->setProperty("text", exported);
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!exportDialog->property("visible").toBool());
        QVERIFY(!QFile::exists(exported));
        QCOMPARE(backend.requestCount(), 4);

        QTest::keyClick(window, Qt::Key_P, Qt::ControlModifier | Qt::ShiftModifier);
        QTRY_VERIFY(exportDialog->property("opened").toBool());
        exportField->setProperty("text", exported);
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_VERIFY(!exportDialog->property("visible").toBool());
        QVERIFY(QFile::exists(exported));
        QVERIFY(readFile(exported).contains("https://example.com/ping"));

        const QString markdown = dir.filePath("from-dialog.md");
        QTest::keyClick(window, Qt::Key_K, Qt::ControlModifier | Qt::ShiftModifier);
        QTRY_VERIFY(docsDialog->property("opened").toBool());
        auto *docsField = docsDialog->findChild<QQuickItem *>("pathField");
        QVERIFY(docsField);
        docsField->setProperty("text", markdown);
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!docsDialog->property("visible").toBool());
        QVERIFY(!QFile::exists(markdown));

        QTest::keyClick(window, Qt::Key_K, Qt::ControlModifier | Qt::ShiftModifier);
        QTRY_VERIFY(docsDialog->property("opened").toBool());
        docsField->setProperty("text", markdown);
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_VERIFY(!docsDialog->property("visible").toBool());
        QVERIFY(readFile(markdown).contains("https://example.com/ping"));
        QVERIFY(readFile(markdown).contains("Users / Ping"));

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }
};

QTEST_MAIN(PostmanUiModule)
#include "module_postman_ui.moc"
