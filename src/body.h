#pragma once

#include "backend.h"

#include <QByteArray>
#include <QString>
#include <QVector>

// application/x-www-form-urlencoded. Empty keys and disabled pairs are left
// out: a nameless field cannot be addressed, and a disabled row is kept in
// the editor without being sent. Keys and values are percent-encoded.
QByteArray encodeUrlEncoded(const QVector<Pair> &fields);

// A multipart/form-data body and the Content-Type that names its boundary.
// Text parts only: a filename parameter would make the part a file upload.
struct Multipart {
    QByteArray body;
    QByteArray contentType;
};

Multipart encodeMultipart(const QVector<Pair> &fields, const QString &boundary);

// {"query": ..., "variables": ...} as JSON. An empty variablesJson is {},
// because a blank editor field means variables were omitted, not that the
// JSON is invalid. Invalid variables JSON sets error and leaves body empty
// so it cannot be posted by mistake.
struct GraphqlBody {
    QString body;
    QString contentType;
    QString error;
};

GraphqlBody encodeGraphql(const QString &query, const QString &variablesJson);

// raw, json, text, xml, form, multipart, or graphql, unchanged. Any other
// mode is raw, so a caller can switch on a closed set and a typo cannot
// become a new mode.
QString bodyModeLabel(const QString &mode);
