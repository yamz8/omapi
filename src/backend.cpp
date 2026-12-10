#include "backend.h"

#include "auth.h"
#include "body.h"
#include "cookies.h"
#include "curl.h"
#include "docs.h"
#include "environments.h"
#include "folders.h"
#include "highlighter.h"
#include "portalfilepicker.h"
#include "history.h"
#include "postman.h"

#include <QClipboard>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkRequest>
#include <QHash>
#include <QQuickTextDocument>
#include <QUrlQuery>
#include <QScopeGuard>
#include <QRegularExpression>
#include <QCoreApplication>
#include <QNetworkCookie>
#include <functional>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QStringDecoder>
#include <QUrl>
#include <QUuid>

namespace {

constexpr int kMaxBody = 8 * 1024 * 1024;

const QStringList &methods() {
    static const QStringList names{"GET", "POST", "PUT", "PATCH", "DELETE", "HEAD", "OPTIONS"};
    return names;
}

// The seven in the list, or any other HTTP token: an imported PROPFIND or
// PURGE is sent as written and survives a save.
bool isMethod(const QString &method) {
    if (methods().contains(method))
        return true;
    static const QRegularExpression token(QStringLiteral("^[A-Z][A-Z0-9_-]{0,31}$"));
    return token.match(method).hasMatch();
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

QJsonArray checksToJson(const QVector<Check> &checks) {
    QJsonArray array;
    for (const Check &check : checks)
        array.append(QJsonObject{{QStringLiteral("kind"), check.kind},
                                 {QStringLiteral("path"), check.path},
                                 {QStringLiteral("expected"), check.expected}});
    return array;
}

QVector<Check> checksFromJson(const QJsonArray &array) {
    QVector<Check> checks;
    for (const QJsonValue &value : array) {
        const QJsonObject object = value.toObject();
        const QString kind = object.value(QStringLiteral("kind")).toString();
        if (kind != QLatin1String("status") && kind != QLatin1String("header") && kind != QLatin1String("json"))
            continue;
        checks.append({kind, object.value(QStringLiteral("path")).toString(),
                       object.value(QStringLiteral("expected")).toString()});
    }
    return checks;
}

// A hand-edited file can name a parent that is missing or that loops. Those
// folders would never show up under the root, so the loop is cut and a missing
// parent is treated as the root. A request pointing at a folder that is not
// there comes back to the root for the same reason: hiding it would look like
// the collection lost a request.
void normalizeFolders(QVector<Folder> *folders, QVector<Request> *requests) {
    QSet<QString> ids;
    QVector<Folder> unique;
    for (Folder folder : *folders) {
        folder.name = folder.name.trimmed();
        if (folder.id.isEmpty())
            folder.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        if (ids.contains(folder.id))
            continue;
        ids.insert(folder.id);
        unique.append(folder);
    }
    QHash<QString, QString> parentOf;
    for (const Folder &folder : unique)
        parentOf.insert(folder.id, folder.parentId);
    for (Folder &folder : unique) {
        QString parent = folder.parentId;
        if (parent == folder.id || !ids.contains(parent))
            parent.clear();
        QSet<QString> seen{folder.id};
        QString current = parent;
        while (!current.isEmpty()) {
            if (seen.contains(current)) {
                parent.clear();
                break;
            }
            seen.insert(current);
            current = parentOf.value(current);
        }
        folder.parentId = parent;
        parentOf[folder.id] = parent;
    }
    for (Request &request : *requests) {
        if (!request.folderId.isEmpty() && !ids.contains(request.folderId))
            request.folderId.clear();
    }
    *folders = unique;
}

// One level of the flat folder list, as the nested tree findById walks. Folders
// come before requests so a shared id resolves to the folder, matching findById's
// parent-before-child rule.
QVector<CollectionNode> nodesUnder(const QString &parentId, const QVector<Folder> &folders,
                                   const QVector<Request> &requests, QSet<QString> *visiting) {
    QVector<CollectionNode> nodes;
    for (const Folder &folder : folders) {
        if (folder.parentId != parentId || folder.id.isEmpty() || visiting->contains(folder.id))
            continue;
        CollectionNode node;
        node.id = folder.id;
        node.name = folder.name;
        node.folder = true;
        visiting->insert(folder.id);
        node.children = nodesUnder(folder.id, folders, requests, visiting);
        visiting->remove(folder.id);
        nodes.append(node);
    }
    for (const Request &request : requests) {
        if (request.folderId != parentId)
            continue;
        CollectionNode node;
        node.id = request.id;
        node.name = request.name;
        node.request = request;
        nodes.append(node);
    }
    return nodes;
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

// Re-indents JSON that already parsed. QJsonDocument would sort the keys and
// rewrite the numbers, and a response should read in the order it was sent.
QString indentJson(const QString &json) {
    QString out;
    out.reserve(json.size() * 2);
    int depth = 0;
    bool inString = false;
    bool escaped = false;
    const auto newline = [&out, &depth] {
        out += QLatin1Char('\n');
        out += QString(depth * 2, QLatin1Char(' '));
    };
    for (int i = 0; i < json.size(); ++i) {
        const QChar c = json.at(i);
        if (inString) {
            out += c;
            if (escaped)
                escaped = false;
            else if (c == QLatin1Char('\\'))
                escaped = true;
            else if (c == QLatin1Char('"'))
                inString = false;
            continue;
        }
        if (c.isSpace())
            continue;
        if (c == QLatin1Char('"')) {
            inString = true;
            out += c;
        } else if (c == QLatin1Char('{') || c == QLatin1Char('[')) {
            int next = i + 1;
            while (next < json.size() && json.at(next).isSpace())
                ++next;
            out += c;
            // An empty object or array stays on its line.
            if (next < json.size() && (json.at(next) == QLatin1Char('}') || json.at(next) == QLatin1Char(']'))) {
                out += json.at(next);
                i = next;
                continue;
            }
            ++depth;
            newline();
        } else if (c == QLatin1Char('}') || c == QLatin1Char(']')) {
            depth = qMax(0, depth - 1);
            newline();
            out += c;
        } else if (c == QLatin1Char(',')) {
            out += c;
            newline();
        } else if (c == QLatin1Char(':')) {
            out += QLatin1String(": ");
        } else {
            out += c;
        }
    }
    return out;
}

bool isUtf8(const QByteArray &bytes) {
    if (bytes.contains('\0'))
        return false;
    // An invalid sequence decodes to U+FFFD, which does not encode back to the same bytes.
    // A byte order mark is dropped by the decoder, so it is left out of the comparison.
    const QByteArray body = bytes.startsWith("\xEF\xBB\xBF") ? bytes.mid(3) : bytes;
    return QString::fromUtf8(bytes).toUtf8() == body;
}

} // namespace

Backend::Backend(const QString &storageFile, QObject *parent)
    : QAbstractListModel(parent), m_params(new PairModel(this)), m_headers(new PairModel(this)),
      m_variables(new PairModel(this)), m_form(new PairModel(this)),
      m_environmentVariables(new PairModel(this)) {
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
    connect(m_environmentVariables, &PairModel::edited, this, [this] {
        if (environmentRow(m_activeId) < 0)
            return;
        commitEnvironmentEditor();
        scheduleSave();
    });
    connect(m_form, &PairModel::edited, this, [this] {
        if (!hasCurrent())
            return;
        m_requests[m_current].formFields = m_form->pairs();
        scheduleSave();
    });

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
    // The jar is owned by the access manager. An empty path is refused by
    // save(), so the look harness cannot write the user's cookies.
    m_cookies = new CookieJar(m_persist ? QFileInfo(m_file).absolutePath() + QStringLiteral("/cookies.json") : QString());
    m_cookies->load();
    m_nam.setCookieJar(m_cookies);
    load();
    refreshHistory();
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
    case IdRole:
        return request.id;
    case FolderIdRole:
        return request.folderId;
    default:
        return {};
    }
}

QHash<int, QByteArray> Backend::roleNames() const {
    return {{NameRole, "name"}, {MethodRole, "method"}, {IdRole, "id"}, {FolderIdRole, "folderId"}};
}

QVariantList Backend::folders() const {
    QVariantList list;
    for (const Folder &folder : m_folders) {
        list.append(QVariantMap{{QStringLiteral("id"), folder.id},
                                {QStringLiteral("name"), folder.name},
                                {QStringLiteral("parentId"), folder.parentId}});
    }
    return list;
}

QString Backend::currentFolderName() const {
    const int index = folderIndex(m_currentFolderId);
    return index < 0 ? QString() : m_folders.at(index).name;
}

QVariantList Backend::requestSummaries() const {
    QVariantList list;
    for (int i = 0; i < m_requests.size(); ++i) {
        const Request &request = m_requests.at(i);
        list.append(QVariantMap{{QStringLiteral("index"), i},
                                {QStringLiteral("id"), request.id},
                                {QStringLiteral("name"), request.name},
                                {QStringLiteral("method"), request.method},
                                {QStringLiteral("folderId"), request.folderId}});
    }
    return list;
}

int Backend::folderIndex(const QString &id) const {
    if (id.isEmpty())
        return -1;
    for (int i = 0; i < m_folders.size(); ++i) {
        if (m_folders.at(i).id == id)
            return i;
    }
    return -1;
}

int Backend::requestIndexById(const QString &id) const {
    if (id.isEmpty())
        return -1;
    for (int i = 0; i < m_requests.size(); ++i) {
        if (m_requests.at(i).id == id)
            return i;
    }
    return -1;
}

void Backend::setCurrentFolder(const QString &id) {
    if (m_currentFolderId == id)
        return;
    m_currentFolderId = id;
    emit currentFolderIdChanged();
}

bool Backend::containsFolder(const QString &id) const {
    if (id.isEmpty())
        return false;
    // The flat list is what the file stores. findById is how a nested tree
    // answers "is this a folder", so a request id cannot be opened as one.
    QSet<QString> visiting;
    QVector<CollectionNode> roots = nodesUnder(QString(), m_folders, m_requests, &visiting);
    const CollectionNode *found = findById(roots, id);
    return found && found->folder;
}

QVector<int> Backend::indexesInCurrentFolder() const {
    QVector<int> rows;
    for (int i = 0; i < m_requests.size(); ++i) {
        if (m_requests.at(i).folderId == m_currentFolderId)
            rows.append(i);
    }
    return rows;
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
    emit checksChanged();
}

void Backend::setName(const QString &name) {
    if (!hasCurrent() || m_requests.at(m_current).name == name)
        return;
    m_requests[m_current].name = name;
    const QModelIndex idx = index(m_current);
    emit dataChanged(idx, idx, {NameRole});
    emit currentChanged();
    emit requestsChanged();
    clearError();
    scheduleSave();
}

void Backend::setMethod(const QString &method) {
    const QString upper = method.toUpper();
    if (!hasCurrent() || !isMethod(upper) || m_requests.at(m_current).method == upper)
        return;
    m_requests[m_current].method = upper;
    const QModelIndex idx = index(m_current);
    emit dataChanged(idx, idx, {MethodRole});
    emit currentChanged();
    emit requestsChanged();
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
    const bool known = auth == QLatin1String("none") || auth == QLatin1String("bearer") || auth == QLatin1String("basic")
        || auth == QLatin1String("apikey") || auth == QLatin1String("oauth");
    if (!hasCurrent() || !known)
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

QStringList Backend::environmentNames() const {
    QStringList names;
    names.reserve(m_environments.size());
    for (const StoredEnvironment &env : m_environments)
        names.append(env.name);
    return names;
}

int Backend::environmentRow(const QString &id) const {
    if (id.isEmpty())
        return -1;
    for (int i = 0; i < m_environments.size(); ++i) {
        if (m_environments.at(i).id == id)
            return i;
    }
    return -1;
}

int Backend::activeEnvironmentIndex() const {
    const int row = environmentRow(m_activeId);
    return row < 0 ? 0 : row + 1;
}

QString Backend::activeEnvironmentName() const {
    const int row = environmentRow(m_activeId);
    return row < 0 ? QString() : m_environments.at(row).name;
}

void Backend::loadEnvironmentEditor() {
    const int row = environmentRow(m_activeId);
    m_environmentVariables->setPairs(row < 0 ? QVector<Pair>{} : m_environments.at(row).variables);
}

void Backend::commitEnvironmentEditor() {
    const int row = environmentRow(m_activeId);
    if (row < 0)
        return;
    m_environments[row].variables = m_environmentVariables->pairs();
}

QString Backend::freshEnvironmentName() const {
    const QString base = tr("New environment");
    auto taken = [&](const QString &name) {
        for (const StoredEnvironment &env : m_environments)
            if (env.name == name)
                return true;
        return false;
    };
    if (!taken(base))
        return base;
    for (int n = 2; n < 10000; ++n) {
        const QString name = base + QLatin1Char(' ') + QString::number(n);
        if (!taken(name))
            return name;
    }
    return base;
}

void Backend::setActiveEnvironmentIndex(int index) {
    if (index < 0 || index > m_environments.size())
        return;
    const QString id = index == 0 ? QString() : m_environments.at(index - 1).id;
    if (id == m_activeId)
        return;
    // The URL and the response stay as they are. The next send reads this id.
    commitEnvironmentEditor();
    m_activeId = id;
    loadEnvironmentEditor();
    emit environmentsChanged();
    scheduleSave();
}

void Backend::setActiveEnvironmentName(const QString &name) {
    const int row = environmentRow(m_activeId);
    if (row < 0 || m_environments.at(row).name == name)
        return;
    m_environments[row].name = name;
    emit environmentsChanged();
    scheduleSave();
}

void Backend::addEnvironment() {
    commitEnvironmentEditor();
    StoredEnvironment env;
    env.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    env.name = freshEnvironmentName();
    m_environments.append(env);
    m_activeId = env.id;
    loadEnvironmentEditor();
    emit environmentsChanged();
    scheduleSave();
}

void Backend::removeActiveEnvironment() {
    const int row = environmentRow(m_activeId);
    if (row < 0)
        return;
    m_environments.removeAt(row);
    m_activeId.clear();
    loadEnvironmentEditor();
    emit environmentsChanged();
    scheduleSave();
}

void Backend::setBodyMode(const QString &bodyMode) {
    const bool known = bodyMode == QLatin1String("raw") || bodyMode == QLatin1String("form")
        || bodyMode == QLatin1String("multipart") || bodyMode == QLatin1String("graphql");
    if (!hasCurrent() || !known || m_requests.at(m_current).bodyMode == bodyMode)
        return;
    m_requests[m_current].bodyMode = bodyMode;
    emit currentChanged();
    scheduleSave();
}

void Backend::setGraphqlVariables(const QString &variables) {
    if (!hasCurrent() || m_requests.at(m_current).graphqlVariables == variables)
        return;
    m_requests[m_current].graphqlVariables = variables;
    emit currentChanged();
    scheduleSave();
}

namespace {

bool setStringField(QString &field, const QString &value) {
    if (field == value)
        return false;
    field = value;
    return true;
}

} // namespace

void Backend::setApiKeyName(const QString &name) {
    if (!hasCurrent() || !setStringField(m_requests[m_current].apiKeyName, name))
        return;
    emit currentChanged();
    scheduleSave();
}

void Backend::setApiKeyValue(const QString &value) {
    if (!hasCurrent() || !setStringField(m_requests[m_current].apiKeyValue, value))
        return;
    emit currentChanged();
    scheduleSave();
}

void Backend::setApiKeyIn(const QString &where) {
    if (!hasCurrent() || (where != QLatin1String("header") && where != QLatin1String("query")))
        return;
    if (!setStringField(m_requests[m_current].apiKeyIn, where))
        return;
    emit currentChanged();
    scheduleSave();
}

void Backend::setOauthTokenUrl(const QString &url) {
    if (!hasCurrent() || !setStringField(m_requests[m_current].oauthTokenUrl, url))
        return;
    emit currentChanged();
    scheduleSave();
}

void Backend::setOauthClientId(const QString &id) {
    if (!hasCurrent() || !setStringField(m_requests[m_current].oauthClientId, id))
        return;
    emit currentChanged();
    scheduleSave();
}

void Backend::setOauthClientSecret(const QString &secret) {
    if (!hasCurrent() || !setStringField(m_requests[m_current].oauthClientSecret, secret))
        return;
    emit currentChanged();
    scheduleSave();
}

void Backend::setOauthScope(const QString &scope) {
    if (!hasCurrent() || !setStringField(m_requests[m_current].oauthScope, scope))
        return;
    emit currentChanged();
    scheduleSave();
}

QVariantList Backend::checks() const {
    QVariantList list;
    if (!hasCurrent())
        return list;
    for (const Check &check : m_requests.at(m_current).checks) {
        list.append(QVariantMap{{QStringLiteral("kind"), check.kind},
                                {QStringLiteral("path"), check.path},
                                {QStringLiteral("expected"), check.expected}});
    }
    return list;
}

void Backend::addCheck() {
    if (!hasCurrent())
        return;
    m_requests[m_current].checks.append({QStringLiteral("status"), {}, QStringLiteral("200")});
    emit checksChanged();
    scheduleSave();
}

void Backend::removeCheck(int row) {
    if (!hasCurrent() || row < 0 || row >= m_requests.at(m_current).checks.size())
        return;
    m_requests[m_current].checks.removeAt(row);
    emit checksChanged();
    scheduleSave();
}

void Backend::setCheck(int row, const QString &kind, const QString &path, const QString &expected) {
    if (!hasCurrent() || row < 0 || row >= m_requests.at(m_current).checks.size())
        return;
    const bool known = kind == QLatin1String("status") || kind == QLatin1String("header") || kind == QLatin1String("json");
    Check &check = m_requests[m_current].checks[row];
    check.kind = known ? kind : QStringLiteral("status");
    check.path = path;
    check.expected = expected;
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
    if (containsFolder(m_currentFolderId))
        request.folderId = m_currentFolderId;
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
        emit checksChanged();
    } else {
        setCurrentIndex(next);
    }
    scheduleSave();
}

void Backend::selectNext() {
    const QVector<int> rows = indexesInCurrentFolder();
    if (rows.isEmpty())
        return;
    const int pos = rows.indexOf(m_current);
    if (pos < 0) {
        setCurrentIndex(rows.first());
        return;
    }
    if (pos + 1 < rows.size())
        setCurrentIndex(rows.at(pos + 1));
}

void Backend::selectPrevious() {
    const QVector<int> rows = indexesInCurrentFolder();
    if (rows.isEmpty())
        return;
    const int pos = rows.indexOf(m_current);
    if (pos < 0) {
        setCurrentIndex(rows.first());
        return;
    }
    if (pos > 0)
        setCurrentIndex(rows.at(pos - 1));
}

QString Backend::addFolder() {
    return addFolder(QString());
}

QString Backend::addFolder(const QString &name) {
    Folder folder;
    folder.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    folder.name = name.trimmed();
    if (containsFolder(m_currentFolderId))
        folder.parentId = m_currentFolderId;
    m_folders.append(folder);
    emit foldersChanged();
    scheduleSave();
    return folder.id;
}

void Backend::openFolder(const QString &id) {
    if (id.isEmpty()) {
        setCurrentFolder(QString());
        return;
    }
    if (!containsFolder(id))
        return;
    setCurrentFolder(id);
}

void Backend::folderUp() {
    if (m_currentFolderId.isEmpty())
        return;
    const int index = folderIndex(m_currentFolderId);
    if (index < 0) {
        setCurrentFolder(QString());
        return;
    }
    const QString parent = m_folders.at(index).parentId;
    setCurrentFolder(containsFolder(parent) ? parent : QString());
}

void Backend::setRequestFolder(const QString &requestId, const QString &folderId) {
    const int row = requestIndexById(requestId);
    if (row < 0)
        return;
    const QString next = folderId.isEmpty() || !containsFolder(folderId) ? QString() : folderId;
    // An unknown folder is not a place to hide a request. Only a real folder,
    // or the root, is accepted.
    if (!folderId.isEmpty() && next.isEmpty())
        return;
    if (m_requests.at(row).folderId == next)
        return;
    m_requests[row].folderId = next;
    const QModelIndex idx = index(row);
    emit dataChanged(idx, idx, {FolderIdRole});
    emit requestsChanged();
    if (row == m_current)
        emit currentChanged();
    scheduleSave();
}

void Backend::deleteFolder(const QString &id) {
    const int index = folderIndex(id);
    if (index < 0)
        return;
    const QString parent = m_folders.at(index).parentId;
    m_folders.removeAt(index);
    for (Folder &folder : m_folders) {
        if (folder.parentId == id)
            folder.parentId = parent;
    }
    bool moved = false;
    for (int row = 0; row < m_requests.size(); ++row) {
        if (m_requests.at(row).folderId != id)
            continue;
        m_requests[row].folderId = parent;
        moved = true;
    }
    if (m_currentFolderId == id)
        setCurrentFolder(parent);
    emit foldersChanged();
    if (moved) {
        if (!m_requests.isEmpty())
            emit dataChanged(this->index(0), this->index(m_requests.size() - 1), {FolderIdRole});
        emit requestsChanged();
        emit currentChanged();
    }
    scheduleSave();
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
    // Advancing the run changes the current request, which cancels the reply
    // that already finished. A cancel from the user stops the run instead.
    if (m_running && !m_advancing) {
        m_running = false;
        emit runChanged();
    }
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
    QString urlText = substitute(request.url.trimmed(), &missing);
    // "localhost:8080/health" is a host, not a scheme called localhost.
    static const QRegularExpression hasScheme(QStringLiteral("^[A-Za-z][A-Za-z0-9+.-]*://"));
    if (!urlText.isEmpty() && !hasScheme.match(urlText).hasMatch())
        urlText.prepend(QStringLiteral("http://"));
    // Only what the chosen body and auth use is read, so a {{name}} left in
    // a field that is not sent cannot block the send.
    const bool textBody = request.bodyMode != QLatin1String("form") && request.bodyMode != QLatin1String("multipart");
    const bool tokenAuth = request.auth == QLatin1String("bearer") || request.auth == QLatin1String("oauth");
    const bool basicAuth = request.auth == QLatin1String("basic");
    const bool keyAuth = request.auth == QLatin1String("apikey");
    const QString bodyText = textBody ? substitute(request.body, &missing) : QString();
    const QString token = tokenAuth ? substitute(request.token, &missing) : QString();
    const QString username = basicAuth ? substitute(request.username, &missing) : QString();
    const QString password = basicAuth ? substitute(request.password, &missing) : QString();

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
    QString urlTextFinal = urlText;
    const QString apiKeyName = keyAuth ? substitute(request.apiKeyName, &missing) : QString();
    const QString apiKeyValue = keyAuth ? substitute(request.apiKeyValue, &missing) : QString();
    m_sentKeyHeader.clear();
    m_sentKeyQuery.clear();
    missing.removeDuplicates();
    if (!missing.isEmpty()) {
        setError(QStringLiteral("unknown-variable"), missing.join(QStringLiteral(", ")));
        return;
    }
    if (request.auth == QLatin1String("apikey")) {
        if (apiKeyName.trimmed().isEmpty()) {
            setError(QStringLiteral("empty-key"), {});
            return;
        }
        // The helper edits the copy. A query key is then appended to the URL
        // that will actually be sent, not written back into the saved request.
        const ApiKeyIn where = request.apiKeyIn == QLatin1String("query") ? ApiKeyIn::Query : ApiKeyIn::Header;
        Request copy = request;
        copy.headers.clear();
        for (const Header &header : headers)
            copy.headers.append({header.key, header.value, true});
        const Request keyed = applyApiKey(copy, apiKeyName, apiKeyValue, where);
        if (where == ApiKeyIn::Header) {
            m_sentKeyHeader = apiKeyName.trimmed().toUtf8();
            headers.clear();
            for (const Pair &pair : keyed.headers)
                if (pair.included && !pair.key.isEmpty())
                    headers.append({pair.key, pair.value});
        } else {
            const QByteArray extra = QUrl::toPercentEncoding(apiKeyName) + "=" + QUrl::toPercentEncoding(apiKeyValue);
            // Before any #fragment, which is never sent.
            const int hash = urlTextFinal.indexOf(QLatin1Char('#'));
            const QString fragment = hash < 0 ? QString() : urlTextFinal.mid(hash);
            if (hash >= 0)
                urlTextFinal.truncate(hash);
            urlTextFinal += (urlTextFinal.contains(QLatin1Char('?')) ? QLatin1Char('&') : QLatin1Char('?'))
                            + QString::fromUtf8(extra) + fragment;
            m_sentKeyQuery = apiKeyName;
            Q_UNUSED(keyed);
        }
    }
    if (urlTextFinal.isEmpty()) {
        setError(QStringLiteral("empty-url"), {});
        return;
    }

    const QUrl url(urlTextFinal, QUrl::TolerantMode);
    if (!url.isValid() || (url.scheme() != QLatin1String("http") && url.scheme() != QLatin1String("https"))
        || url.host().isEmpty()) {
        setError(QStringLiteral("bad-url"), {});
        return;
    }
    if ((request.auth == QLatin1String("bearer") || request.auth == QLatin1String("oauth")) && token.trimmed().isEmpty()) {
        setError(QStringLiteral("empty-token"), {});
        return;
    }
    if (request.auth == QLatin1String("basic") && username.isEmpty()) {
        setError(QStringLiteral("empty-username"), {});
        return;
    }

    QNetworkRequest network(url);
    // Manual so each hop can be shown. Following them here, one reply at a
    // time, keeps the GUI thread free. followRedirects() waits, so the window
    // does not call it.
    network.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QVariant::fromValue(QNetworkRequest::ManualRedirectPolicy));

    bool hasContentType = false;
    bool hasUserAgent = false;
    for (const Header &header : headers) {
        // Bearer, Basic, and OAuth write Authorization themselves. An API key
        // may be named Authorization, and that one is the user's to send.
        if (header.key.compare(QLatin1String("Authorization"), Qt::CaseInsensitive) == 0 && (tokenAuth || basicAuth))
            continue;
        // A Cookie row is sent as written. The jar would otherwise replace it
        // as soon as it held a cookie for this host.
        if (header.key.compare(QLatin1String("Cookie"), Qt::CaseInsensitive) == 0) {
            // A Cookie row is sent as written, with the jar's cookies for this
            // host after it. Left to itself, the jar would replace the row as
            // soon as it held one cookie.
            network.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
            QByteArray cookies = header.value.toUtf8().trimmed();
            QList<QByteArray> written;
            for (const QByteArray &part : cookies.split(';'))
                written.append(part.left(part.indexOf('=')).trimmed());
            if (m_cookies) {
                for (const QNetworkCookie &cookie : m_cookies->cookiesForUrl(url)) {
                    if (written.contains(cookie.name()))
                        continue;
                    if (!cookies.isEmpty())
                        cookies += "; ";
                    cookies += cookie.toRawForm(QNetworkCookie::NameAndValueOnly);
                }
            }
            network.setRawHeader("Cookie", cookies);
            continue;
        }
        if (header.key.compare(QLatin1String("Content-Type"), Qt::CaseInsensitive) == 0)
            hasContentType = true;
        if (header.key.compare(QLatin1String("User-Agent"), Qt::CaseInsensitive) == 0)
            hasUserAgent = true;
        network.setRawHeader(header.key.toUtf8(), header.value.toUtf8());
    }
    if (!hasUserAgent)
        network.setRawHeader("User-Agent", "omapi/0.1.1");
    // Auth is applied after the user's headers so a Bearer or Basic choice
    // wins over a stale Authorization row.
    if (request.auth == QLatin1String("bearer") || request.auth == QLatin1String("oauth"))
        network.setRawHeader("Authorization", "Bearer " + token.toUtf8());
    else if (request.auth == QLatin1String("basic"))
        network.setRawHeader("Authorization", "Basic " + (username + QLatin1Char(':') + password).toUtf8().toBase64());

    QByteArray body = bodyText.toUtf8();
    QString forcedType;
    if (request.bodyMode == QLatin1String("form") || request.bodyMode == QLatin1String("multipart")) {
        QVector<Pair> fields;
        for (const Pair &field : request.formFields) {
            QStringList fieldMissing;
            fields.append({substitute(field.key, &fieldMissing), substitute(field.value, &fieldMissing), field.included});
            missing += fieldMissing;
        }
        missing.removeDuplicates();
        if (!missing.isEmpty()) {
            setError(QStringLiteral("unknown-variable"), missing.join(QStringLiteral(", ")));
            return;
        }
        if (request.bodyMode == QLatin1String("form")) {
            body = encodeUrlEncoded(fields);
            forcedType = QStringLiteral("application/x-www-form-urlencoded");
        } else {
            const Multipart encoded = encodeMultipart(fields, QStringLiteral("omapi-boundary"));
            body = encoded.body;
            forcedType = QString::fromUtf8(encoded.contentType);
        }
    } else if (request.bodyMode == QLatin1String("graphql")) {
        const QString variables = substitute(request.graphqlVariables, &missing);
        missing.removeDuplicates();
        if (!missing.isEmpty()) {
            setError(QStringLiteral("unknown-variable"), missing.join(QStringLiteral(", ")));
            return;
        }
        const GraphqlBody encoded = encodeGraphql(bodyText, variables);
        if (!encoded.error.isEmpty()) {
            setError(QStringLiteral("bad-graphql"), encoded.error);
            return;
        }
        body = encoded.body.toUtf8();
        forcedType = encoded.contentType;
    }
    if (!forcedType.isEmpty())
        network.setRawHeader("Content-Type", forcedType.toUtf8());
    else if (!body.isEmpty() && !request.contentType.isEmpty() && !hasContentType)
        network.setRawHeader("Content-Type", request.contentType.toUtf8());

    // Kept from the moment of send, not read back at the end: the user can edit
    // or switch requests while the reply is in flight.
    m_sentRequestId = request.id;
    m_sentMethod = request.method;
    m_sentUrl = request.url;
    m_timedOut = false;
    m_tooLarge = false;
    m_cancelQuiet = false;
    m_hops.clear();
    m_hopCount = 0;
    m_elapsed.start();
    dispatch(network, request.method.toUtf8(), body);
}

void Backend::dispatch(const QNetworkRequest &request, const QByteArray &method, const QByteArray &body) {
    m_pendingRequest = request;
    m_pendingMethod = method;
    m_pendingBody = body;
    m_reply = m_nam.sendCustomRequest(request, method, body);
    if (!m_reply) {
        setError(QStringLiteral("network"), QStringLiteral("Could not start the request"));
        return;
    }
    if (!m_busy) {
        m_busy = true;
        emit busyChanged();
    }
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
    // Busy ends when this function does, unless it sends the next hop of a
    // redirect: the window must not show idle between hops.
    bool following = false;
    const auto idle = qScopeGuard([this, &following] {
        if (!following && m_busy) {
            m_busy = false;
            emit busyChanged();
        }
    });
    if (quiet)
        return;
    auto failRun = [this](const QString &summary) {
        if (!m_running)
            return;
        finishRunStep(false, summary, m_errorCode, m_errorDetail);
        ++m_runIndex;
        QTimer::singleShot(0, this, &Backend::runNext);
    };
    if (m_timedOut) {
        setError(QStringLiteral("timeout"), {});
        failRun(QStringLiteral("timeout"));
        recordHistory(reply, false);
        return;
    }
    if (m_tooLarge) {
        setError(QStringLiteral("too-large"), {});
        failRun(QStringLiteral("too-large"));
        recordHistory(reply, reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).isValid());
        return;
    }

    const QVariant statusValue = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
    if (!statusValue.isValid()) {
        setError(QStringLiteral("network"), reply->errorString());
        failRun(reply->errorString());
        recordHistory(reply, false);
        return;
    }

    const int redirectStatus = statusValue.toInt();
    const bool redirect = redirectStatus == 301 || redirectStatus == 302 || redirectStatus == 303
        || redirectStatus == 307 || redirectStatus == 308;
    QUrl location = reply->attribute(QNetworkRequest::RedirectionTargetAttribute).toUrl();
    if (!location.isValid() || location.isEmpty()) {
        const QByteArray raw = reply->rawHeader("Location").trimmed();
        if (!raw.isEmpty())
            location = QUrl::fromEncoded(raw, QUrl::TolerantMode);
    }
    if (location.isRelative())
        location = reply->url().resolved(location);
    if (redirect && location.isValid() && !location.isEmpty() && m_hopCount < 8) {
        m_hops.append(QString::number(redirectStatus) + QLatin1Char(' ') + reply->url().toString(QUrl::FullyEncoded));
        QNetworkRequest next = m_pendingRequest;
        next.setUrl(location);
        // A token is for the host it was written for. Another scheme, host,
        // or port does not get it, as curl and browsers do not send it on.
        const QUrl from = reply->url();
        if (from.scheme() != location.scheme() || from.host() != location.host() || from.port(-1) != location.port(-1)) {
            next.setRawHeader("Authorization", QByteArray());
            next.setRawHeader("Proxy-Authorization", QByteArray());
            next.setRawHeader("Cookie", QByteArray());
            if (!m_sentKeyHeader.isEmpty())
                next.setRawHeader(m_sentKeyHeader, QByteArray());
        }
        QByteArray method = m_pendingMethod;
        QByteArray body = m_pendingBody;
        // 301, 302, and 303 become GET, as browsers do. 307 and 308 keep the body.
        if (method != "HEAD" && method != "GET" && (redirectStatus == 301 || redirectStatus == 302 || redirectStatus == 303)) {
            method = "GET";
            body.clear();
            next.setRawHeader("Content-Type", QByteArray());
        }
        ++m_hopCount;
        following = true;
        dispatch(next, method, body);
        return;
    }

    const QByteArray bytes = reply->readAll();
    if (bytes.size() > kMaxBody) {
        setError(QStringLiteral("too-large"), {});
        recordHistory(reply, true);
        return;
    }

    m_status = statusValue.toInt();
    m_statusText = reasonPhrase(m_status);
    m_elapsedMs = int(m_elapsed.elapsed());
    m_sizeBytes = bytes.size();
    m_finalUrl = reply->url().toString(QUrl::FullyEncoded);
    QStringList lines;
    m_responseHeaderPairs.clear();
    for (const auto &header : reply->rawHeaderPairs()) {
        const QString key = QString::fromUtf8(header.first);
        const QString value = QString::fromUtf8(header.second);
        lines << key + QStringLiteral(": ") + value;
        m_responseHeaderPairs.append({key, value});
    }
    m_responseHeadersText = lines.join(QLatin1Char('\n'));

    // Text that is not UTF-8 is still text: a page in Latin-1 or Shift_JIS
    // says so in its Content-Type, and is read in that encoding.
    QString decoded;
    bool text = isUtf8(bytes);
    if (text) {
        decoded = QString::fromUtf8(bytes);
    } else if (!bytes.contains('\0')) {
        const QString type = QString::fromLatin1(reply->rawHeader("Content-Type")).toLower();
        static const QRegularExpression charsetPattern(QStringLiteral("charset\\s*=\\s*\"?([^\\s;\"]+)"));
        const QString charset = charsetPattern.match(type).captured(1);
        const bool textual = type.startsWith(QLatin1String("text/")) || type.contains(QLatin1String("json"))
            || type.contains(QLatin1String("xml")) || type.contains(QLatin1String("javascript"));
        if (!charset.isEmpty() || textual) {
            QStringDecoder decoder(charset.toLatin1().constData());
            if (!decoder.isValid())
                decoder = QStringDecoder(QStringDecoder::Latin1);
            decoded = decoder.decode(bytes);
            text = !decoder.hasError();
        }
    }
    if (!text) {
        m_binary = true;
        m_body.clear();
        m_pretty.clear();
        m_json = false;
    } else {
        m_binary = false;
        m_body = decoded;
        QJsonParseError parseError;
        const QJsonDocument document = QJsonDocument::fromJson(decoded.toUtf8(), &parseError);
        m_json = parseError.error == QJsonParseError::NoError && (document.isObject() || document.isArray());
        m_pretty = m_json ? indentJson(m_body) : QString();
    }
    m_showPretty = m_json;
    m_hasResponse = true;
    clearError();
    applyChecks();
    if (m_cookies)
        m_cookies->save();
    recordHistory(reply, true);
    emit responseChanged();
    if (m_running) {
        finishRunStep(m_checksFailed == 0, m_checksFailed == 0 ? QString() : m_checkDetail);
        ++m_runIndex;
        QTimer::singleShot(0, this, &Backend::runNext);
    }
}

void Backend::applyChecks() {
    m_checksPassed = 0;
    m_checksFailed = 0;
    m_checkDetail.clear();
    if (!hasCurrent())
        return;
    const QByteArray body = m_binary ? QByteArray() : m_body.toUtf8();
    for (const CheckResult &result : runChecks(m_requests.at(m_current).checks, m_status, m_responseHeaderPairs, body)) {
        if (result.passed) {
            ++m_checksPassed;
        } else {
            ++m_checksFailed;
            if (m_checkDetail.isEmpty())
                m_checkDetail = result.message;
        }
    }
}

void Backend::finishRunStep(bool passed, const QString &summary, const QString &code, const QString &detail) {
    if (m_runIndex < 0 || m_runIndex >= m_requests.size())
        return;
    const Request &request = m_requests.at(m_runIndex);
    m_runRows.append(QVariantMap{{QStringLiteral("name"), request.name},
                                 {QStringLiteral("method"), request.method},
                                 {QStringLiteral("url"), request.url},
                                 {QStringLiteral("passed"), passed},
                                 {QStringLiteral("summary"), summary},
                                 // An error is a code the window puts into words, in its language.
                                 {QStringLiteral("code"), code},
                                 {QStringLiteral("detail"), detail}});
    if (passed)
        ++m_runPassed;
    else
        ++m_runFailed;
    emit runChanged();
}

void Backend::runAll() {
    if (m_requests.isEmpty()) {
        setError(QStringLiteral("no-request"), {});
        return;
    }
    stopRun();
    m_runRows.clear();
    m_runPassed = 0;
    m_runFailed = 0;
    m_runIndex = 0;
    m_running = true;
    emit runChanged();
    runNext();
}

void Backend::stopRun() {
    if (!m_running && m_reply == nullptr)
        return;
    m_running = false;
    cancel();
    emit runChanged();
}

void Backend::runNext() {
    if (!m_running)
        return;
    if (m_runIndex >= m_requests.size()) {
        m_running = false;
        emit runChanged();
        return;
    }
    m_advancing = true;
    setCurrentIndex(m_runIndex);
    m_advancing = false;
    send();
    if (m_busy)
        return;
    finishRunStep(false, m_errorDetail.isEmpty() ? m_errorCode : m_errorDetail, m_errorCode, m_errorDetail);
    ++m_runIndex;
    QTimer::singleShot(0, this, &Backend::runNext);
}

void Backend::fetchOAuthToken() {
    if (!hasCurrent())
        return;
    const Request &request = m_requests.at(m_current);
    if (request.oauthTokenUrl.trimmed().isEmpty()) {
        setError(QStringLiteral("empty-token-url"), {});
        return;
    }
    if (request.oauthClientId.isEmpty()) {
        setError(QStringLiteral("empty-client"), {});
        return;
    }
    if (m_oauthReply) {
        m_oauthReply->disconnect(this);
        m_oauthReply->abort();
        m_oauthReply->deleteLater();
        m_oauthReply = nullptr;
    }
    QStringList missing;
    const TokenRequest tokenRequest = oauthClientCredentials(substitute(request.oauthTokenUrl.trimmed(), &missing),
                                                             substitute(request.oauthClientId, &missing),
                                                             substitute(request.oauthClientSecret, &missing),
                                                             substitute(request.oauthScope, &missing));
    missing.removeDuplicates();
    if (!missing.isEmpty()) {
        setError(QStringLiteral("unknown-variable"), missing.join(QStringLiteral(", ")));
        return;
    }
    // The token belongs to the request that asked, whichever is open when it arrives.
    m_oauthRequestId = request.id;
    QNetworkRequest network{QUrl(tokenRequest.url)};
    network.setTransferTimeout(m_timeoutMs);
    network.setHeader(QNetworkRequest::ContentTypeHeader, tokenRequest.contentType);
    network.setRawHeader("Authorization", tokenRequest.authorization.toUtf8());
    m_oauthReply = m_nam.post(network, tokenRequest.body);
    connect(m_oauthReply, &QNetworkReply::finished, this, &Backend::onOAuthFinished);
    clearError();
}

void Backend::onOAuthFinished() {
    auto *reply = qobject_cast<QNetworkReply *>(sender());
    if (!reply)
        return;
    reply->deleteLater();
    if (m_oauthReply == reply)
        m_oauthReply = nullptr;
    if (reply->error() != QNetworkReply::NoError && !reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).isValid()) {
        setError(QStringLiteral("oauth"), reply->errorString());
        return;
    }
    const TokenResult token = parseOAuthToken(reply->readAll());
    if (!token.error.isEmpty()) {
        setError(QStringLiteral("oauth"), token.error);
        return;
    }
    const int row = requestIndexById(m_oauthRequestId);
    if (row < 0)
        return;
    m_requests[row].token = token.accessToken;
    if (row == m_current)
        emit currentChanged();
    clearError();
    scheduleSave();
}

void Backend::toggleMock() {
    if (m_mockRunning) {
        // QTcpServer has no close in the wrapper. Dropping the listen by
        // replacing examples and closing the server needs the server itself.
        m_mock.close();
        m_mockRunning = false;
        m_mockUrl.clear();
        emit mockChanged();
        return;
    }
    QVector<Example> examples;
    for (const Request &request : m_requests) {
        // "{{host}}/v1/users" is served at /v1/users: the variable stands
        // for the scheme and host the mock replaces.
        QString text = request.url.trimmed();
        static const QRegularExpression leadingVariable(QStringLiteral("^\\{\\{[^}]*\\}\\}"));
        text.replace(leadingVariable, QStringLiteral("http://mock"));
        const QUrl url(text, QUrl::TolerantMode);
        if (!url.isValid() || url.path().isEmpty())
            continue;
        Example example;
        example.method = request.method;
        example.path = url.path();
        example.status = 200;
        example.contentType = request.contentType.isEmpty() ? QStringLiteral("application/json") : request.contentType;
        example.body = request.body.isEmpty() ? QByteArrayLiteral("{\"ok\":true}") : request.body.toUtf8();
        examples.append(example);
    }
    m_mock.setExamples(examples);
    if (!m_mock.listen()) {
        setError(QStringLiteral("mock"), m_mock.errorString());
        return;
    }
    m_mockRunning = true;
    m_mockUrl = QStringLiteral("http://127.0.0.1:%1").arg(m_mock.port());
    clearError();
    emit mockChanged();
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
    // Tokens and passwords are in this file as plain text, so only the user reads it.
    QFile::setPermissions(m_file, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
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

bool Backend::importCurlCommand(const QString &command) {
    const CurlImport imported = importCurl(command);
    if (!imported.error.isEmpty()) {
        setError(QStringLiteral("curl"), imported.error);
        return false;
    }
    addRequest();
    if (!hasCurrent())
        return false;
    const QString id = m_requests[m_current].id;
    const QString folderId = m_requests[m_current].folderId;
    m_requests[m_current] = imported.request;
    m_requests[m_current].id = id;
    m_requests[m_current].folderId = folderId;
    if (m_requests[m_current].name.isEmpty())
        m_requests[m_current].name = m_requests[m_current].url;
    const QModelIndex idx = index(m_current);
    emit dataChanged(idx, idx);
    loadEditors();
    emit currentChanged();
    emit urlChanged();
    emit checksChanged();
    clearError();
    scheduleSave();
    return true;
}

void Backend::copyRequestAs(const QString &kind) {
    if (!hasCurrent())
        return;
    commitEditors();
    const Request request = resolvedForCopy(m_requests.at(m_current));
    if (kind == QLatin1String("python"))
        copyToClipboard(exportPython(request));
    else if (kind == QLatin1String("javascript"))
        copyToClipboard(exportJavaScript(request));
    else
        copyToClipboard(exportCurl(request));
}

Request Backend::resolvedForCopy(const Request &saved) const {
    // The snippet is what a send would put on the wire: variables filled in,
    // the chosen body encoded, and every kind of auth written out. A variable
    // that is not set stays as {{name}} for the reader to fill.
    QStringList ignored;
    Request request = saved;
    request.url = substitute(saved.url.trimmed(), &ignored);
    request.body = substitute(saved.body, &ignored);
    request.token = substitute(saved.token, &ignored);
    request.username = substitute(saved.username, &ignored);
    request.password = substitute(saved.password, &ignored);
    for (Pair &pair : request.headers)
        pair.value = substitute(pair.value, &ignored);

    auto dropHeader = [&request](const QString &name) {
        request.headers.removeIf([&name](const Pair &pair) { return pair.key.trimmed().compare(name, Qt::CaseInsensitive) == 0; });
    };
    if (saved.bodyMode == QLatin1String("form") || saved.bodyMode == QLatin1String("multipart")) {
        QVector<Pair> fields;
        for (const Pair &field : saved.formFields)
            fields.append({substitute(field.key, &ignored), substitute(field.value, &ignored), field.included});
        dropHeader(QStringLiteral("Content-Type"));
        if (saved.bodyMode == QLatin1String("form")) {
            request.body = QString::fromUtf8(encodeUrlEncoded(fields));
            request.contentType = QStringLiteral("application/x-www-form-urlencoded");
        } else {
            const Multipart encoded = encodeMultipart(fields, QStringLiteral("omapi-boundary"));
            request.body = QString::fromUtf8(encoded.body);
            request.contentType = QString::fromUtf8(encoded.contentType);
        }
    } else if (saved.bodyMode == QLatin1String("graphql")) {
        const GraphqlBody encoded = encodeGraphql(request.body, substitute(saved.graphqlVariables, &ignored));
        if (encoded.error.isEmpty()) {
            dropHeader(QStringLiteral("Content-Type"));
            request.body = encoded.body;
            request.contentType = encoded.contentType;
        }
    }
    request.bodyMode = QStringLiteral("raw");

    if (saved.auth == QLatin1String("oauth")) {
        request.auth = QStringLiteral("bearer");
    } else if (saved.auth == QLatin1String("apikey")) {
        const QString name = substitute(saved.apiKeyName, &ignored).trimmed();
        const QString value = substitute(saved.apiKeyValue, &ignored);
        request.auth = QStringLiteral("none");
        if (!name.isEmpty() && saved.apiKeyIn == QLatin1String("query")) {
            request.params.append({name, value, true});
        } else if (!name.isEmpty()) {
            dropHeader(name);
            request.headers.append({name, value, true});
        }
    }
    return request;
}

bool Backend::importPostmanFile(const QString &path) {
    QFile file(expandHome(path));
    if (!file.open(QIODevice::ReadOnly)) {
        setError(QStringLiteral("postman"), file.errorString());
        return false;
    }
    const QByteArray bytes = file.readAll();
    if (file.error() != QFile::NoError) {
        setError(QStringLiteral("postman"), file.errorString());
        return false;
    }
    const PostmanImport imported = importPostman(bytes);
    if (!imported.error.isEmpty()) {
        setError(QStringLiteral("postman"), imported.error);
        return false;
    }

    // The collection arrives beside what is already saved, in a folder of its
    // own named after it. Nothing is replaced, so an import is never a loss.
    // Every folder and request gets a new id: a second import of the same
    // file must not collide with the first.
    QVector<Folder> folders;
    QVector<Request> requests;
    const std::function<void(const QVector<CollectionNode> &, const QString &)> walk =
        [&](const QVector<CollectionNode> &nodes, const QString &parent) {
            for (const CollectionNode &node : nodes) {
                if (node.folder) {
                    Folder folder;
                    folder.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
                    folder.name = node.name.isEmpty() ? tr("Imported") : node.name;
                    folder.parentId = parent;
                    folders.append(folder);
                    walk(node.children, folder.id);
                    continue;
                }
                Request request = node.request;
                request.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
                request.folderId = parent;
                requests.append(request);
            }
        };
    walk(imported.items, QString());

    stopRun();
    commitEditors();
    const int first = m_requests.size();
    beginResetModel();
    m_requests += requests;
    endResetModel();
    m_folders += folders;
    emit foldersChanged();
    emit requestsChanged();
    // A variable you already have keeps your value; the rest are added.
    QVector<Pair> variables = m_variables->pairs();
    for (const Pair &incoming : imported.variables) {
        bool known = false;
        for (const Pair &mine : variables)
            known = known || mine.key == incoming.key;
        if (!known)
            variables.append(incoming);
    }
    m_variables->setPairs(variables);
    if (!folders.isEmpty())
        setCurrentFolder(folders.first().id);
    if (!requests.isEmpty())
        setCurrentIndex(first);
    clearError();
    scheduleSave();
    return m_blockSave || saveNow();
}

QVector<CollectionNode> Backend::tree() const {
    QSet<QString> visiting;
    return nodesUnder(QString(), m_folders, m_requests, &visiting);
}

bool Backend::exportPostmanFile(const QString &path) {
    commitEditors();
    return writeFile(expandHome(path), exportPostman(tree(), m_variables->pairs()));
}

bool Backend::exportDocsFile(const QString &path) {
    commitEditors();
    return writeFile(expandHome(path), collectionMarkdown(tree(), m_variables->pairs()).toUtf8());
}

void Backend::setFilePicker(FilePicker *picker) {
    if (m_picker)
        m_picker->disconnect(this);
    m_picker = picker;
    if (!picker)
        return;
    connect(picker, &FilePicker::selected, this, [this](const QUrl &url) {
        const QString path = url.isLocalFile() ? url.toLocalFile() : url.toString();
        const QString purpose = m_pickPurpose;
        m_pickPurpose.clear();
        if (purpose == QLatin1String("import-postman"))
            importPostmanFile(path);
        else if (purpose == QLatin1String("export-postman"))
            exportPostmanFile(path);
        else if (purpose == QLatin1String("export-docs"))
            exportDocsFile(path);
    });
    connect(picker, &FilePicker::failed, this, [this](const QString &message) {
        m_pickPurpose.clear();
        setError(QStringLiteral("picker"), message);
    });
}

void Backend::chooseFile(const QString &purpose) {
    // The look harness must not put a dialog on the user's screen.
    if (!m_persist)
        return;
    if (!m_picker)
        setFilePicker(new PortalFilePicker(this));
    m_pickPurpose = purpose;
    if (purpose == QLatin1String("import-postman"))
        m_picker->open(tr("Import a Postman collection"), tr("Postman collections"), {QStringLiteral("*.json")});
    else if (purpose == QLatin1String("export-postman"))
        m_picker->save(tr("Export a Postman collection"), QStringLiteral("omapi.postman_collection.json"),
                       tr("Postman collections"), {QStringLiteral("*.json")});
    else if (purpose == QLatin1String("export-docs"))
        m_picker->save(tr("Export a Markdown document"), QStringLiteral("omapi.md"), tr("Markdown documents"),
                       {QStringLiteral("*.md")});
    else
        m_pickPurpose.clear();
}

QString Backend::expandHome(const QString &path) {
    // The dialogs take a typed path, and a shell is not there to expand ~.
    const QString trimmed = path.trimmed();
    if (trimmed == QLatin1String("~"))
        return QDir::homePath();
    if (trimmed.startsWith(QLatin1String("~/")))
        return QDir::homePath() + trimmed.mid(1);
    return trimmed;
}

bool Backend::writeFile(const QString &path, const QByteArray &bytes) {
    if (!path.isEmpty())
        QDir().mkpath(QFileInfo(path).absolutePath());
    // Direct write is off so a directory that cannot hold a temp file fails
    // the export instead of truncating an existing file and rewriting it in place.
    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
        setError(QStringLiteral("export"), file.errorString());
        return false;
    }
    clearError();
    return true;
}

QString Backend::historyPath() const {
    // The look harness has no collection to sit beside, and an empty path must
    // not fall back to the working directory or the user's home.
    if (qEnvironmentVariableIsSet("OMARCHY_LOOK_SCREENSHOT") || m_file.isEmpty())
        return {};
    return QFileInfo(m_file).absolutePath() + QStringLiteral("/history.json");
}

void Backend::refreshHistory() {
    const QString path = historyPath();
    const QVector<HistoryEntry> entries = path.isEmpty() ? QVector<HistoryEntry>{} : readHistory(path);
    QVariantList list;
    for (const HistoryEntry &entry : entries) {
        list.append(QVariantMap{{QStringLiteral("id"), entry.id},
                                {QStringLiteral("requestId"), entry.requestId},
                                {QStringLiteral("method"), entry.method},
                                {QStringLiteral("url"), entry.url},
                                {QStringLiteral("status"), entry.status},
                                {QStringLiteral("elapsedMs"), entry.elapsedMs},
                                {QStringLiteral("sentAt"), entry.sentAt},
                                {QStringLiteral("error"), entry.error}});
    }
    if (list == m_history)
        return;
    m_history = list;
    emit historyChanged();
}

void Backend::recordHistory(QNetworkReply *reply, bool hadResponse) {
    const QString path = historyPath();
    if (path.isEmpty())
        return;

    HistoryEntry entry;
    entry.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    entry.requestId = m_sentRequestId;
    entry.method = m_sentMethod.isEmpty() ? QString::fromUtf8(m_pendingMethod) : m_sentMethod;
    entry.elapsedMs = m_elapsed.isValid() ? int(m_elapsed.elapsed()) : 0;
    // Local wall time, not UTC: the list shows when the user sent it.
    entry.sentAt = QDateTime::currentDateTime().toString(Qt::ISODate);
    if (hadResponse && reply) {
        entry.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        QUrl shown = reply->url();
        // The history file is read back as plain text; an API key sent in the
        // query does not belong in it.
        if (!m_sentKeyQuery.isEmpty() && shown.hasQuery()) {
            QUrlQuery query(shown);
            query.removeAllQueryItems(m_sentKeyQuery);
            shown.setQuery(query);
        }
        entry.url = shown.toString(QUrl::FullyEncoded);
    }
    if (entry.url.isEmpty())
        entry.url = m_sentUrl;
    if (!m_errorCode.isEmpty())
        entry.error = m_errorDetail.isEmpty() ? m_errorCode : m_errorDetail;

    // A small file write on the GUI thread. QSaveFile does not wait on the
    // network, and the file is only a few hundred short rows.
    if (!appendHistory(path, entry))
        return;
    refreshHistory();
}

QObject *Backend::highlighter(QQuickTextDocument *document) {
    if (!document || !document->textDocument())
        return nullptr;
    return new JsonHighlighter(document->textDocument());
}

void Backend::clearHistory() {
    const QString path = historyPath();
    if (path.isEmpty())
        return;
    if (!QDir().mkpath(QFileInfo(path).absolutePath()))
        return;
    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    const QByteArray data = QJsonDocument(QJsonArray()).toJson(QJsonDocument::Indented);
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit())
        return;
    refreshHistory();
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
    // A few sends, so the history is not an empty box in the picture.
    const auto sent = [](const char *method, const char *url, int status, const char *at, const char *error = "") {
        return QVariantMap{{QStringLiteral("method"), QString::fromLatin1(method)},
                           {QStringLiteral("url"), QString::fromLatin1(url)},
                           {QStringLiteral("status"), status},
                           {QStringLiteral("sentAt"), QString::fromLatin1(at)},
                           {QStringLiteral("error"), QString::fromLatin1(error)}};
    };
    m_history = {sent("GET", "https://api.example.com/health", 0, "2026-12-01T09:12:00", "timeout"),
                 sent("POST", "https://api.example.com/v1/session", 401, "2026-12-01T09:13:00"),
                 sent("GET", "https://api.example.com/v1/users?active=true", 200, "2026-12-01T09:14:00"),
                 sent("POST", "https://api.example.com/v1/users", 201, "2026-12-01T09:15:00"),
                 sent("PUT", "https://api.example.com/v1/users/2", 200, "2026-12-01T09:16:00"),
                 sent("DELETE", "https://api.example.com/v1/users/3", 204, "2026-12-01T09:17:00")};

    // Made-up, and it covers the window: folders, an environment that overrides
    // a global, every body, every auth, and checks. Nothing here is a real account.
    m_variables->setPairs({{QStringLiteral("trace"), QStringLiteral("demo"), true}});

    Folder users{QStringLiteral("demo-users"), tr("Users"), {}};
    Folder authFolder{QStringLiteral("demo-auth"), tr("Auth"), {}};
    Folder bodies{QStringLiteral("demo-bodies"), tr("Bodies"), {}};
    m_folders = {users, authFolder, bodies};

    StoredEnvironment example;
    example.id = QStringLiteral("demo-example");
    example.name = tr("Example");
    example.variables = {{QStringLiteral("host"), QStringLiteral("https://api.example.com"), true}};
    StoredEnvironment local;
    local.id = QStringLiteral("demo-local");
    local.name = tr("Local");
    local.variables = {{QStringLiteral("host"), QStringLiteral("http://127.0.0.1:8080"), true}};
    m_environments = {example, local};
    m_activeId = example.id;
    loadEnvironmentEditor();

    const QVector<Pair> accept{{QStringLiteral("Accept"), QStringLiteral("application/json"), true},
                               {QStringLiteral("X-Trace"), QStringLiteral("{{trace}}"), true}};

    Request list;
    list.id = QStringLiteral("demo-list");
    list.folderId = users.id;
    list.name = tr("List users");
    list.method = QStringLiteral("GET");
    list.url = QStringLiteral("{{host}}/v1/users?active=true");
    list.params = {{QStringLiteral("active"), QStringLiteral("true"), true}};
    list.headers = accept;
    list.auth = QStringLiteral("bearer");
    list.token = QStringLiteral("example-token");
    list.checks = {{QStringLiteral("status"), {}, QStringLiteral("200")},
                   {QStringLiteral("json"), QStringLiteral("users.0.name"), QStringLiteral("Ada Lovelace")}};

    Request create;
    create.id = QStringLiteral("demo-create");
    create.folderId = users.id;
    create.name = tr("Create user");
    create.method = QStringLiteral("POST");
    create.url = QStringLiteral("{{host}}/v1/users");
    create.headers = accept;
    create.contentType = QStringLiteral("application/json");
    create.body = QStringLiteral("{\n  \"name\": \"Grace Hopper\",\n  \"active\": true\n}");
    create.auth = QStringLiteral("bearer");
    create.token = QStringLiteral("example-token");

    Request replaceUser;
    replaceUser.id = QStringLiteral("demo-replace");
    replaceUser.folderId = users.id;
    replaceUser.name = tr("Replace user");
    replaceUser.method = QStringLiteral("PUT");
    replaceUser.url = QStringLiteral("{{host}}/v1/users/2");
    replaceUser.headers = accept;
    replaceUser.contentType = QStringLiteral("application/json");
    replaceUser.body = QStringLiteral("{\n  \"name\": \"Grace Hopper\",\n  \"active\": false\n}");
    replaceUser.auth = QStringLiteral("bearer");
    replaceUser.token = QStringLiteral("example-token");

    Request signIn;
    signIn.id = QStringLiteral("demo-basic");
    signIn.folderId = authFolder.id;
    signIn.name = tr("Sign in");
    signIn.method = QStringLiteral("POST");
    signIn.url = QStringLiteral("{{host}}/v1/session");
    signIn.auth = QStringLiteral("basic");
    signIn.username = QStringLiteral("ada");
    signIn.password = QStringLiteral("example");

    Request apiKey;
    apiKey.id = QStringLiteral("demo-apikey");
    apiKey.folderId = authFolder.id;
    apiKey.name = tr("Call with an API key");
    apiKey.method = QStringLiteral("GET");
    apiKey.url = QStringLiteral("{{host}}/v1/account");
    apiKey.auth = QStringLiteral("apikey");
    apiKey.apiKeyName = QStringLiteral("X-Api-Key");
    apiKey.apiKeyValue = QStringLiteral("example-key");
    apiKey.apiKeyIn = QStringLiteral("header");

    Request machine;
    machine.id = QStringLiteral("demo-oauth");
    machine.folderId = authFolder.id;
    machine.name = tr("Machine token");
    machine.method = QStringLiteral("GET");
    machine.url = QStringLiteral("{{host}}/v1/account");
    machine.auth = QStringLiteral("oauth");
    machine.oauthTokenUrl = QStringLiteral("{{host}}/oauth/token");
    machine.oauthClientId = QStringLiteral("example-client");
    machine.oauthClientSecret = QStringLiteral("example-secret");
    machine.oauthScope = QStringLiteral("users.read");

    Request form;
    form.id = QStringLiteral("demo-form");
    form.folderId = bodies.id;
    form.name = tr("Submit a form");
    form.method = QStringLiteral("POST");
    form.url = QStringLiteral("{{host}}/v1/users");
    form.bodyMode = QStringLiteral("form");
    form.formFields = {{QStringLiteral("name"), QStringLiteral("Grace Hopper"), true},
                       {QStringLiteral("active"), QStringLiteral("true"), true}};

    Request note;
    note.id = QStringLiteral("demo-multipart");
    note.folderId = bodies.id;
    note.name = tr("Send a note");
    note.method = QStringLiteral("POST");
    note.url = QStringLiteral("{{host}}/v1/notes");
    note.bodyMode = QStringLiteral("multipart");
    note.formFields = {{QStringLiteral("title"), QStringLiteral("Hello"), true},
                       {QStringLiteral("note"), QStringLiteral("A text part, not a file."), true}};

    Request query;
    query.id = QStringLiteral("demo-graphql");
    query.folderId = bodies.id;
    query.name = tr("Query users");
    query.method = QStringLiteral("POST");
    query.url = QStringLiteral("{{host}}/graphql");
    query.bodyMode = QStringLiteral("graphql");
    query.body = QStringLiteral("query Users($active: Boolean) {\n  users(active: $active) { id name }\n}");
    query.graphqlVariables = QStringLiteral("{\n  \"active\": true\n}");

    Request health;
    health.id = QStringLiteral("demo-health");
    health.name = tr("Health");
    health.method = QStringLiteral("GET");
    health.url = QStringLiteral("{{host}}/health");

    beginResetModel();
    m_requests = {list, create, replaceUser, signIn, apiKey, machine, form, note, query, health};
    endResetModel();
    emit requestsChanged();
    emit foldersChanged();
    emit environmentsChanged();

    QString show = qEnvironmentVariable("OMAPI_LOOK_REQUEST");
    if (qEnvironmentVariable("OMAPI_LOOK_FOLDER") == QLatin1String("root"))
        show = QStringLiteral("demo-health");
    if (show.isEmpty())
        show = QStringLiteral("demo-list");
    int index = 0;
    for (int i = 0; i < m_requests.size(); ++i) {
        if (m_requests.at(i).id == show) {
            index = i;
            break;
        }
    }
    setCurrentFolder(m_requests.at(index).folderId);
    setCurrentIndex(index);

    // The painted response belongs to List users. Another request in the tour
    // starts empty, so a form is not shown next to someone else's JSON.
    if (m_requests.at(index).id == QLatin1String("demo-list")) {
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
        m_checksPassed = 2;
        m_checksFailed = 0;
        emit responseChanged();
    }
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
        m_form->setPairs({});
        return;
    }
    const Request &request = m_requests.at(m_current);
    m_params->setPairs(request.params);
    m_headers->setPairs(request.headers);
    m_form->setPairs(request.formFields);
}

void Backend::commitEditors() {
    commitEnvironmentEditor();
    if (!hasCurrent())
        return;
    m_requests[m_current].params = m_params->pairs();
    m_requests[m_current].headers = m_headers->pairs();
    m_requests[m_current].formFields = m_form->pairs();
}

void Backend::syncParamsFromUrl() {
    if (!hasCurrent())
        return;
    // The URL only holds the rows that are sent. A row that is unticked is
    // not in it, and typing in the URL must not delete it: it keeps its
    // place, and the URL's parameters fill the ticked rows in order.
    const QVector<Pair> parsed = parseQuery(splitUrl(m_requests.at(m_current).url).query);
    const QVector<Pair> before = m_params->pairs();
    QVector<Pair> merged;
    int next = 0;
    for (const Pair &row : before) {
        if (!row.included)
            merged.append(row);
        else if (next < parsed.size())
            merged.append(parsed.at(next++));
    }
    while (next < parsed.size())
        merged.append(parsed.at(next++));
    if (merged == before)
        return;
    m_params->setPairs(merged);
    m_requests[m_current].params = merged;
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
    m_checksPassed = 0;
    m_checksFailed = 0;
    m_checkDetail.clear();
    m_status = 0;
    m_statusText.clear();
    m_elapsedMs = 0;
    m_sizeBytes = 0;
    m_finalUrl.clear();
    m_hops.clear();
    m_hopCount = 0;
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
    // Environment includes this header, so the stored rows are copied into the
    // helper's type. An empty active id matches nothing: None, and a file that
    // omitted activeEnvironment, both use globals only.
    QVector<Environment> environments;
    environments.reserve(m_environments.size());
    for (const StoredEnvironment &stored : m_environments) {
        Environment env;
        env.id = stored.id;
        env.name = stored.name;
        env.variables = stored.variables;
        environments.append(env);
    }
    return substituteScoped(input, environments, m_activeId, m_variables->pairs(), missing);
}

QJsonObject Backend::toJson() const {
    QJsonArray requests;
    for (const Request &request : m_requests) {
        QJsonObject object{{QStringLiteral("id"), request.id},
                           {QStringLiteral("name"), request.name},
                           {QStringLiteral("method"), request.method},
                           {QStringLiteral("url"), request.url},
                           {QStringLiteral("params"), pairsToJson(request.params)},
                           {QStringLiteral("headers"), pairsToJson(request.headers)},
                           {QStringLiteral("body"), request.body},
                           {QStringLiteral("bodyMode"), request.bodyMode},
                           {QStringLiteral("formFields"), pairsToJson(request.formFields)},
                           {QStringLiteral("graphqlVariables"), request.graphqlVariables},
                           {QStringLiteral("contentType"), request.contentType},
                           {QStringLiteral("auth"), request.auth},
                           {QStringLiteral("token"), request.token},
                           {QStringLiteral("username"), request.username},
                           {QStringLiteral("password"), request.password},
                           {QStringLiteral("apiKeyName"), request.apiKeyName},
                           {QStringLiteral("apiKeyValue"), request.apiKeyValue},
                           {QStringLiteral("apiKeyIn"), request.apiKeyIn},
                           {QStringLiteral("oauthTokenUrl"), request.oauthTokenUrl},
                           {QStringLiteral("oauthClientId"), request.oauthClientId},
                           {QStringLiteral("oauthClientSecret"), request.oauthClientSecret},
                           {QStringLiteral("oauthScope"), request.oauthScope},
                           {QStringLiteral("checks"), checksToJson(request.checks)}};
        // Missing folderId means the root. Leaving it out keeps a request that
        // was never grouped identical to a version 1 file.
        if (!request.folderId.isEmpty())
            object.insert(QStringLiteral("folderId"), request.folderId);
        requests.append(object);
    }
    QJsonArray folders;
    for (const Folder &folder : m_folders) {
        folders.append(QJsonObject{{QStringLiteral("id"), folder.id},
                                   {QStringLiteral("name"), folder.name},
                                   {QStringLiteral("parentId"), folder.parentId}});
    }
    QJsonArray environments;
    for (const StoredEnvironment &env : m_environments) {
        environments.append(QJsonObject{{QStringLiteral("id"), env.id},
                                        {QStringLiteral("name"), env.name},
                                        {QStringLiteral("variables"), pairsToJson(env.variables)}});
    }
    QJsonObject root{{QStringLiteral("version"), 1},
                     {QStringLiteral("variables"), pairsToJson(m_variables->pairs())},
                     {QStringLiteral("environments"), environments},
                     {QStringLiteral("folders"), folders},
                     {QStringLiteral("requests"), requests}};
    // Omitted when nothing is active, so a cleared choice and an older file
    // that never had the key both read as globals only.
    if (!m_activeId.isEmpty())
        root.insert(QStringLiteral("activeEnvironment"), m_activeId);
    return root;
}

void Backend::readEnvironments(const QJsonObject &root) {
    QVector<StoredEnvironment> environments;
    for (const QJsonValue &value : root.value(QStringLiteral("environments")).toArray()) {
        const QJsonObject object = value.toObject();
        StoredEnvironment env;
        env.id = object.value(QStringLiteral("id")).toString();
        if (env.id.isEmpty())
            env.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        env.name = object.value(QStringLiteral("name")).toString();
        env.variables = pairsFromJson(object.value(QStringLiteral("variables")).toArray());
        environments.append(env);
    }
    m_environments = environments;
    const QString activeId = root.value(QStringLiteral("activeEnvironment")).toString();
    // A missing key is an empty string. An id that is not in the list is None.
    m_activeId = environmentRow(activeId) < 0 ? QString() : activeId;
    loadEnvironmentEditor();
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
        if (!isMethod(request.method))
            request.method = QStringLiteral("GET");
        request.url = object.value(QStringLiteral("url")).toString();
        request.params = pairsFromJson(object.value(QStringLiteral("params")).toArray());
        request.headers = pairsFromJson(object.value(QStringLiteral("headers")).toArray());
        request.body = object.value(QStringLiteral("body")).toString();
        request.bodyMode = object.value(QStringLiteral("bodyMode")).toString(QStringLiteral("raw"));
        if (request.bodyMode != QLatin1String("form") && request.bodyMode != QLatin1String("multipart")
            && request.bodyMode != QLatin1String("graphql"))
            request.bodyMode = QStringLiteral("raw");
        request.formFields = pairsFromJson(object.value(QStringLiteral("formFields")).toArray());
        request.graphqlVariables = object.value(QStringLiteral("graphqlVariables")).toString();
        request.contentType = object.value(QStringLiteral("contentType")).toString();
        request.auth = object.value(QStringLiteral("auth")).toString(QStringLiteral("none"));
        if (request.auth != QLatin1String("bearer") && request.auth != QLatin1String("basic")
            && request.auth != QLatin1String("apikey") && request.auth != QLatin1String("oauth"))
            request.auth = QStringLiteral("none");
        request.token = object.value(QStringLiteral("token")).toString();
        request.username = object.value(QStringLiteral("username")).toString();
        request.password = object.value(QStringLiteral("password")).toString();
        request.apiKeyName = object.value(QStringLiteral("apiKeyName")).toString();
        request.apiKeyValue = object.value(QStringLiteral("apiKeyValue")).toString();
        request.apiKeyIn = object.value(QStringLiteral("apiKeyIn")).toString(QStringLiteral("header"));
        if (request.apiKeyIn != QLatin1String("query"))
            request.apiKeyIn = QStringLiteral("header");
        request.oauthTokenUrl = object.value(QStringLiteral("oauthTokenUrl")).toString();
        request.oauthClientId = object.value(QStringLiteral("oauthClientId")).toString();
        request.oauthClientSecret = object.value(QStringLiteral("oauthClientSecret")).toString();
        request.oauthScope = object.value(QStringLiteral("oauthScope")).toString();
        request.checks = checksFromJson(object.value(QStringLiteral("checks")).toArray());
        request.folderId = object.value(QStringLiteral("folderId")).toString();
        requests.append(request);
    }

    // Absent on a version 1 file. An unknown shape is ignored rather than
    // failing the whole collection: the requests are still readable.
    QVector<Folder> folders;
    if (root.value(QStringLiteral("folders")).isArray()) {
        for (const QJsonValue &value : root.value(QStringLiteral("folders")).toArray()) {
            if (!value.isObject())
                continue;
            const QJsonObject object = value.toObject();
            Folder folder;
            folder.id = object.value(QStringLiteral("id")).toString();
            folder.name = object.value(QStringLiteral("name")).toString();
            folder.parentId = object.value(QStringLiteral("parentId")).toString();
            folders.append(folder);
        }
    }
    normalizeFolders(&folders, &requests);

    beginResetModel();
    m_requests = requests;
    m_folders = folders;
    m_current = -1;
    m_currentFolderId.clear();
    endResetModel();
    m_variables->setPairs(pairsFromJson(root.value(QStringLiteral("variables")).toArray()));
    readEnvironments(root);
    emit requestsChanged();
    emit environmentsChanged();
    emit foldersChanged();
    emit currentFolderIdChanged();
    return true;
}
