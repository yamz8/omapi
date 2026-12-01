#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtTest>

#include "backend.h"

namespace {

bool write(const QString &path, const QByteArray &contents) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

QVariantMap folderNamed(const Backend &backend, const QString &name) {
    for (const QVariant &value : backend.folders()) {
        const QVariantMap map = value.toMap();
        if (map.value(QStringLiteral("name")).toString() == name)
            return map;
    }
    return {};
}

QString folderIdOfRequest(const Backend &backend, int index) {
    const QVariantList summaries = backend.requestSummaries();
    if (index < 0 || index >= summaries.size())
        return QStringLiteral("missing");
    return summaries.at(index).toMap().value(QStringLiteral("folderId")).toString();
}

} // namespace

class ModuleFoldersUi : public QObject {
    Q_OBJECT

private slots:
    void versionOneFileWithoutFoldersStillLoads();
    void foldersThatAreNotAnArrayAreIgnored();
    void danglingParentAndFolderIdComeBackToTheRoot();
    void folderRoundTripKeepsParentAndRequest();
    void newRequestLandsInTheOpenFolder();
    void openFolderIgnoresAnUnknownId();
    void setRequestFolderRejectsAnUnknownFolder();
    void duplicateStaysInTheSameFolder();
    void deleteFolderMovesChildrenUp();
    void selectNextStaysInsideTheOpenFolder();
};

void ModuleFoldersUi::versionOneFileWithoutFoldersStillLoads() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath("collection.json");
        QVERIFY(write(path, "{\"version\":1,\"requests\":[{\"id\":\"r1\",\"name\":\"List\",\"method\":\"GET\",\"url\":\"https://example.com\"}]}"));

        Backend backend(path);
        QVERIFY(!backend.saveFailed());
        QCOMPARE(backend.requestCount(), 1);
        QCOMPARE(backend.folderCount(), 0);
        QCOMPARE(backend.currentFolderId(), QString());
        QCOMPARE(backend.name(), QString("List"));
        QCOMPARE(folderIdOfRequest(backend, 0), QString());
    }

void ModuleFoldersUi::foldersThatAreNotAnArrayAreIgnored() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath("collection.json");
        QVERIFY(write(path, "{\"version\":1,\"folders\":\"nope\",\"requests\":[{\"id\":\"r1\",\"name\":\"List\",\"method\":\"PUT\"}]}"));

        Backend backend(path);
        QVERIFY(!backend.saveFailed());
        QCOMPARE(backend.requestCount(), 1);
        QCOMPARE(backend.folderCount(), 0);
        QCOMPARE(backend.method(), QString("PUT"));
    }

void ModuleFoldersUi::danglingParentAndFolderIdComeBackToTheRoot() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath("collection.json");
        QVERIFY(write(path, "{\"version\":1,"
                            "\"folders\":[{\"id\":\"gone-parent\",\"name\":\"Orphan\",\"parentId\":\"missing\"},"
                            "{\"id\":\"loop-a\",\"name\":\"A\",\"parentId\":\"loop-b\"},"
                            "{\"id\":\"loop-b\",\"name\":\"B\",\"parentId\":\"loop-a\"}],"
                            "\"requests\":[{\"id\":\"r1\",\"name\":\"Lost\",\"folderId\":\"missing\",\"method\":\"GET\"}]}"));

        Backend backend(path);
        QCOMPARE(backend.folderCount(), 3);
        QCOMPARE(folderNamed(backend, "Orphan").value("parentId").toString(), QString());
        QCOMPARE(folderIdOfRequest(backend, 0), QString());

        const QString a = folderNamed(backend, "A").value("id").toString();
        const QString b = folderNamed(backend, "B").value("id").toString();
        const QString aParent = folderNamed(backend, "A").value("parentId").toString();
        const QString bParent = folderNamed(backend, "B").value("parentId").toString();
        QVERIFY(aParent.isEmpty() || bParent.isEmpty());
        QVERIFY(aParent != b || bParent != a);
        backend.openFolder(aParent.isEmpty() ? a : b);
        backend.folderUp();
        QCOMPARE(backend.currentFolderId(), QString());
    }

void ModuleFoldersUi::folderRoundTripKeepsParentAndRequest() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath("collection.json");
        QString users;
        QString admin;
        QString insideId;
        {
            Backend backend(path);
            backend.addRequest();
            backend.setName("Rooted");
            users = backend.addFolder("Users");
            backend.openFolder(users);
            admin = backend.addFolder("  Admin  ");
            QCOMPARE(backend.currentFolderId(), users);
            backend.addRequest();
            backend.setName("Inside");
            insideId = backend.currentRequestId();
            QCOMPARE(folderIdOfRequest(backend, 1), users);
            backend.setRequestFolder(insideId, admin);
            QCOMPARE(folderIdOfRequest(backend, 1), admin);
            QVERIFY(backend.saveNow());
        }

        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
        QCOMPARE(root.value(QStringLiteral("version")).toInt(), 1);
        QCOMPARE(root.value(QStringLiteral("folders")).toArray().size(), 2);
        bool sawAdmin = false;
        for (const QJsonValue &value : root.value(QStringLiteral("folders")).toArray()) {
            const QJsonObject folder = value.toObject();
            QVERIFY(folder.contains(QStringLiteral("id")));
            QVERIFY(folder.contains(QStringLiteral("name")));
            QVERIFY(folder.contains(QStringLiteral("parentId")));
            if (folder.value(QStringLiteral("id")).toString() == admin) {
                QCOMPARE(folder.value(QStringLiteral("name")).toString(), QString("Admin"));
                QCOMPARE(folder.value(QStringLiteral("parentId")).toString(), users);
                sawAdmin = true;
            }
        }
        QVERIFY(sawAdmin);
        bool sawInside = false;
        bool rootedOmitsFolder = false;
        for (const QJsonValue &value : root.value(QStringLiteral("requests")).toArray()) {
            const QJsonObject request = value.toObject();
            if (request.value(QStringLiteral("id")).toString() == insideId) {
                QCOMPARE(request.value(QStringLiteral("folderId")).toString(), admin);
                sawInside = true;
            }
            if (request.value(QStringLiteral("name")).toString() == QLatin1String("Rooted")) {
                QVERIFY(!request.contains(QStringLiteral("folderId")));
                rootedOmitsFolder = true;
            }
        }
        QVERIFY(sawInside);
        QVERIFY(rootedOmitsFolder);

        Backend again(path);
        QCOMPARE(again.folderCount(), 2);
        QCOMPARE(again.requestCount(), 2);
        QCOMPARE(again.currentFolderId(), QString());
        again.openFolder(admin);
        QCOMPARE(again.currentFolderId(), admin);
        QCOMPARE(again.currentFolderName(), QString("Admin"));
        QCOMPARE(folderIdOfRequest(again, 1), admin);
        again.folderUp();
        QCOMPARE(again.currentFolderId(), users);
        again.folderUp();
        QCOMPARE(again.currentFolderId(), QString());
        again.folderUp();
        QCOMPARE(again.currentFolderId(), QString());
    }

void ModuleFoldersUi::newRequestLandsInTheOpenFolder() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Backend backend(dir.filePath("collection.json"));
        const QString id = backend.addFolder("Users");
        backend.openFolder(id);
        QCOMPARE(backend.addRequest(), 0);
        QCOMPARE(folderIdOfRequest(backend, 0), id);
        backend.folderUp();
        QCOMPARE(backend.addRequest(), 1);
        QCOMPARE(folderIdOfRequest(backend, 1), QString());
    }

void ModuleFoldersUi::openFolderIgnoresAnUnknownId() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Backend backend(dir.filePath("collection.json"));
        backend.openFolder("missing");
        QCOMPARE(backend.currentFolderId(), QString());
        const QString id = backend.addFolder();
        QVERIFY(!id.isEmpty());
        QCOMPARE(backend.folderCount(), 1);
        QCOMPARE(folderNamed(backend, "").value("id").toString(), id);
        backend.openFolder(id);
        backend.openFolder("missing");
        QCOMPARE(backend.currentFolderId(), id);
        backend.openFolder(QString());
        QCOMPARE(backend.currentFolderId(), QString());
    }

void ModuleFoldersUi::setRequestFolderRejectsAnUnknownFolder() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Backend backend(dir.filePath("collection.json"));
        backend.addRequest();
        const QString requestId = backend.currentRequestId();
        backend.setRequestFolder(requestId, "nope");
        QCOMPARE(folderIdOfRequest(backend, 0), QString());
        backend.setRequestFolder("missing-request", "nope");
        QCOMPARE(backend.requestCount(), 1);

        const QString folderId = backend.addFolder("Users");
        backend.setRequestFolder(requestId, folderId);
        QCOMPARE(folderIdOfRequest(backend, 0), folderId);
        backend.setRequestFolder(requestId, QString());
        QCOMPARE(folderIdOfRequest(backend, 0), QString());
    }

void ModuleFoldersUi::duplicateStaysInTheSameFolder() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Backend backend(dir.filePath("collection.json"));
        const QString id = backend.addFolder("Users");
        backend.openFolder(id);
        backend.addRequest();
        backend.setName("A");
        backend.duplicateRequest();
        QCOMPARE(backend.requestCount(), 2);
        QCOMPARE(folderIdOfRequest(backend, 1), id);
        QCOMPARE(backend.name(), QString("A copy"));
    }

void ModuleFoldersUi::deleteFolderMovesChildrenUp() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Backend backend(dir.filePath("collection.json"));
        const QString users = backend.addFolder("Users");
        backend.openFolder(users);
        const QString admin = backend.addFolder("Admin");
        backend.addRequest();
        backend.setName("Inside");
        backend.setRequestFolder(backend.currentRequestId(), admin);
        backend.openFolder(admin);
        QCOMPARE(backend.currentFolderId(), admin);

        backend.deleteFolder(users);
        QCOMPARE(backend.folderCount(), 1);
        QCOMPARE(folderNamed(backend, "Admin").value("parentId").toString(), QString());
        QCOMPARE(folderIdOfRequest(backend, 0), admin);
        QCOMPARE(backend.currentFolderId(), admin);
        QCOMPARE(backend.requestCount(), 1);

        backend.deleteFolder(admin);
        QCOMPARE(backend.folderCount(), 0);
        QCOMPARE(folderIdOfRequest(backend, 0), QString());
        QCOMPARE(backend.currentFolderId(), QString());
        QCOMPARE(backend.name(), QString("Inside"));
    }

void ModuleFoldersUi::selectNextStaysInsideTheOpenFolder() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Backend backend(dir.filePath("collection.json"));
        backend.addRequest();
        backend.setName("Root");
        const QString id = backend.addFolder("Users");
        backend.openFolder(id);
        backend.addRequest();
        backend.setName("One");
        backend.addRequest();
        backend.setName("Two");
        QCOMPARE(backend.currentIndex(), 2);
        backend.selectPrevious();
        QCOMPARE(backend.name(), QString("One"));
        backend.selectPrevious();
        QCOMPARE(backend.name(), QString("One"));
        backend.selectNext();
        QCOMPARE(backend.name(), QString("Two"));
        backend.selectNext();
        QCOMPARE(backend.name(), QString("Two"));
        backend.folderUp();
        backend.selectPrevious();
        QCOMPARE(backend.name(), QString("Root"));
}

QTEST_MAIN(ModuleFoldersUi)
#include "module_folders_ui.moc"
