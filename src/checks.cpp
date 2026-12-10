#include "checks.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QLatin1Char>

#include <cmath>

namespace {

// Qt stores every JSON number as a double, and QJsonValue::toString() is empty
// for a number, so the text has to be built here. A whole number is written
// without a decimal: a check says "2", which is what the body shows, not "2.0".
QString numberText(double value) {
    if (std::isfinite(value)) {
        const double truncated = std::trunc(value);
        // Every integer up to 2^53 is exact in a double and fits in a qlonglong,
        // so the cast cannot overflow or round.
        constexpr double maxExact = 0x1p53;
        if (truncated == value && truncated >= -maxExact && truncated <= maxExact)
            return QString::number(static_cast<qlonglong>(truncated));
    }
    QJsonArray wrapped;
    wrapped.append(value);
    const QByteArray json = QJsonDocument(wrapped).toJson(QJsonDocument::Compact);
    return QString::fromUtf8(json.mid(1, json.size() - 2));
}

// The text a check compares against. Strings are their contents, not a quoted
// JSON literal, because that is what a person types as the expected value.
QString valueText(const QJsonValue &value) {
    if (value.isDouble())
        return numberText(value.toDouble());
    if (value.isString())
        return value.toString();
    if (value.isBool())
        return value.toBool() ? QStringLiteral("true") : QStringLiteral("false");
    if (value.isArray())
        return QString::fromUtf8(QJsonDocument(value.toArray()).toJson(QJsonDocument::Compact));
    if (value.isObject())
        return QString::fromUtf8(QJsonDocument(value.toObject()).toJson(QJsonDocument::Compact));
    return QStringLiteral("null");
}

CheckResult checkStatus(const Check &check, int status) {
    const QString actual = QString::number(status);
    if (actual == check.expected)
        return {true, QStringLiteral("status is ") + actual};
    return {false, QStringLiteral("status is ") + actual + QStringLiteral(", expected ") + check.expected};
}

// Field names are case-insensitive; the value is not. That is the HTTP rule,
// so Content-Type and content-type are one check and "JSON" is not "json".
CheckResult checkHeader(const Check &check, const QList<QPair<QString, QString>> &headers) {
    const QPair<QString, QString> *found = nullptr;
    for (const auto &header : headers) {
        if (header.first.compare(check.path, Qt::CaseInsensitive) != 0)
            continue;
        if (header.second == check.expected)
            return {true, QStringLiteral("header ") + check.path + QStringLiteral(" is ") + header.second};
        if (!found)
            found = &header;
    }
    if (!found)
        return {false, QStringLiteral("header ") + check.path + QStringLiteral(" is missing")};
    return {false, QStringLiteral("header ") + check.path + QStringLiteral(" is ") + found->second
                       + QStringLiteral(", expected ") + check.expected};
}

CheckResult checkJson(const Check &check, const QByteArray &body) {
    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(body, &error);
    // A body that is not JSON has no path to read. Failing the parse, rather
    // than reporting a missing key, keeps a broken response distinct from a
    // response that simply lacks the field.
    if (error.error != QJsonParseError::NoError || document.isNull())
        return {false, QStringLiteral("response is not JSON")};

    QJsonValue current = document.isArray() ? QJsonValue(document.array()) : QJsonValue(document.object());
    if (!check.path.isEmpty()) {
        QString walked;
        for (const QString &key : check.path.split(QLatin1Char('.'))) {
            // users.0.name: a number steps into an array.
            if (current.isArray()) {
                bool isIndex = false;
                const int at = key.toInt(&isIndex);
                if (!walked.isEmpty())
                    walked += QLatin1Char('.');
                walked += key;
                const QJsonArray array = current.toArray();
                if (!isIndex || at < 0 || at >= array.size())
                    return {false, walked + QStringLiteral(" is missing")};
                current = array.at(at);
                continue;
            }
            if (!current.isObject()) {
                const QString where = walked.isEmpty() ? QStringLiteral("response") : walked;
                return {false, where + QStringLiteral(" is not an object")};
            }
            if (!walked.isEmpty())
                walked += QLatin1Char('.');
            walked += key;
            const QJsonObject object = current.toObject();
            if (!object.contains(key))
                return {false, walked + QStringLiteral(" is missing")};
            current = object.value(key);
        }
    }

    const QString actual = valueText(current);
    const QString where = check.path.isEmpty() ? QStringLiteral("value") : check.path;
    if (actual == check.expected)
        return {true, where + QStringLiteral(" is ") + actual};
    return {false, where + QStringLiteral(" is ") + actual + QStringLiteral(", expected ") + check.expected};
}

} // namespace

QVector<CheckResult> runChecks(const QVector<Check> &checks, int status,
                               const QList<QPair<QString, QString>> &headers, const QByteArray &body) {
    QVector<CheckResult> results;
    results.reserve(checks.size());
    for (const Check &check : checks) {
        if (check.kind == QStringLiteral("status"))
            results.append(checkStatus(check, status));
        else if (check.kind == QStringLiteral("header"))
            results.append(checkHeader(check, headers));
        else if (check.kind == QStringLiteral("json"))
            results.append(checkJson(check, body));
        else
            results.append({false, QStringLiteral("unknown check kind")});
    }
    return results;
}
