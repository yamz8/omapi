#pragma once

#include <QByteArray>
#include <QList>
#include <QPair>
#include <QString>
#include <QVector>

// One assertion against a response. kind is "status", "header", or "json".
// path is the header name or a dot-separated object path; a status check
// ignores it. expected is the text the response must equal.
struct Check {
    QString kind;
    QString path;
    QString expected;
};

struct CheckResult {
    bool passed = false;
    QString message;
};

// One result per check, in the same order. A failure does not skip the rest,
// so the caller can show every miss, not only the first.
QVector<CheckResult> runChecks(const QVector<Check> &checks, int status,
                               const QList<QPair<QString, QString>> &headers, const QByteArray &body);
