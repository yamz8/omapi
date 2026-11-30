#include "backend.h"

#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QStandardPaths>
#include <QStringDecoder>
#include <QUrl>
#include <QUuid>

#include <algorithm>

namespace {

constexpr int kMaxBody = 8 * 1024 * 1024;

const QStringList &methods() {
    static const QStringList names{"GET", "POST", "PUT", "PATCH", "DELETE", "HEAD", "OPTIONS"};
    return names;
}

QString reasonPhrase(int status) {
    switch (status) {
    case 200: return QStringLiteral("OK");
    case 201: return QStringLiteral("Created");
    case 202: return QStringLiteral("Accepted");
    case 204: return QStringLiteral("No Content");
    case 301: return QStringLiteral("Moved Permanently");
    case 302: return QStringLiteral("Found");
    case 304: return QStringLiteral("Not Modified");
    case 400: return QStringLiteral("Bad Request");
    case 401: return QStringLiteral("Unauthorized");
    case 403: return QStringLiteral("Forbidden");
    case 404: return QStringLiteral("Not Found");
    case 405: return QStringLiteral("Method Not Allowed");
    case 409: return QStringLiteral("Conflict");
    case 422: return QStringLiteral("Unprocessable Content");
    case 429: return QStringLiteral("Too Many Requests");
    case 500: return QStringLiteral("Internal Server Error");
    case 502: return QStringLiteral("Bad Gateway");
    case 503: return QStringLiteral("Service Unavailable");
    case 504: return QStringLiteral("Gateway Timeout");
    default: return {};
    }
}

struct UrlParts {
    QString head;
    QString query;
    QString fragment;
};

// Split on the first ? and the first #, without asking QUrl to parse it.
// A template such as {{host}}/v1 is not a URL yet, and QUrl would mangle it.
UrlParts splitUrl(const QString &url) {
    const int hash = url.indexOf(QLatin1Char('#'));
    const QString fragment = hash < 0 ? QString() : url.mid(hash);
    const QString main = hash < 0 ? url : url.left(hash);
    const int query = main.indexOf(QLatin1Char('?'));
    if (query < 0)
        return {main, {}, fragment};
    return {main.left(query), main.mid(query + 1), fragment};
}

// Percent-encode, but leave {{name}} alone so a variable survives a round
// trip through the query editor.
QString encodeKeepingVars(const QString &text) {
    QString out;
    int i = 0;
    while (i < text.size()) {
        const int start = text.indexOf(QStringLiteral("{{"), i);
        if (start < 0) {
            out += QString::fromUtf8(QUrl::toPercentEncoding(text.mid(i)));
            break;
        }
        out += QString::fromUtf8(QUrl::toPercentEncoding(text.mid(i, start - i)));
        const int end = text.indexOf(QStringLiteral("}}"), start + 2);
        if (end < 0) {
            out += QString::fromUtf8(QUrl::toPercentEncoding(text.mid(start)));
            break;
        }
        out += text.mid(start, end + 2 - start);
        i = end + 2;
    }
    return out;
}

QString decodeComponent(const QString &text) {
    return QUrl::fromPercentEncoding(text.toUtf8());
}

QVector<Pair> parseQuery(const QString &query) {
    QVector<Pair> pairs;
    if (query.isEmpty())
        return pairs;
    for (const QString &part : query.split(QLatin1Char('&'))) {
        if (part.isEmpty())
            continue;
        const int eq = part.indexOf(QLatin1Char('='));
        const QString key = eq < 0 ? part : part.left(eq);
        const QString value = eq < 0 ? QString() : part.mid(eq + 1);
        pairs.append({decodeComponent(key), decodeComponent(value), true});
    }
    return pairs;
}

QString buildQuery(const QVector<Pair> &pairs) {
    QStringList parts;
    for (const Pair &pair : pairs) {
        if (!pair.included || pair.key.isEmpty())
            continue;
        parts << encodeKeepingVars(pair.key) + QLatin1Char('=') + encodeKeepingVars(pair.value);
    }
    return parts.join(QLatin1Char('&'));
}

QJsonArray pairsToJson(const QVector<Pair> &pairs) {
    QJsonArray array;
    for (const Pair &pair : pairs)
        array.append(QJsonObject{{QStringLiteral("key"), pair.key},
                                 {QStringLiteral("value"), pair.value},
                                 {QStringLiteral("on"), pair.included}});
    return array;
}

QVector<Pair> pairsFromJson(const QJsonArray &array) {
    QVector<Pair> pairs;
    for (const QJsonValue &value : array) {
        const QJsonObject object = value.toObject();
        pairs.append({object.value(QStringLiteral("key")).toString(),
                      object.value(QStringLiteral("value")).toString(),
                      object.value(QStringLiteral("on")).toBool(true)});
    }
    return pairs;
}

bool isUtf8(const QByteArray &bytes) {
    if (bytes.contains('\0'))
        return false;
    QStringDecoder decoder(QStringDecoder::Utf8);
    decoder.decode(bytes);
    return !decoder.hasError();
}

} // namespace

Backend::Backend(const QString &storageFile, QObject *parent)
    : QAbstractListModel(parent), m_params(new PairModel(this)), m_headers(new PairModel(this)),
      m_variables(new PairModel(this)) {
    m_timeout.setSingleShot(true);
    connect(&m_timeout, &QTimer::timeout, this, [this] {
        if (!m_reply)
            return;
        m_timedOut = true;
        m_reply->abort();
    });

    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(400);
    connect(&m_saveTimer, &QTimer::timeout, this, &Backend::saveNow);

    m_copiedTimer.setSingleShot(true);
    m_copiedTimer.setInterval(1200);
    connect(&m_copiedTimer, &QTimer::timeout, this, [this] {
        m_copied = false;
        emit copiedChanged();
    });

    connect(m_params, &PairModel::edited, this, [this] {
        if (!hasCurrent())
            return;
        m_requests[m_current].params = m_params->pairs();
        rewriteUrlFromParams();
        clearError();
        scheduleSave();
    });
    connect(m_headers, &PairModel::edited, this, [this] {
        if (!hasCurrent())
            return;
        m_requests[m_current].headers = m_headers->pairs();
        clearError();
        scheduleSave();
    });
    connect(m_variables, &PairModel::edited, this, [this] { scheduleSave(); });

    // The look harness must not open the user's collection, and the picture
    // needs made-up content rather than an empty window.
    if (qEnvironmentVariableIsSet("OMARCHY_LOOK_SCREENSHOT")) {
        m_persist = false;
        loadDemo();
        return;
    }

    m_file = storageFile;
    if (m_file.isEmpty())
        m_file = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/collection.json");
    load();
}

Backend::~Backend() {
    m_timeout.stop();
    m_saveTimer.stop();
    if (m_reply) {
        m_reply->disconnect(this);
        m_reply->abort();
        m_reply->deleteLater();
        m_reply = nullptr;
    }
}

int Backend::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : m_requests.size();
}

QVariant Backend::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_requests.size())
        return {};
    const Request &request = m_requests.at(index.row());
    switch (role) {
    case NameRole:
        return request.name;
    case MethodRole:
        return request.method;
    default:
        return {};
    }
}

QHash<int, QByteArray> Backend::roleNames() const {
    return {{NameRole, "name"}, {MethodRole, "method"}};
}

int Backend::maxMegabytes() const {
    return kMaxBody / (1024 * 1024);
}

void Backend::setCurrentIndex(int index) {
    if (index < -1 || index >= m_requests.size())
        index = -1;
    if (index == m_current)
        return;
    commitEditors();
    cancel();
    clearResponse();
    m_current = index;
    loadEditors();
    emit currentIndexChanged();
    emit currentChanged();
    emit urlChanged();
}

void Backend::setName(const QString &name) {
    if (!hasCurrent() || m_requests.at(m_current).name == name)
        return;
    m_requests[m_current].name = name;
    const QModelIndex idx = index(m_current);
    emit dataChanged(idx, idx, {NameRole});
    emit currentChanged();
    clearError();
    scheduleSave();
}

void Backend::setMethod(const QString &method) {
    const QString upper = method.toUpper();
    if (!hasCurrent() || !methods().contains(upper) || m_requests.at(m_current).method == upper)
        return;
    m_requests[m_current].method = upper;
    const QModelIndex idx = index(m_current);
    emit dataChanged(idx, idx, {MethodRole});
    emit currentChanged();
    clearError();
    scheduleSave();
}

void Backend::setUrl(const QString &url) {
    if (!hasCurrent() || m_requests.at(m_current).url == url)
        return;
    m_requests[m_current].url = url;
    syncParamsFromUrl();
    emit urlChanged();
    clearError();
    scheduleSave();
}

void Backend::setBody(const QString &body) {
    if (!hasCurrent() || m_requests.at(m_current).body == body)
        return;
    m_requests[m_current].body = body;
    emit currentChanged();
    clearError();
    scheduleSave();
}

void Backend::setContentType(const QString &contentType) {
    if (!hasCurrent() || m_requests.at(m_current).contentType == contentType)
        return;
    m_requests[m_current].contentType = contentType;
    emit currentChanged();
    scheduleSave();
}

void Backend::setAuth(const QString &auth) {
    if (!hasCurrent() || (auth != QLatin1String("none") && auth != QLatin1String("bearer") && auth != QLatin1String("basic")))
        return;
    if (m_requests.at(m_current).auth == auth)
        return;
    m_requests[m_current].auth = auth;
    emit currentChanged();
    clearError();
    scheduleSave();
}

void Backend::setToken(const QString &token) {
    if (!hasCurrent() || m_requests.at(m_current).token == token)
        return;
    m_requests[m_current].token = token;
    emit currentChanged();
    clearError();
    scheduleSave();
}

void Backend::setUsername(const QString &username) {
    if (!hasCurrent() || m_requests.at(m_current).username == username)
        return;
    m_requests[m_current].username = username;
    emit currentChanged();
    clearError();
    scheduleSave();
}

void Backend::setPassword(const QString &password) {
    if (!hasCurrent() || m_requests.at(m_current).password == password)
        return;
    m_requests[m_current].password = password;
    emit currentChanged();
    clearError();
    scheduleSave();
}

void Backend::setShowPretty(bool pretty) {
    if (m_showPretty == pretty)
        return;
    m_showPretty = pretty;
    emit responseChanged();
}

int Backend::addRequest() {
    Request request;
    request.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    request.method = QStringLiteral("GET");
    request.headers = {{QStringLiteral("Accept"), QStringLiteral("application/json"), true}};
    const int row = m_requests.size();
    beginInsertRows({}, row, row);
    m_requests.append(request);
    endInsertRows();
    emit requestsChanged();
    setCurrentIndex(row);
    scheduleSave();
    emit requestAdded();
    return row;
}

void Backend::duplicateRequest() {
    if (!hasCurrent())
        return;
    commitEditors();
    Request copy = m_requests.at(m_current);
    copy.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QString suffix = tr("copy");
    copy.name = copy.name.isEmpty() ? suffix : copy.name + QLatin1Char(' ') + suffix;
    const int row = m_requests.size();
    beginInsertRows({}, row, row);
    m_requests.append(copy);
    endInsertRows();
    emit requestsChanged();
    setCurrentIndex(row);
    scheduleSave();
    emit requestAdded();
}

void Backend::deleteRequest() {
    if (!hasCurrent())
        return;
    cancel();
    const int row = m_current;
    beginRemoveRows({}, row, row);
    m_requests.removeAt(row);
    endRemoveRows();
    m_current = -1;
    emit requestsChanged();
    const int next = m_requests.isEmpty() ? -1 : qMin(row, m_requests.size() - 1);
    if (next < 0) {
        loadEditors();
        clearResponse();
        emit currentIndexChanged();
        emit currentChanged();
        emit urlChanged();
    } else {
        setCurrentIndex(next);
    }
    scheduleSave();
}

void Backend::selectNext() {
    if (m_requests.isEmpty())
        return;
    setCurrentIndex(m_current < 0 ? 0 : qMin(m_current + 1, m_requests.size() - 1));
}

void Backend::selectPrevious() {
    if (m_requests.isEmpty())
        return;
    setCurrentIndex(m_current < 0 ? 0 : qMax(m_current - 1, 0));
}

void Backend::sendOrCancel() {
    if (m_busy)
        cancel();
    else
        send();
}

void Backend::cancel() {
    if (!m_reply)
        return;
    m_cancelQuiet = true;
    QNetworkReply *reply = m_reply;
    m_reply = nullptr;
    reply->disconnect(this);
    reply->abort();
    reply->deleteLater();
    m_timeout.stop();
    if (m_busy) {
        m_busy = false;
        emit busyChanged();
    }
}

void Backend::send() {
    if (!hasCurrent()) {
        setError(QStringLiteral("no-request"), {});
        return;
    }
    commitEditors();
    cancel();
    clearResponse();
    clearError();

    const Request &request = m_requests.at(m_current);
    QStringList missing;
    const QString urlText = substitute(request.url.trimmed(), &missing);
    const QString bodyText = substitute(request.body, &missing);
    const QString token = substitute(request.token, &missing);
    const QString username = substitute(request.username, &missing);
    const QString password = substitute(request.password, &missing);

    struct Header {
        QString key;
        QString value;
    };
    QList<Header> headers;
    for (const Pair &pair : request.headers) {
        if (!pair.included || pair.key.trimmed().isEmpty())
            continue;
        headers.append({pair.key.trimmed(), substitute(pair.value, &missing)});
    }
    missing.removeDuplicates();
    if (!missing.isEmpty()) {
        setError(QStringLiteral("unknown-variable"), missing.join(QStringLiteral(", ")));
        return;
    }
    if (urlText.isEmpty()) {
        setError(QStringLiteral("empty-url"), {});
        return;
    }

    const QUrl url(urlText, QUrl::TolerantMode);
    if (!url.isValid() || (url.scheme() != QLatin1String("http") && url.scheme() != QLatin1String("https"))
        || url.host().isEmpty()) {
        setError(QStringLiteral("bad-url"), {});
        return;
    }
    if (request.auth == QLatin1String("bearer") && token.trimmed().isEmpty()) {
        setError(QStringLiteral("empty-token"), {});
        return;
    }
    if (request.auth == QLatin1String("basic") && username.isEmpty()) {
        setError(QStringLiteral("empty-username"), {});
        return;
    }

    QNetworkRequest network(url);
    network.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QVariant::fromValue(QNetworkRequest::NoLessSafeRedirectPolicy));
    network.setMaximumRedirectsAllowed(8);

    bool hasContentType = false;
    bool hasUserAgent = false;
    for (const Header &header : headers) {
        if (header.key.compare(QLatin1String("Authorization"), Qt::CaseInsensitive) == 0 && request.auth != QLatin1String("none"))
            continue;
        if (header.key.compare(QLatin1String("Content-Type"), Qt::CaseInsensitive) == 0)
            hasContentType = true;
        if (header.key.compare(QLatin1String("User-Agent"), Qt::CaseInsensitive) == 0)
            hasUserAgent = true;
        network.setRawHeader(header.key.toUtf8(), header.value.toUtf8());
    }
    if (!hasUserAgent)
        network.setRawHeader("User-Agent", "omapi/0.1.0");
    // Auth is applied after the user's headers so a Bearer or Basic choice
    // wins over a stale Authorization row.
    if (request.auth == QLatin1String("bearer"))
        network.setRawHeader("Authorization", "Bearer " + token.toUtf8());
    else if (request.auth == QLatin1String("basic"))
        network.setRawHeader("Authorization", "Basic " + (username + QLatin1Char(':') + password).toUtf8().toBase64());

    const QByteArray body = bodyText.toUtf8();
    if (!body.isEmpty() && !request.contentType.isEmpty() && !hasContentType)
        network.setRawHeader("Content-Type", request.contentType.toUtf8());

    m_timedOut = false;
    m_tooLarge = false;
    m_cancelQuiet = false;
    m_elapsed.start();
    m_reply = m_nam.sendCustomRequest(network, request.method.toUtf8(), body);
    if (!m_reply) {
        setError(QStringLiteral("network"), QStringLiteral("Could not start the request"));
        return;
    }
    m_busy = true;
    emit busyChanged();
    m_timeout.start(m_timeoutMs);

    connect(m_reply, &QNetworkReply::downloadProgress, this, [this](qint64 received, qint64 total) {
        if ((received > kMaxBody || total > kMaxBody) && m_reply && !m_tooLarge) {
            m_tooLarge = true;
            m_reply->abort();
        }
    });
    connect(m_reply, &QNetworkReply::finished, this, &Backend::onFinished);
}

void Backend::onFinished() {
    auto *reply = qobject_cast<QNetworkReply *>(sender());
    if (!reply)
        return;
    reply->deleteLater();
    if (m_reply == reply)
        m_reply = nullptr;
    m_timeout.stop();
    const bool quiet = m_cancelQuiet;
    m_cancelQuiet = false;
    if (m_busy) {
        m_busy = false;
        emit busyChanged();
    }
    if (quiet)
        return;
    if (m_timedOut) {
        setError(QStringLiteral("timeout"), {});
        return;
    }
    if (m_tooLarge) {
        setError(QStringLiteral("too-large"), {});
        return;
    }

    const QVariant statusValue = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
    if (!statusValue.isValid()) {
        setError(QStringLiteral("network"), reply->errorString());
        return;
    }

    const QByteArray bytes = reply->readAll();
    if (bytes.size() > kMaxBody) {
        setError(QStringLiteral("too-large"), {});
        return;
    }

    m_status = statusValue.toInt();
    m_statusText = reasonPhrase(m_status);
    m_elapsedMs = int(m_elapsed.elapsed());
    m_sizeBytes = bytes.size();
    m_finalUrl = reply->url().toString(QUrl::FullyEncoded);
    QStringList lines;
    for (const auto &header : reply->rawHeaderPairs()) {
        lines << QString::fromUtf8(header.first) + QStringLiteral(": ") + QString::fromUtf8(header.second);
    }
    m_responseHeadersText = lines.join(QLatin1Char('\n'));

    if (!isUtf8(bytes)) {
        m_binary = true;
        m_body.clear();
        m_pretty.clear();
        m_json = false;
    } else {
        m_binary = false;
        m_body = QString::fromUtf8(bytes);
        QJsonParseError parseError;
        const QJsonDocument document = QJsonDocument::fromJson(bytes, &parseError);
        m_json = parseError.error == QJsonParseError::NoError && (document.isObject() || document.isArray());
        m_pretty = m_json ? QString::fromUtf8(document.toJson(QJsonDocument::Indented)) : QString();
    }
    m_showPretty = m_json;
    m_hasResponse = true;
    clearError();
    emit responseChanged();
}

bool Backend::saveNow() {
    m_saveTimer.stop();
    // The look harness sets this to open the quit question without a
    // writable collection. A normal launch never does.
    if (!m_persist)
        return qEnvironmentVariable("OMAPI_LOOK_UNSAVED") != QLatin1String("1");
    if (m_blockSave || m_file.isEmpty())
        return false;
    commitEditors();
    QDir().mkpath(QFileInfo(m_file).absolutePath());
    // Direct write is off so a directory that cannot hold a temp file fails
    // the save instead of truncating the collection and rewriting it in place.
    QSaveFile file(m_file);
    file.setDirectWriteFallback(false);
    const QByteArray data = QJsonDocument(toJson()).toJson(QJsonDocument::Indented);
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) {
        failSave(file.errorString());
        return false;
    }
    if (m_saveFailed) {
        m_saveFailed = false;
        m_saveError.clear();
        emit saveFailedChanged();
    }
    return true;
}

void Backend::copyToClipboard(const QString &text) {
    if (text.isEmpty() || !QGuiApplication::clipboard())
        return;
    QGuiApplication::clipboard()->setText(text);
    m_copied = true;
    emit copiedChanged();
    m_copiedTimer.start();
}

void Backend::load() {
    if (!QFile::exists(m_file))
        return;
    QFile file(m_file);
    if (!file.open(QIODevice::ReadOnly)) {
        m_blockSave = true;
        failSave(file.errorString());
        return;
    }
    const QByteArray bytes = file.readAll();
    if (!readCollection(bytes)) {
        m_blockSave = true;
        failSave(tr("Saved requests could not be read"));
        return;
    }
    if (!m_requests.isEmpty())
        setCurrentIndex(0);
}

void Backend::loadDemo() {
    m_variables->setPairs({{QStringLiteral("host"), QStringLiteral("https://api.example.com"), true}});
    Request list;
    list.id = QStringLiteral("demo-list");
    list.name = tr("List users");
    list.method = QStringLiteral("GET");
    list.url = QStringLiteral("{{host}}/v1/users?active=true");
    list.params = {{QStringLiteral("active"), QStringLiteral("true"), true}};
    list.headers = {{QStringLiteral("Accept"), QStringLiteral("application/json"), true}};
    list.auth = QStringLiteral("bearer");
    list.token = QStringLiteral("example-token");

    Request create;
    create.id = QStringLiteral("demo-create");
    create.name = tr("Create user");
    create.method = QStringLiteral("POST");
    create.url = QStringLiteral("{{host}}/v1/users");
    create.headers = {{QStringLiteral("Accept"), QStringLiteral("application/json"), true}};
    create.contentType = QStringLiteral("application/json");
    create.body = QStringLiteral("{\n  \"name\": \"Grace Hopper\",\n  \"active\": true\n}");
    create.auth = QStringLiteral("bearer");
    create.token = QStringLiteral("example-token");

    Request health;
    health.id = QStringLiteral("demo-health");
    health.name = tr("Health");
    health.method = QStringLiteral("GET");
    health.url = QStringLiteral("{{host}}/health");

    beginResetModel();
    m_requests = {list, create, health};
    endResetModel();
    emit requestsChanged();
    setCurrentIndex(0);

    const QByteArray body = QByteArrayLiteral("{\n  \"users\": [\n    {\"id\": 1, \"name\": \"Ada Lovelace\", \"active\": true},\n    {\"id\": 2, \"name\": \"Grace Hopper\", \"active\": true}\n  ]\n}");
    m_status = 200;
    m_statusText = reasonPhrase(200);
    m_elapsedMs = 128;
    m_sizeBytes = body.size();
    m_finalUrl = QStringLiteral("https://api.example.com/v1/users?active=true");
    m_responseHeadersText = QStringLiteral("content-type: application/json\nx-request-id: demo-7f3a");
    m_body = QString::fromUtf8(body);
    m_pretty = m_body;
    m_json = true;
    m_showPretty = true;
    m_binary = false;
    m_hasResponse = true;
    emit responseChanged();
    if (qEnvironmentVariable("OMAPI_LOOK_UNSAVED") == QLatin1String("1"))
        failSave(tr("Read-only folder"));
}

void Backend::scheduleSave() {
    if (m_persist && !m_blockSave)
        m_saveTimer.start();
}

void Backend::failSave(const QString &error) {
    m_saveFailed = true;
    m_saveError = error;
    emit saveFailedChanged();
}

void Backend::loadEditors() {
    if (!hasCurrent()) {
        m_params->setPairs({});
        m_headers->setPairs({});
        return;
    }
    const Request &request = m_requests.at(m_current);
    m_params->setPairs(request.params);
    m_headers->setPairs(request.headers);
}

void Backend::commitEditors() {
    if (!hasCurrent())
        return;
    m_requests[m_current].params = m_params->pairs();
    m_requests[m_current].headers = m_headers->pairs();
}

void Backend::syncParamsFromUrl() {
    if (!hasCurrent())
        return;
    const QVector<Pair> parsed = parseQuery(splitUrl(m_requests.at(m_current).url).query);
    if (parsed == m_params->pairs())
        return;
    m_params->setPairs(parsed);
    m_requests[m_current].params = parsed;
}

void Backend::rewriteUrlFromParams() {
    if (!hasCurrent())
        return;
    const UrlParts parts = splitUrl(m_requests.at(m_current).url);
    const QString query = buildQuery(m_params->pairs());
    QString url = parts.head;
    if (!query.isEmpty())
        url += QLatin1Char('?') + query;
    url += parts.fragment;
    if (url == m_requests.at(m_current).url)
        return;
    m_requests[m_current].url = url;
    emit urlChanged();
}

void Backend::clearResponse() {
    if (!m_hasResponse && m_status == 0 && m_body.isEmpty() && m_finalUrl.isEmpty())
        return;
    m_hasResponse = false;
    m_status = 0;
    m_statusText.clear();
    m_elapsedMs = 0;
    m_sizeBytes = 0;
    m_finalUrl.clear();
    m_body.clear();
    m_pretty.clear();
    m_responseHeadersText.clear();
    m_json = false;
    m_binary = false;
    emit responseChanged();
}

void Backend::clearError() {
    if (m_errorCode.isEmpty() && m_errorDetail.isEmpty())
        return;
    m_errorCode.clear();
    m_errorDetail.clear();
    emit errorChanged();
}

void Backend::setError(const QString &code, const QString &detail) {
    m_errorCode = code;
    m_errorDetail = detail;
    emit errorChanged();
}

QString Backend::substitute(const QString &input, QStringList *missing) const {
    QString out;
    const QVector<Pair> variables = m_variables->pairs();
    for (int i = 0; i < input.size();) {
        if (input.at(i) == QLatin1Char('{') && i + 1 < input.size() && input.at(i + 1) == QLatin1Char('{')) {
            const int end = input.indexOf(QStringLiteral("}}"), i + 2);
            if (end < 0) {
                out += input.at(i);
                ++i;
                continue;
            }
            const QString name = input.mid(i + 2, end - (i + 2)).trimmed();
            const auto found = std::find_if(variables.cbegin(), variables.cend(), [&](const Pair &pair) {
                return pair.included && pair.key == name;
            });
            if (found == variables.cend()) {
                if (missing && !name.isEmpty())
                    missing->append(name);
                out += input.mid(i, end + 2 - i);
            } else {
                out += found->value;
            }
            i = end + 2;
        } else {
            out += input.at(i);
            ++i;
        }
    }
    return out;
}

QJsonObject Backend::toJson() const {
    QJsonArray requests;
    for (const Request &request : m_requests) {
        requests.append(QJsonObject{{QStringLiteral("id"), request.id},
                                    {QStringLiteral("name"), request.name},
                                    {QStringLiteral("method"), request.method},
                                    {QStringLiteral("url"), request.url},
                                    {QStringLiteral("params"), pairsToJson(request.params)},
                                    {QStringLiteral("headers"), pairsToJson(request.headers)},
                                    {QStringLiteral("body"), request.body},
                                    {QStringLiteral("contentType"), request.contentType},
                                    {QStringLiteral("auth"), request.auth},
                                    {QStringLiteral("token"), request.token},
                                    {QStringLiteral("username"), request.username},
                                    {QStringLiteral("password"), request.password}});
    }
    return {{QStringLiteral("version"), 1},
            {QStringLiteral("variables"), pairsToJson(m_variables->pairs())},
            {QStringLiteral("requests"), requests}};
}

bool Backend::readCollection(const QByteArray &bytes) {
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(bytes, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject())
        return false;
    const QJsonObject root = document.object();
    if (root.value(QStringLiteral("version")).toInt(1) > 1)
        return false;

    QVector<Request> requests;
    for (const QJsonValue &value : root.value(QStringLiteral("requests")).toArray()) {
        const QJsonObject object = value.toObject();
        Request request;
        request.id = object.value(QStringLiteral("id")).toString();
        if (request.id.isEmpty())
            request.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        request.name = object.value(QStringLiteral("name")).toString();
        request.method = object.value(QStringLiteral("method")).toString(QStringLiteral("GET")).toUpper();
        if (!methods().contains(request.method))
            request.method = QStringLiteral("GET");
        request.url = object.value(QStringLiteral("url")).toString();
        request.params = pairsFromJson(object.value(QStringLiteral("params")).toArray());
        request.headers = pairsFromJson(object.value(QStringLiteral("headers")).toArray());
        request.body = object.value(QStringLiteral("body")).toString();
        request.contentType = object.value(QStringLiteral("contentType")).toString();
        request.auth = object.value(QStringLiteral("auth")).toString(QStringLiteral("none"));
        if (request.auth != QLatin1String("bearer") && request.auth != QLatin1String("basic"))
            request.auth = QStringLiteral("none");
        request.token = object.value(QStringLiteral("token")).toString();
        request.username = object.value(QStringLiteral("username")).toString();
        request.password = object.value(QStringLiteral("password")).toString();
        requests.append(request);
    }

    beginResetModel();
    m_requests = requests;
    m_current = -1;
    endResetModel();
    m_variables->setPairs(pairsFromJson(root.value(QStringLiteral("variables")).toArray()));
    emit requestsChanged();
    return true;
}
