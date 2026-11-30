#include "auth.h"

#include "body.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>

namespace {

// The struct has one error string. The code is what a caller matches, and the
// description is what a person reads, so both are kept when the server sent
// both. A body that is JSON but has neither still needs an error, because a
// token response without an access_token cannot authorize the next request.
QString tokenError(const QJsonObject &object) {
    const QString code = object.value(QStringLiteral("error")).toString();
    const QString description = object.value(QStringLiteral("error_description")).toString();
    if (!code.isEmpty() && !description.isEmpty())
        return code + QStringLiteral(": ") + description;
    if (!code.isEmpty())
        return code;
    if (!description.isEmpty())
        return description;
    return QStringLiteral("missing access_token");
}

} // namespace

Request applyApiKey(Request request, const QString &name, const QString &value, ApiKeyIn where) {
    QVector<Pair> &rows = where == ApiKeyIn::Header ? request.headers : request.params;
    const bool header = where == ApiKeyIn::Header;
    bool found = false;
    for (Pair &row : rows) {
        const bool match = header ? row.key.compare(name, Qt::CaseInsensitive) == 0 : row.key == name;
        if (!match)
            continue;
        // Rewrite in place so the other rows, and their order, stay.
        row.key = name;
        row.value = value;
        // A disabled row of the same name would otherwise swallow the key.
        row.included = true;
        found = true;
    }
    if (!found)
        rows.append({name, value, true});
    return request;
}

TokenRequest oauthClientCredentials(const QString &tokenUrl, const QString &clientId, const QString &clientSecret,
                                    const QString &scope) {
    TokenRequest result;
    result.url = tokenUrl;
    QVector<Pair> fields{{QStringLiteral("grant_type"), QStringLiteral("client_credentials"), true}};
    // An omitted scope means the server's default. Sending scope= is a
    // different request, and some servers reject the empty parameter.
    if (!scope.isEmpty())
        fields.append({QStringLiteral("scope"), scope, true});
    result.body = encodeUrlEncoded(fields);
    result.contentType = QStringLiteral("application/x-www-form-urlencoded");
    // RFC 6749 puts the client id and secret in Basic, not in the body. The
    // value is what an Authorization header carries, including the scheme.
    const QByteArray credentials = (clientId + QLatin1Char(':') + clientSecret).toUtf8().toBase64();
    result.authorization = QStringLiteral("Basic ") + QString::fromUtf8(credentials);
    return result;
}

TokenResult parseOAuthToken(const QByteArray &json) {
    TokenResult result;
    QJsonParseError parseError;
    const QJsonDocument parsed = QJsonDocument::fromJson(json, &parseError);
    if (parseError.error != QJsonParseError::NoError || !parsed.isObject()) {
        result.error = QStringLiteral("response is not valid JSON");
        return result;
    }
    const QJsonObject object = parsed.object();
    const QJsonValue token = object.value(QStringLiteral("access_token"));
    if (!token.isString() || token.toString().isEmpty()) {
        result.error = tokenError(object);
        return result;
    }
    result.accessToken = token.toString();
    // Left as the server sent it. Assuming Bearer would hide a missing type.
    result.tokenType = object.value(QStringLiteral("token_type")).toString();
    // Optional in RFC 6749. The struct has no separate "present" flag, so an
    // omitted expires_in is 0 rather than an error.
    result.expiresIn = object.value(QStringLiteral("expires_in")).toInt();
    return result;
}
