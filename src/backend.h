#pragma once

#include <QAbstractListModel>
#include <QElapsedTimer>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPointer>
#include <QTimer>
#include <QVector>

#include "pairmodel.h"

// One saved request. The pair models mirror the current request while it is
// open; everything else lives here so a switch cannot lose an edit.
struct Request {
    QString id;
    QString name;
    QString method = QStringLiteral("GET");
    QString url;
    QVector<Pair> params;
    QVector<Pair> headers;
    QString body;
    QString contentType;
    QString auth = QStringLiteral("none");
    QString token;
    QString username;
    QString password;
};

// The collection, the request in progress, and the last response. QML reads
// state through properties and asks for actions; it does not assemble the HTTP
// request itself.
class Backend : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int requestCount READ requestCount NOTIFY requestsChanged)
    Q_PROPERTY(int currentIndex READ currentIndex WRITE setCurrentIndex NOTIFY currentIndexChanged)
    Q_PROPERTY(QString name READ name WRITE setName NOTIFY currentChanged)
    Q_PROPERTY(QString method READ method WRITE setMethod NOTIFY currentChanged)
    Q_PROPERTY(QString url READ url WRITE setUrl NOTIFY urlChanged)
    Q_PROPERTY(QString body READ body WRITE setBody NOTIFY currentChanged)
    Q_PROPERTY(QString contentType READ contentType WRITE setContentType NOTIFY currentChanged)
    Q_PROPERTY(QString auth READ auth WRITE setAuth NOTIFY currentChanged)
    Q_PROPERTY(QString token READ token WRITE setToken NOTIFY currentChanged)
    Q_PROPERTY(QString username READ username WRITE setUsername NOTIFY currentChanged)
    Q_PROPERTY(QString password READ password WRITE setPassword NOTIFY currentChanged)
    Q_PROPERTY(PairModel *params READ params CONSTANT)
    Q_PROPERTY(PairModel *headers READ headers CONSTANT)
    Q_PROPERTY(PairModel *variables READ variables CONSTANT)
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
    Q_PROPERTY(QString responseBody READ responseBody NOTIFY responseChanged)
    Q_PROPERTY(QString prettyBody READ prettyBody NOTIFY responseChanged)
    Q_PROPERTY(QString responseHeadersText READ responseHeadersText NOTIFY responseChanged)
    Q_PROPERTY(bool json READ json NOTIFY responseChanged)
    Q_PROPERTY(bool binary READ binary NOTIFY responseChanged)
    Q_PROPERTY(bool showPretty READ showPretty WRITE setShowPretty NOTIFY responseChanged)
    Q_PROPERTY(bool saveFailed READ saveFailed NOTIFY saveFailedChanged)
    Q_PROPERTY(QString saveError READ saveError NOTIFY saveFailedChanged)
    Q_PROPERTY(bool copied READ copied NOTIFY copiedChanged)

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
    int currentIndex() const { return m_current; }
    void setCurrentIndex(int index);

    QString name() const { return hasCurrent() ? m_requests.at(m_current).name : QString(); }
    QString method() const { return hasCurrent() ? m_requests.at(m_current).method : QString(); }
    QString url() const { return hasCurrent() ? m_requests.at(m_current).url : QString(); }
    QString body() const { return hasCurrent() ? m_requests.at(m_current).body : QString(); }
    QString contentType() const { return hasCurrent() ? m_requests.at(m_current).contentType : QString(); }
    QString auth() const { return hasCurrent() ? m_requests.at(m_current).auth : QStringLiteral("none"); }
    QString token() const { return hasCurrent() ? m_requests.at(m_current).token : QString(); }
    QString username() const { return hasCurrent() ? m_requests.at(m_current).username : QString(); }
    QString password() const { return hasCurrent() ? m_requests.at(m_current).password : QString(); }

    PairModel *params() const { return m_params; }
    PairModel *headers() const { return m_headers; }
    PairModel *variables() const { return m_variables; }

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

    // Tests shorten the timeout so a server that never answers fails quickly.
    void setTimeoutMs(int ms) { m_timeoutMs = ms; }

    Q_INVOKABLE void setName(const QString &name);
    Q_INVOKABLE void setMethod(const QString &method);
    Q_INVOKABLE void setUrl(const QString &url);
    Q_INVOKABLE void setBody(const QString &body);
    Q_INVOKABLE void setContentType(const QString &contentType);
    Q_INVOKABLE void setAuth(const QString &auth);
    Q_INVOKABLE void setToken(const QString &token);
    Q_INVOKABLE void setUsername(const QString &username);
    Q_INVOKABLE void setPassword(const QString &password);

    Q_INVOKABLE int addRequest();
    Q_INVOKABLE void duplicateRequest();
    Q_INVOKABLE void deleteRequest();
    Q_INVOKABLE void selectNext();
    Q_INVOKABLE void selectPrevious();
    Q_INVOKABLE void send();
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void sendOrCancel();
    Q_INVOKABLE bool saveNow();
    Q_INVOKABLE void copyToClipboard(const QString &text);

signals:
    void requestsChanged();
    void currentIndexChanged();
    void currentChanged();
    void urlChanged();
    void requestAdded();
    void busyChanged();
    void errorChanged();
    void responseChanged();
    void saveFailedChanged();
    void copiedChanged();

private:
    enum Roles { NameRole = Qt::UserRole + 1, MethodRole };

    bool hasCurrent() const { return m_current >= 0 && m_current < m_requests.size(); }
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
    QString substitute(const QString &input, QStringList *missing) const;
    QJsonObject toJson() const;
    bool readCollection(const QByteArray &bytes);

    QString m_file;
    bool m_persist = true;
    bool m_blockSave = false;
    QVector<Request> m_requests;
    int m_current = -1;
    PairModel *m_params;
    PairModel *m_headers;
    PairModel *m_variables;

    QNetworkAccessManager m_nam;
    QPointer<QNetworkReply> m_reply;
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
    QString m_body;
    QString m_pretty;
    QString m_responseHeadersText;
    bool m_json = false;
    bool m_binary = false;
    bool m_showPretty = true;

    QTimer m_saveTimer;
    bool m_saveFailed = false;
    QString m_saveError;
    QTimer m_copiedTimer;
    bool m_copied = false;
};
