#pragma once

#include <QStringList>

#include "backend.h"

// A named set of variables. Only the environment whose id is active is
// consulted; the others are not a fallback.
struct Environment {
    QString id;
    QString name;
    QVector<Pair> variables;
};

// Replace {{name}} from the active environment, then from globals. Disabled
// pairs do not count, so a switched-off active value does not hide a global.
// One pass: a value is inserted as text and not scanned again, so a variable
// cannot expand another and cannot loop. An unresolved name is appended to
// missing and left as it was written. The name inside the braces is trimmed.
QString substituteScoped(const QString &input, const QVector<Environment> &environments, const QString &activeId,
                         const QVector<Pair> &globals, QStringList *missing);
