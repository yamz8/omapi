#pragma once

#include "backend.h"
#include "checks.h"

#include <QByteArray>
#include <QList>
#include <QPair>
#include <functional>

// What send returned. error is set when there is no response to check; status,
// headers, and body are the response otherwise.
struct RunExchange {
    int status = 0;
    QByteArray body;
    QList<QPair<QString, QString>> headers;
    QString error;
};

using SendFunction = std::function<RunExchange(const Request &)>;

struct RunRow {
    QString name;
    QString method;
    QString url;
    bool passed = false;
    QString summary;
};

struct RunReport {
    QVector<RunRow> rows;
    int passed = 0;
    int failed = 0;
};

// Runs every request through send, then the same checks. send is supplied by
// the caller, so this never opens a socket itself.
RunReport runCollection(const QVector<Request> &requests, const QVector<Check> &checks, const SendFunction &send);
