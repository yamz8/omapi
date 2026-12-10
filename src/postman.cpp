#include "postman.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStringList>
#include <QUrl>

namespace {

const QString kSchema = QStringLiteral("https://schema.getpostman.com/json/collection/v2.1.0/collection.json");

// Postman values are not always strings. A number or bool still has to survive
// as text, because a Pair value is a QString.
QString postmanText(const QJsonValue &value) {
    if (value.isString())
        return value.toString();
    if (value.isBool())
        return value.toBool() ? QStringLiteral("true") : QStringLiteral("false");
    if (value.isDouble())
        return value.toVariant().toString();
    if (value.isObject())
        return QString::fromUtf8(QJsonDocument(value.toObject()).toJson(QJsonDocument::Compact));
    if (value.isArray())
        return QString::fromUtf8(QJsonDocument(value.toArray()).toJson(QJsonDocument::Compact));
    return {};
}

QVector<Pair> pairsFromPostman(const QJsonArray &array) {
    QVector<Pair> pairs;
    for (const QJsonValue &value : array) {
        if (!value.isObject())
            continue;
        const QJsonObject object = value.toObject();
        QString key = object.value(QStringLiteral("key")).toString();
        // A variable may identify itself by id when key is absent.
        if (key.isEmpty())
            key = object.value(QStringLiteral("id")).toString();
        if (key.isEmpty())
            key = object.value(QStringLiteral("name")).toString();
        const bool disabled = object.value(QStringLiteral("disabled")).toBool(false);
        pairs.append({key, postmanText(object.value(QStringLiteral("value"))), !disabled});
    }
    return pairs;
}

// Some exports store headers as one "Name: value" string rather than an array.
QVector<Pair> headersFromPostman(const QJsonValue &header) {
    if (header.isArray())
        return pairsFromPostman(header.toArray());
    if (!header.isString())
        return {};
    QVector<Pair> pairs;
    for (const QString &line : header.toString().split(QLatin1Char('\n'))) {
        const QString trimmed = line.trimmed();
        const int colon = trimmed.indexOf(QLatin1Char(':'));
        if (colon <= 0)
            continue;
        pairs.append({trimmed.left(colon).trimmed(), trimmed.mid(colon + 1).trimmed(), true});
    }
    return pairs;
}

QString joinHost(const QJsonValue &host) {
    if (host.isArray()) {
        QStringList parts;
        for (const QJsonValue &part : host.toArray()) {
            const QString text = postmanText(part);
            if (!text.isEmpty())
                parts << text;
        }
        return parts.join(QLatin1Char('.'));
    }
    return postmanText(host);
}

QString joinPath(const QJsonValue &path) {
    if (path.isString())
        return path.toString();
    if (!path.isArray())
        return {};
    QStringList parts;
    for (const QJsonValue &part : path.toArray()) {
        if (part.isObject())
            parts << postmanText(part.toObject().value(QStringLiteral("value")));
        else
            parts << postmanText(part);
    }
    return parts.join(QLatin1Char('/'));
}

// Query string of a URL, without asking QUrl to parse it. A template such as
// {{host}}/v1 is not a URL yet, and QUrl would mangle it.
QVector<Pair> queryFromUrlString(const QString &url) {
    const int hash = url.indexOf(QLatin1Char('#'));
    const QString main = hash < 0 ? url : url.left(hash);
    const int query = main.indexOf(QLatin1Char('?'));
    if (query < 0)
        return {};
    QVector<Pair> pairs;
    for (const QString &part : main.mid(query + 1).split(QLatin1Char('&'))) {
        if (part.isEmpty())
            continue;
        const int eq = part.indexOf(QLatin1Char('='));
        const QString key = eq < 0 ? part : part.left(eq);
        const QString value = eq < 0 ? QString() : part.mid(eq + 1);
        pairs.append({QUrl::fromPercentEncoding(key.toUtf8()), QUrl::fromPercentEncoding(value.toUtf8()), true});
    }
    return pairs;
}

// raw is the URL the user typed. When an export omitted it, the broken-down
// host and path are the only copy, so build one rather than drop the request.
QString urlFromParts(const QJsonObject &url) {
    const QString raw = url.value(QStringLiteral("raw")).toString();
    if (!raw.isEmpty())
        return raw;

    const QString protocol = url.value(QStringLiteral("protocol")).toString();
    const QString host = joinHost(url.value(QStringLiteral("host")));
    const QString port = postmanText(url.value(QStringLiteral("port")));
    QString path = joinPath(url.value(QStringLiteral("path")));
    if (host.isEmpty() && path.isEmpty() && protocol.isEmpty())
        return {};

    QString built;
    if (!protocol.isEmpty())
        built += protocol + QStringLiteral("://");
    built += host;
    if (!port.isEmpty())
        built += QLatin1Char(':') + port;
    if (!path.isEmpty()) {
        if (!built.isEmpty() && !path.startsWith(QLatin1Char('/')))
            built += QLatin1Char('/');
        built += path;
    }

    QStringList query;
    for (const QJsonValue &value : url.value(QStringLiteral("query")).toArray()) {
        if (!value.isObject())
            continue;
        const QJsonObject param = value.toObject();
        if (param.value(QStringLiteral("disabled")).toBool(false))
            continue;
        const QString key = param.value(QStringLiteral("key")).toString();
        if (key.isEmpty())
            continue;
        query << key + QLatin1Char('=') + postmanText(param.value(QStringLiteral("value")));
    }
    if (!query.isEmpty())
        built += QLatin1Char('?') + query.join(QLatin1Char('&'));
    const QString hash = url.value(QStringLiteral("hash")).toString();
    if (!hash.isEmpty())
        built += hash.startsWith(QLatin1Char('#')) ? hash : QLatin1Char('#') + hash;
    return built;
}

QString urlText(const QJsonValue &url) {
    if (url.isString())
        return url.toString();
    if (url.isObject())
        return urlFromParts(url.toObject());
    return {};
}

QVector<Pair> queryParams(const QJsonValue &url, const QString &urlString) {
    // The query array carries disabled parameters that the raw URL leaves out.
    if (url.isObject() && url.toObject().contains(QStringLiteral("query")))
        return pairsFromPostman(url.toObject().value(QStringLiteral("query")).toArray());
    return queryFromUrlString(urlString);
}

QString authAttribute(const QJsonValue &attributes, const QString &key) {
    if (attributes.isArray()) {
        for (const QJsonValue &item : attributes.toArray()) {
            const QJsonObject object = item.toObject();
            if (object.value(QStringLiteral("key")).toString() == key)
                return postmanText(object.value(QStringLiteral("value")));
        }
        return {};
    }
    // v2.0 stored basic auth as an object of username and password, not an array.
    if (!attributes.isObject())
        return {};
    const QJsonObject object = attributes.toObject();
    if (object.contains(key))
        return postmanText(object.value(key));
    if (object.value(QStringLiteral("key")).toString() == key)
        return postmanText(object.value(QStringLiteral("value")));
    return {};
}

void applyAuth(Request *request, const QJsonValue &authValue) {
    if (!authValue.isObject())
        return;
    const QJsonObject auth = authValue.toObject();
    const QString type = auth.value(QStringLiteral("type")).toString().toLower();
    if (type == QLatin1String("bearer")) {
        request->auth = QStringLiteral("bearer");
        request->token = authAttribute(auth.value(QStringLiteral("bearer")), QStringLiteral("token"));
    } else if (type == QLatin1String("basic")) {
        request->auth = QStringLiteral("basic");
        request->username = authAttribute(auth.value(QStringLiteral("basic")), QStringLiteral("username"));
        request->password = authAttribute(auth.value(QStringLiteral("basic")), QStringLiteral("password"));
    } else if (type == QLatin1String("apikey")) {
        const QJsonValue key = auth.value(QStringLiteral("apikey"));
        request->auth = QStringLiteral("apikey");
        request->apiKeyName = authAttribute(key, QStringLiteral("key"));
        request->apiKeyValue = authAttribute(key, QStringLiteral("value"));
        request->apiKeyIn = authAttribute(key, QStringLiteral("in")) == QLatin1String("query") ? QStringLiteral("query")
                                                                                              : QStringLiteral("header");
    } else if (type == QLatin1String("oauth2")) {
        const QJsonValue oauth = auth.value(QStringLiteral("oauth2"));
        request->auth = QStringLiteral("oauth");
        request->token = authAttribute(oauth, QStringLiteral("accessToken"));
        request->oauthTokenUrl = authAttribute(oauth, QStringLiteral("accessTokenUrl"));
        request->oauthClientId = authAttribute(oauth, QStringLiteral("clientId"));
        request->oauthClientSecret = authAttribute(oauth, QStringLiteral("clientSecret"));
        request->oauthScope = authAttribute(oauth, QStringLiteral("scope"));
    }
}

// Postman has four bodies this app also has. A file row in a form has no
// text to keep, so it arrives as a name with an empty value.
void applyBody(Request *request, const QJsonValue &bodyValue) {
    if (!bodyValue.isObject())
        return;
    const QJsonObject body = bodyValue.toObject();
    const QString mode = body.value(QStringLiteral("mode")).toString();
    if (mode == QLatin1String("urlencoded")) {
        request->bodyMode = QStringLiteral("form");
        request->formFields = pairsFromPostman(body.value(QStringLiteral("urlencoded")).toArray());
    } else if (mode == QLatin1String("formdata")) {
        request->bodyMode = QStringLiteral("multipart");
        request->formFields = pairsFromPostman(body.value(QStringLiteral("formdata")).toArray());
    } else if (mode == QLatin1String("graphql")) {
        const QJsonObject graphql = body.value(QStringLiteral("graphql")).toObject();
        request->bodyMode = QStringLiteral("graphql");
        request->body = graphql.value(QStringLiteral("query")).toString();
        request->graphqlVariables = postmanText(graphql.value(QStringLiteral("variables")));
    } else {
        request->body = body.value(QStringLiteral("raw")).toString();
    }
}

void applyContentType(Request *request) {
    for (const Pair &header : request->headers) {
        if (header.included && header.key.compare(QLatin1String("Content-Type"), Qt::CaseInsensitive) == 0) {
            request->contentType = header.value;
            return;
        }
    }
}

Request requestFromItem(const QJsonObject &item, const QJsonValue &inheritedAuth) {
    Request request;
    request.id = item.value(QStringLiteral("id")).toString();
    request.name = item.value(QStringLiteral("name")).toString();

    const QJsonValue requestValue = item.value(QStringLiteral("request"));
    // The schema allows the request itself to be a URL string. The method is then GET.
    if (requestValue.isString()) {
        request.url = requestValue.toString();
        request.params = queryFromUrlString(request.url);
        return request;
    }

    const QJsonObject object = requestValue.toObject();
    // The app stores methods in uppercase. A collection that says "get" is the same request.
    const QString method = object.value(QStringLiteral("method")).toString();
    if (!method.isEmpty())
        request.method = method.toUpper();
    const QJsonValue url = object.value(QStringLiteral("url"));
    request.url = urlText(url);
    request.params = queryParams(url, request.url);
    request.headers = headersFromPostman(object.value(QStringLiteral("header")));
    applyBody(&request, object.value(QStringLiteral("body")));
    // A request with no auth of its own uses its folder's, or the collection's.
    applyAuth(&request, object.contains(QStringLiteral("auth")) ? object.value(QStringLiteral("auth")) : inheritedAuth);
    applyContentType(&request);
    return request;
}

// An item array is a folder, even if a request slipped in beside it: that is
// how Postman groups requests. Anything else is a request.
CollectionNode nodeFromItem(const QJsonObject &object, const QJsonValue &inheritedAuth) {
    CollectionNode node;
    node.id = object.value(QStringLiteral("id")).toString();
    node.name = object.value(QStringLiteral("name")).toString();
    if (object.value(QStringLiteral("item")).isArray()) {
        node.folder = true;
        const QJsonValue auth = object.contains(QStringLiteral("auth")) ? object.value(QStringLiteral("auth")) : inheritedAuth;
        for (const QJsonValue &child : object.value(QStringLiteral("item")).toArray()) {
            if (child.isObject())
                node.children.append(nodeFromItem(child.toObject(), auth));
        }
        return node;
    }
    node.request = requestFromItem(object, inheritedAuth);
    node.request.id = node.id;
    node.request.name = node.name;
    return node;
}

QJsonArray pairsToPostman(const QVector<Pair> &pairs) {
    QJsonArray array;
    for (const Pair &pair : pairs) {
        QJsonObject object{{QStringLiteral("key"), pair.key}, {QStringLiteral("value"), pair.value}};
        if (!pair.included)
            object.insert(QStringLiteral("disabled"), true);
        array.append(object);
    }
    return array;
}

QJsonObject urlToPostman(const Request &request) {
    // raw only. A template such as {{host}}/v1 is not a URL yet, so splitting
    // it into protocol and host would mangle it.
    QJsonObject url{{QStringLiteral("raw"), request.url}};
    if (!request.params.isEmpty())
        url.insert(QStringLiteral("query"), pairsToPostman(request.params));
    return url;
}

QJsonArray headersToPostman(const Request &request) {
    QJsonArray headers = pairsToPostman(request.headers);
    bool hasType = false;
    for (const Pair &header : request.headers) {
        if (header.key.compare(QLatin1String("Content-Type"), Qt::CaseInsensitive) == 0) {
            hasType = true;
            break;
        }
    }
    if (!hasType && !request.contentType.isEmpty() && request.bodyMode == QLatin1String("raw")) {
        headers.append(QJsonObject{{QStringLiteral("key"), QStringLiteral("Content-Type")},
                                   {QStringLiteral("value"), request.contentType}});
    }
    return headers;
}

QJsonObject authToPostman(const Request &request) {
    if (request.auth == QLatin1String("bearer")) {
        return {{QStringLiteral("type"), QStringLiteral("bearer")},
                {QStringLiteral("bearer"),
                 QJsonArray{QJsonObject{{QStringLiteral("key"), QStringLiteral("token")},
                                        {QStringLiteral("value"), request.token},
                                        {QStringLiteral("type"), QStringLiteral("string")}}}}};
    }
    if (request.auth == QLatin1String("basic")) {
        return {{QStringLiteral("type"), QStringLiteral("basic")},
                {QStringLiteral("basic"),
                 QJsonArray{QJsonObject{{QStringLiteral("key"), QStringLiteral("username")},
                                        {QStringLiteral("value"), request.username},
                                        {QStringLiteral("type"), QStringLiteral("string")}},
                            QJsonObject{{QStringLiteral("key"), QStringLiteral("password")},
                                        {QStringLiteral("value"), request.password},
                                        {QStringLiteral("type"), QStringLiteral("string")}}}}};
    }
    const auto attribute = [](const char *key, const QString &value) {
        return QJsonObject{{QStringLiteral("key"), QString::fromLatin1(key)},
                           {QStringLiteral("value"), value},
                           {QStringLiteral("type"), QStringLiteral("string")}};
    };
    if (request.auth == QLatin1String("apikey")) {
        return {{QStringLiteral("type"), QStringLiteral("apikey")},
                {QStringLiteral("apikey"),
                 QJsonArray{attribute("key", request.apiKeyName), attribute("value", request.apiKeyValue),
                            attribute("in", request.apiKeyIn == QLatin1String("query") ? QStringLiteral("query")
                                                                                      : QStringLiteral("header"))}}};
    }
    if (request.auth == QLatin1String("oauth")) {
        return {{QStringLiteral("type"), QStringLiteral("oauth2")},
                {QStringLiteral("oauth2"),
                 QJsonArray{attribute("grant_type", QStringLiteral("client_credentials")),
                            attribute("accessToken", request.token),
                            attribute("accessTokenUrl", request.oauthTokenUrl),
                            attribute("clientId", request.oauthClientId),
                            attribute("clientSecret", request.oauthClientSecret),
                            attribute("scope", request.oauthScope),
                            attribute("addTokenTo", QStringLiteral("header"))}}};
    }
    return {};
}

QJsonObject bodyToPostman(const Request &request) {
    if (request.bodyMode == QLatin1String("form")) {
        return {{QStringLiteral("mode"), QStringLiteral("urlencoded")},
                {QStringLiteral("urlencoded"), pairsToPostman(request.formFields)}};
    }
    if (request.bodyMode == QLatin1String("multipart")) {
        QJsonArray fields;
        for (const QJsonValue &value : pairsToPostman(request.formFields)) {
            QJsonObject field = value.toObject();
            field.insert(QStringLiteral("type"), QStringLiteral("text"));
            fields.append(field);
        }
        return {{QStringLiteral("mode"), QStringLiteral("formdata")}, {QStringLiteral("formdata"), fields}};
    }
    if (request.bodyMode == QLatin1String("graphql")) {
        return {{QStringLiteral("mode"), QStringLiteral("graphql")},
                {QStringLiteral("graphql"), QJsonObject{{QStringLiteral("query"), request.body},
                                                        {QStringLiteral("variables"), request.graphqlVariables}}}};
    }
    if (request.body.isEmpty())
        return {};
    return {{QStringLiteral("mode"), QStringLiteral("raw")}, {QStringLiteral("raw"), request.body}};
}

QJsonObject nodeToPostman(const CollectionNode &node) {
    if (node.folder) {
        QJsonArray children;
        for (const CollectionNode &child : node.children)
            children.append(nodeToPostman(child));
        QJsonObject folder{{QStringLiteral("name"), node.name}, {QStringLiteral("item"), children}};
        if (!node.id.isEmpty())
            folder.insert(QStringLiteral("id"), node.id);
        return folder;
    }

    const QString name = node.name.isEmpty() ? node.request.name : node.name;
    const QString id = node.id.isEmpty() ? node.request.id : node.id;
    QJsonObject request{{QStringLiteral("method"),
                         node.request.method.isEmpty() ? QStringLiteral("GET") : node.request.method},
                        {QStringLiteral("header"), headersToPostman(node.request)},
                        {QStringLiteral("url"), urlToPostman(node.request)}};
    const QJsonObject body = bodyToPostman(node.request);
    if (!body.isEmpty())
        request.insert(QStringLiteral("body"), body);
    const QJsonObject auth = authToPostman(node.request);
    if (!auth.isEmpty())
        request.insert(QStringLiteral("auth"), auth);

    QJsonObject item{{QStringLiteral("name"), name}, {QStringLiteral("request"), request}};
    if (!id.isEmpty())
        item.insert(QStringLiteral("id"), id);
    return item;
}

} // namespace

PostmanImport importPostman(const QByteArray &json) {
    PostmanImport result;
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(json, &parseError);
    if (parseError.error != QJsonParseError::NoError) {
        result.error = QStringLiteral("Not valid JSON: ") + parseError.errorString();
        return result;
    }
    if (!document.isObject()) {
        result.error = QStringLiteral("Collection is not a JSON object");
        return result;
    }

    const QJsonObject root = document.object();
    const QJsonObject info = root.value(QStringLiteral("info")).toObject();
    CollectionNode folder;
    folder.folder = true;
    folder.name = info.value(QStringLiteral("name")).toString();
    folder.id = info.value(QStringLiteral("_postman_id")).toString();
    for (const QJsonValue &value : root.value(QStringLiteral("item")).toArray()) {
        if (value.isObject())
            folder.children.append(nodeFromItem(value.toObject(), root.value(QStringLiteral("auth"))));
    }
    result.items = {folder};
    result.variables = pairsFromPostman(root.value(QStringLiteral("variable")).toArray());
    return result;
}

QByteArray exportPostman(const QVector<CollectionNode> &items, const QVector<Pair> &variables) {
    QJsonArray itemArray;
    for (const CollectionNode &node : items)
        itemArray.append(nodeToPostman(node));
    const QJsonObject root{{QStringLiteral("info"),
                            QJsonObject{{QStringLiteral("name"), QStringLiteral("Omapi")},
                                        {QStringLiteral("schema"), kSchema}}},
                           {QStringLiteral("item"), itemArray},
                           {QStringLiteral("variable"), pairsToPostman(variables)}};
    return QJsonDocument(root).toJson(QJsonDocument::Indented);
}
