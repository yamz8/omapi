#include "body.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QUrl>

namespace {

// A quote or backslash in a field name would close the Content-Disposition
// parameter early, and a CR or LF would start a new header. Escape the first
// two and drop the line breaks so the part stays one header block.
QByteArray dispositionName(const QString &name) {
    QString cleaned;
    cleaned.reserve(name.size());
    for (const QChar ch : name) {
        if (ch == QLatin1Char('\r') || ch == QLatin1Char('\n'))
            continue;
        if (ch == QLatin1Char('"') || ch == QLatin1Char('\\'))
            cleaned += QLatin1Char('\\');
        cleaned += ch;
    }
    return cleaned.toUtf8();
}

} // namespace

QByteArray encodeUrlEncoded(const QVector<Pair> &fields) {
    QByteArray out;
    for (const Pair &field : fields) {
        if (!field.included || field.key.isEmpty())
            continue;
        if (!out.isEmpty())
            out += '&';
        // Same percent-encoding as the query string, so a space is %20 and a
        // value round-trips with QUrl::fromPercentEncoding. A plus for space
        // is a second convention the rest of the app does not use.
        out += QUrl::toPercentEncoding(field.key);
        out += '=';
        out += QUrl::toPercentEncoding(field.value);
    }
    return out;
}

Multipart encodeMultipart(const QVector<Pair> &fields, const QString &boundary) {
    // RFC 2046 delimiters are CRLF. A lone LF is a different body, and some
    // servers then treat the boundary as part of the value.
    const QByteArray marker = boundary.toUtf8();
    const QByteArray crlf = QByteArrayLiteral("\r\n");
    QByteArray body;
    for (const Pair &field : fields) {
        // Same skip as the urlencoded body: Pair::included is whether the row
        // is sent, and an empty name is not a field.
        if (!field.included || field.key.isEmpty())
            continue;
        body += "--";
        body += marker;
        body += crlf;
        body += "Content-Disposition: form-data; name=\"";
        body += dispositionName(field.key);
        body += "\"";
        body += crlf;
        body += crlf;
        body += field.value.toUtf8();
        body += crlf;
    }
    body += "--";
    body += marker;
    body += "--";
    body += crlf;

    Multipart result;
    result.body = body;
    // The boundary is placed as given. Quoting it would not match the
    // Content-Type form the caller is documented to receive.
    result.contentType = QByteArrayLiteral("multipart/form-data; boundary=") + marker;
    return result;
}

GraphqlBody encodeGraphql(const QString &query, const QString &variablesJson) {
    GraphqlBody result;
    QJsonObject variables;
    if (!variablesJson.isEmpty()) {
        QJsonParseError parseError;
        const QJsonDocument parsed = QJsonDocument::fromJson(variablesJson.toUtf8(), &parseError);
        // A JSON array or string is valid JSON and still not a variables map.
        // Embedding it would not be the {"variables": {...}} body.
        if (parseError.error != QJsonParseError::NoError) {
            result.error = QStringLiteral("variables are not valid JSON");
            return result;
        }
        if (!parsed.isObject()) {
            result.error = QStringLiteral("variables must be a JSON object");
            return result;
        }
        variables = parsed.object();
    }

    const QJsonObject payload{{QStringLiteral("query"), query}, {QStringLiteral("variables"), variables}};
    // Compact, so the bytes do not depend on indentation. The body is a
    // request payload, not a document a person edits.
    result.body = QString::fromUtf8(QJsonDocument(payload).toJson(QJsonDocument::Compact));
    result.contentType = QStringLiteral("application/json");
    return result;
}

QString bodyModeLabel(const QString &mode) {
    // Tokens, not translated words: the window owns display text, and a new
    // string here would have to be added to every catalog.
    static const QLatin1String known[] = {
        QLatin1String("raw"),  QLatin1String("json"),      QLatin1String("text"), QLatin1String("xml"),
        QLatin1String("form"), QLatin1String("multipart"), QLatin1String("graphql"),
    };
    for (const QLatin1String token : known) {
        if (mode == token)
            return mode;
    }
    return QStringLiteral("raw");
}
