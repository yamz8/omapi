#pragma once

#include <QAbstractListModel>
#include <QElapsedTimer>
#include <QList>
#include <QPair>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPointer>
#include <QStringList>
#include <QTimer>
#include <QVariant>
#include <QVector>

#include "checks.h"
#include "mock.h"
#include "pairmodel.h"

// One saved request. The pair models mirror the current request while it is
// open; everything else lives here so a switch cannot lose an edit.
struct Request {
    QString id;
    // Empty when the request sits at the root. Saved only when set, so a
    // version 1 file that never grouped requests still round-trips.
    QString folderId;
    QString name;
    QString method = QStringLiteral("GET");
    QString url;
    QVector<Pair> params;
    QVector<Pair> headers;
    QString body;
    // raw, form, multipart, or graphql. raw sends body as typed.
    QString bodyMode = QStringLiteral("raw");
    QVector<Pair> formFields;
    QString graphqlVariables;
    QString contentType;
    QString auth = QStringLiteral("none");
    QString token;
    QString username;
    QString password;
    QString apiKeyName;
    QString apiKeyValue;
    QString apiKeyIn = QStringLiteral("header");
    QString oauthTokenUrl;
    QString oauthClientId;
    QString oauthClientSecret;
    QString oauthScope;
    QVector<Check> checks;
};

// Flat on purpose. The file stores {id, name, parentId} so a version 1
// collection that has no folders still loads. An empty parentId is the root.
// CollectionNode is the nested shape other modules already walk; the window
// only ever shows one level.
struct Folder {
    QString id;
    QString name;
    QString parentId;
};

// The collection, the request in progress, and the last response. QML reads
// state through properties and asks for actions; it does not assemble the HTTP
// request itself.
class CookieJar;

class QQuickTextDocument;
class FilePicker;
struct CollectionNode;

class Backend : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int requestCount READ requestCount NOTIFY requestsChanged)
    Q_PROPERTY(int folderCount READ folderCount NOTIFY foldersChanged)
    Q_PROPERTY(QVariantList folders READ folders NOTIFY foldersChanged)
    Q_PROPERTY(QString currentFolderId READ currentFolderId NOTIFY currentFolderIdChanged)
    Q_PROPERTY(QString currentFolderName READ currentFolderName NOTIFY currentFolderIdChanged)
    Q_PROPERTY(QString currentRequestId READ currentRequestId NOTIFY currentIndexChanged)
    Q_PROPERTY(QString currentRequestFolderId READ currentRequestFolderId NOTIFY currentChanged)
    Q_PROPERTY(QVariantList requestSummaries READ requestSummaries NOTIFY requestsChanged)
    Q_PROPERTY(int currentIndex READ currentIndex WRITE setCurrentIndex NOTIFY currentIndexChanged)
    Q_PROPERTY(QString name READ name WRITE setName NOTIFY currentChanged)
    Q_PROPERTY(QString method READ method WRITE setMethod NOTIFY currentChanged)
    Q_PROPERTY(QString url READ url WRITE setUrl NOTIFY urlChanged)
    Q_PROPERTY(QString body READ body WRITE setBody NOTIFY currentChanged)
    Q_PROPERTY(QString bodyMode READ bodyMode WRITE setBodyMode NOTIFY currentChanged)
    Q_PROPERTY(QString graphqlVariables READ graphqlVariables WRITE setGraphqlVariables NOTIFY currentChanged)
    Q_PROPERTY(PairModel *formFields READ formFields CONSTANT)
    Q_PROPERTY(QString contentType READ contentType WRITE setContentType NOTIFY currentChanged)
    Q_PROPERTY(QString auth READ auth WRITE setAuth NOTIFY currentChanged)
    Q_PROPERTY(QString apiKeyName READ apiKeyName WRITE setApiKeyName NOTIFY currentChanged)
    Q_PROPERTY(QString apiKeyValue READ apiKeyValue WRITE setApiKeyValue NOTIFY currentChanged)
    Q_PROPERTY(QString apiKeyIn READ apiKeyIn WRITE setApiKeyIn NOTIFY currentChanged)
    Q_PROPERTY(QString oauthTokenUrl READ oauthTokenUrl WRITE setOauthTokenUrl NOTIFY currentChanged)
    Q_PROPERTY(QString oauthClientId READ oauthClientId WRITE setOauthClientId NOTIFY currentChanged)
    Q_PROPERTY(QString oauthClientSecret READ oauthClientSecret WRITE setOauthClientSecret NOTIFY currentChanged)
    Q_PROPERTY(QString oauthScope READ oauthScope WRITE setOauthScope NOTIFY currentChanged)
    Q_PROPERTY(QVariantList checks READ checks NOTIFY checksChanged)
    Q_PROPERTY(QString token READ token WRITE setToken NOTIFY currentChanged)
    Q_PROPERTY(QString username READ username WRITE setUsername NOTIFY currentChanged)
    Q_PROPERTY(QString password READ password WRITE setPassword NOTIFY currentChanged)
    Q_PROPERTY(PairModel *params READ params CONSTANT)
    Q_PROPERTY(PairModel *headers READ headers CONSTANT)
    Q_PROPERTY(PairModel *variables READ variables CONSTANT)
    // Names of the saved environments, in combo order. Index 0 of the combo is
    // None and is not in this list.
    Q_PROPERTY(QStringList environmentNames READ environmentNames NOTIFY environmentsChanged)
    // 0 is no active environment. A send then uses globals only, the same as a
    // collection file that has no activeEnvironment key.
    Q_PROPERTY(int activeEnvironmentIndex READ activeEnvironmentIndex WRITE setActiveEnvironmentIndex NOTIFY environmentsChanged)
    Q_PROPERTY(QString activeEnvironmentName READ activeEnvironmentName WRITE setActiveEnvironmentName NOTIFY environmentsChanged)
    Q_PROPERTY(PairModel *environmentVariables READ environmentVariables CONSTANT)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QString errorCode READ errorCode NOTIFY errorChanged)
    Q_PROPERTY(QString errorDetail READ errorDetail NOTIFY errorChanged)
    Q_PROPERTY(int timeoutSeconds READ timeoutSeconds CONSTANT)
    Q_PROPERTY(int maxMegabytes READ maxMegabytes CONSTANT)
    Q_PROPERTY(bool hasResponse READ hasResponse NOTIFY responseChanged)
    Q_PROPERTY(int status READ status NOTIFY responseChanged)
    Q_PROPERTY(QString statusText READ statusText NOTIFY responseChanged)
    Q_PROPERTY(int elapsedMs READ elapsedMs NOTIFY responseChanged)
    Q_PROPERTY(int sizeBytes READ sizeBytes NOTIFY responseChanged)
    Q_PROPERTY(QString finalUrl READ finalUrl NOTIFY responseChanged)
    Q_PROPERTY(QString hopsText READ hopsText NOTIFY responseChanged)
    Q_PROPERTY(QString responseBody READ responseBody NOTIFY responseChanged)
    Q_PROPERTY(QString prettyBody READ prettyBody NOTIFY responseChanged)
    Q_PROPERTY(QString responseHeadersText READ responseHeadersText NOTIFY responseChanged)
    Q_PROPERTY(bool json READ json NOTIFY responseChanged)
    Q_PROPERTY(bool binary READ binary NOTIFY responseChanged)
    Q_PROPERTY(bool showPretty READ showPretty WRITE setShowPretty NOTIFY responseChanged)
    Q_PROPERTY(bool saveFailed READ saveFailed NOTIFY saveFailedChanged)
    Q_PROPERTY(QString saveError READ saveError NOTIFY saveFailedChanged)
    Q_PROPERTY(bool copied READ copied NOTIFY copiedChanged)
    Q_PROPERTY(int checksPassed READ checksPassed NOTIFY responseChanged)
    Q_PROPERTY(int checksFailed READ checksFailed NOTIFY responseChanged)
    Q_PROPERTY(QString checkDetail READ checkDetail NOTIFY responseChanged)
    Q_PROPERTY(bool running READ running NOTIFY runChanged)
    Q_PROPERTY(QVariantList runRows READ runRows NOTIFY runChanged)
    Q_PROPERTY(int runPassed READ runPassed NOTIFY runChanged)
    Q_PROPERTY(int runFailed READ runFailed NOTIFY runChanged)
    Q_PROPERTY(bool mockRunning READ mockRunning NOTIFY mockChanged)
    Q_PROPERTY(QString mockUrl READ mockUrl NOTIFY mockChanged)
    Q_PROPERTY(QVariantList history READ history NOTIFY historyChanged)

public:
    // Tests pass a file in a temp directory. An empty path uses the app data
    // directory. The offscreen look harness loads made-up requests and never
    // reads or writes the user's collection.
    explicit Backend(const QString &storageFile = {}, QObject *parent = nullptr);
    ~Backend() override;

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    int requestCount() const { return m_requests.size(); }
    int folderCount() const { return m_folders.size(); }
    QVariantList folders() const;
    QString currentFolderId() const { return m_currentFolderId; }
    QString currentFolderName() const;
    QString currentRequestId() const { return hasCurrent() ? m_requests.at(m_current).id : QString(); }
    QString currentRequestFolderId() const { return hasCurrent() ? m_requests.at(m_current).folderId : QString(); }
    QVariantList requestSummaries() const;
    int currentIndex() const { return m_current; }
    void setCurrentIndex(int index);

    QString name() const { return hasCurrent() ? m_requests.at(m_current).name : QString(); }
    QString method() const { return hasCurrent() ? m_requests.at(m_current).method : QString(); }
    QString url() const { return hasCurrent() ? m_requests.at(m_current).url : QString(); }
    QString body() const { return hasCurrent() ? m_requests.at(m_current).body : QString(); }
    QString bodyMode() const { return hasCurrent() ? m_requests.at(m_current).bodyMode : QStringLiteral("raw"); }
    QString graphqlVariables() const { return hasCurrent() ? m_requests.at(m_current).graphqlVariables : QString(); }
    PairModel *formFields() const { return m_form; }
    QString contentType() const { return hasCurrent() ? m_requests.at(m_current).contentType : QString(); }
    QString auth() const { return hasCurrent() ? m_requests.at(m_current).auth : QStringLiteral("none"); }
    QString apiKeyName() const { return hasCurrent() ? m_requests.at(m_current).apiKeyName : QString(); }
    QString apiKeyValue() const { return hasCurrent() ? m_requests.at(m_current).apiKeyValue : QString(); }
    QString apiKeyIn() const { return hasCurrent() ? m_requests.at(m_current).apiKeyIn : QStringLiteral("header"); }
    QString oauthTokenUrl() const { return hasCurrent() ? m_requests.at(m_current).oauthTokenUrl : QString(); }
    QString oauthClientId() const { return hasCurrent() ? m_requests.at(m_current).oauthClientId : QString(); }
    QString oauthClientSecret() const { return hasCurrent() ? m_requests.at(m_current).oauthClientSecret : QString(); }
    QString oauthScope() const { return hasCurrent() ? m_requests.at(m_current).oauthScope : QString(); }
    QVariantList checks() const;
    QString token() const { return hasCurrent() ? m_requests.at(m_current).token : QString(); }
    QString username() const { return hasCurrent() ? m_requests.at(m_current).username : QString(); }
    QString password() const { return hasCurrent() ? m_requests.at(m_current).password : QString(); }

    PairModel *params() const { return m_params; }
    PairModel *headers() const { return m_headers; }
    PairModel *variables() const { return m_variables; }
    QStringList environmentNames() const;
    int activeEnvironmentIndex() const;
    QString activeEnvironmentName() const;
    PairModel *environmentVariables() const { return m_environmentVariables; }

    bool busy() const { return m_busy; }
    QString errorCode() const { return m_errorCode; }
    QString errorDetail() const { return m_errorDetail; }
    int timeoutSeconds() const { return (m_timeoutMs + 999) / 1000; }
    int maxMegabytes() const;

    bool hasResponse() const { return m_hasResponse; }
    int status() const { return m_status; }
    QString statusText() const { return m_statusText; }
    int elapsedMs() const { return m_elapsedMs; }
    int sizeBytes() const { return m_sizeBytes; }
    QString finalUrl() const { return m_finalUrl; }
    QString hopsText() const { return m_hops.join(QLatin1Char('\n')); }
    QString responseBody() const { return m_body; }
    QString prettyBody() const { return m_pretty; }
    QString responseHeadersText() const { return m_responseHeadersText; }
    bool json() const { return m_json; }
    bool binary() const { return m_binary; }
    bool showPretty() const { return m_showPretty; }
    void setShowPretty(bool pretty);

    bool saveFailed() const { return m_saveFailed; }
    QString saveError() const { return m_saveError; }
    bool copied() const { return m_copied; }
    int checksPassed() const { return m_checksPassed; }
    int checksFailed() const { return m_checksFailed; }
    QString checkDetail() const { return m_checkDetail; }
    bool running() const { return m_running; }
    QVariantList runRows() const { return m_runRows; }
    int runPassed() const { return m_runPassed; }
    int runFailed() const { return m_runFailed; }
    bool mockRunning() const { return m_mockRunning; }
    QString mockUrl() const { return m_mockUrl; }
    // Oldest first, the same order as history.json. The pane reverses it.
    QVariantList history() const { return m_history; }

    // Tests shorten the timeout so a server that never answers fails quickly.
    void setTimeoutMs(int ms) { m_timeoutMs = ms; }

    Q_INVOKABLE void setName(const QString &name);
    Q_INVOKABLE void setMethod(const QString &method);
    Q_INVOKABLE void setUrl(const QString &url);
    Q_INVOKABLE void setBody(const QString &body);
    Q_INVOKABLE void setBodyMode(const QString &bodyMode);
    Q_INVOKABLE void setGraphqlVariables(const QString &variables);
    Q_INVOKABLE void setContentType(const QString &contentType);
    Q_INVOKABLE void setAuth(const QString &auth);
    Q_INVOKABLE void setApiKeyName(const QString &name);
    Q_INVOKABLE void setApiKeyValue(const QString &value);
    Q_INVOKABLE void setApiKeyIn(const QString &where);
    Q_INVOKABLE void setOauthTokenUrl(const QString &url);
    Q_INVOKABLE void setOauthClientId(const QString &id);
    Q_INVOKABLE void setOauthClientSecret(const QString &secret);
    Q_INVOKABLE void setOauthScope(const QString &scope);
    Q_INVOKABLE void addCheck();
    Q_INVOKABLE void removeCheck(int row);
    Q_INVOKABLE void setCheck(int row, const QString &kind, const QString &path, const QString &expected);
    Q_INVOKABLE void fetchOAuthToken();
    Q_INVOKABLE void runAll();
    Q_INVOKABLE void stopRun();
    Q_INVOKABLE void toggleMock();
    Q_INVOKABLE void setToken(const QString &token);
    Q_INVOKABLE void setUsername(const QString &username);
    Q_INVOKABLE void setPassword(const QString &password);
    Q_INVOKABLE void setActiveEnvironmentIndex(int index);
    Q_INVOKABLE void setActiveEnvironmentName(const QString &name);
    Q_INVOKABLE void addEnvironment();
    Q_INVOKABLE void removeActiveEnvironment();

    // What a send substitutes. Tests call this; send() does too. No active
    // environment is globals only.
    QString substitute(const QString &input, QStringList *missing) const;

    Q_INVOKABLE int addRequest();
    Q_INVOKABLE void duplicateRequest();
    Q_INVOKABLE void deleteRequest();
    // A new folder is a child of the one open now. An empty name is kept: the
    // window shows it as untitled, the same way a request with no name does.
    Q_INVOKABLE QString addFolder();
    Q_INVOKABLE QString addFolder(const QString &name);
    Q_INVOKABLE void openFolder(const QString &id);
    Q_INVOKABLE void folderUp();
    Q_INVOKABLE void setRequestFolder(const QString &requestId, const QString &folderId);
    // The folder goes away. Requests and child folders move up to its parent,
    // so deleting one cannot drop a request out of the list.
    Q_INVOKABLE void deleteFolder(const QString &id);
    Q_INVOKABLE void selectNext();
    Q_INVOKABLE void selectPrevious();
    Q_INVOKABLE void send();
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void sendOrCancel();
    Q_INVOKABLE bool saveNow();
    Q_INVOKABLE void copyToClipboard(const QString &text);
    Q_INVOKABLE bool importCurlCommand(const QString &command);
    Q_INVOKABLE void copyRequestAs(const QString &kind);
    Q_INVOKABLE bool importPostmanFile(const QString &path);
    Q_INVOKABLE bool exportPostmanFile(const QString &path);
    Q_INVOKABLE bool exportDocsFile(const QString &path);
    Q_INVOKABLE void clearHistory();
    // The desktop's open or save dialog for import-postman, export-postman,
    // or export-docs. What is chosen is then imported or written.
    Q_INVOKABLE void chooseFile(const QString &purpose);
    // Tests answer for the user with their own picker.
    void setFilePicker(FilePicker *picker);
    // A JSON highlighter on a TextEdit's document, owned by that document.
    Q_INVOKABLE QObject *highlighter(QQuickTextDocument *document);

signals:
    void requestsChanged();
    void foldersChanged();
    void currentFolderIdChanged();
    void currentIndexChanged();
    void currentChanged();
    void urlChanged();
    void requestAdded();
    void busyChanged();
    void errorChanged();
    void responseChanged();
    void saveFailedChanged();
    void copiedChanged();
    void checksChanged();
    void runChanged();
    void mockChanged();
    void environmentsChanged();
    void historyChanged();

private:
    enum Roles { NameRole = Qt::UserRole + 1, MethodRole, IdRole, FolderIdRole };

    bool hasCurrent() const { return m_current >= 0 && m_current < m_requests.size(); }
    int folderIndex(const QString &id) const;
    int requestIndexById(const QString &id) const;
    void setCurrentFolder(const QString &id);
    bool containsFolder(const QString &id) const;
    QVector<int> indexesInCurrentFolder() const;
    void load();
    void loadDemo();
    void scheduleSave();
    void failSave(const QString &error);
    void loadEditors();
    void commitEditors();
    void syncParamsFromUrl();
    void rewriteUrlFromParams();
    void clearResponse();
    void clearError();
    void setError(const QString &code, const QString &detail);
    void onFinished();
    void onOAuthFinished();
    void runNext();
    void finishRunStep(bool passed, const QString &summary, const QString &code = {}, const QString &detail = {});
    void applyChecks();
    void dispatch(const QNetworkRequest &request, const QByteArray &method, const QByteArray &body);
    QString historyPath() const;
    void refreshHistory();
    void recordHistory(QNetworkReply *reply, bool hadResponse);
    QJsonObject toJson() const;
    bool readCollection(const QByteArray &bytes);
    // Environment includes this header, so the collection keeps the same fields
    // under another name and substitute() converts when it sends.
    struct StoredEnvironment {
        QString id;
        QString name;
        QVector<Pair> variables;
    };
    int environmentRow(const QString &id) const;
    void loadEnvironmentEditor();
    void commitEnvironmentEditor();
    QString freshEnvironmentName() const;
    void readEnvironments(const QJsonObject &root);
    bool writeFile(const QString &path, const QByteArray &bytes);
    static QString expandHome(const QString &path);
    QVector<CollectionNode> tree() const;
    FilePicker *m_picker = nullptr;
    QString m_pickPurpose;
    Request resolvedForCopy(const Request &saved) const;

    QString m_file;
    bool m_persist = true;
    bool m_blockSave = false;
    QVector<Request> m_requests;
    QVector<Folder> m_folders;
    QString m_currentFolderId;
    int m_current = -1;
    PairModel *m_params;
    PairModel *m_headers;
    PairModel *m_variables;
    PairModel *m_form;
    PairModel *m_environmentVariables;
    QVector<StoredEnvironment> m_environments;
    QString m_activeId;

    QNetworkAccessManager m_nam;
    QPointer<QNetworkReply> m_reply;
    QPointer<QNetworkReply> m_oauthReply;
    QElapsedTimer m_elapsed;
    QTimer m_timeout;
    int m_timeoutMs = 30000;
    bool m_busy = false;
    bool m_cancelQuiet = false;
    bool m_timedOut = false;
    bool m_tooLarge = false;

    QString m_errorCode;
    QString m_errorDetail;
    bool m_hasResponse = false;
    int m_status = 0;
    QString m_statusText;
    int m_elapsedMs = 0;
    int m_sizeBytes = 0;
    QString m_finalUrl;
    QStringList m_hops;
    QNetworkRequest m_pendingRequest;
    QByteArray m_pendingMethod;
    QByteArray m_pendingBody;
    int m_hopCount = 0;
    QString m_body;
    QString m_pretty;
    QString m_responseHeadersText;
    QList<QPair<QString, QString>> m_responseHeaderPairs;
    bool m_json = false;
    bool m_binary = false;
    bool m_showPretty = true;

    QTimer m_saveTimer;
    bool m_saveFailed = false;
    QString m_saveError;
    QTimer m_copiedTimer;
    bool m_copied = false;
    int m_checksPassed = 0;
    int m_checksFailed = 0;
    QString m_checkDetail;
    bool m_running = false;
    bool m_advancing = false;
    int m_runIndex = 0;
    QVariantList m_runRows;
    int m_runPassed = 0;
    int m_runFailed = 0;
    bool m_mockRunning = false;
    QString m_mockUrl;
    MockServer m_mock;
    CookieJar *m_cookies = nullptr;
    // Captured when the send starts, so a later edit is not what history records.
    QString m_sentRequestId;
    QString m_sentMethod;
    QString m_sentUrl;
    // The API key of the send in flight: its header is not forwarded to
    // another host, and its query name is kept out of the history.
    QByteArray m_sentKeyHeader;
    QString m_sentKeyQuery;
    QString m_oauthRequestId;
    QVariantList m_history;
};
