#include "docs.h"

namespace {

// Markdown only defines six heading levels. A deeper folder stays at the last
// one so a viewer still treats the line as a heading.
QString marks(int level) {
    return QString(qBound(1, level, 6), QLatin1Char('#'));
}

// A newline in a heading would swallow the next line. Names stay one line.
QString headingText(const QString &name) {
    QString text = name;
    text.replace(QLatin1Char('\n'), QLatin1Char(' '));
    text.replace(QLatin1Char('\r'), QLatin1Char(' '));
    const QString trimmed = text.trimmed();
    return trimmed.isEmpty() ? QStringLiteral("Untitled") : trimmed;
}

// The fence has to be longer than any run of backticks in the body, or the
// body would close the block early and the rest would render as markup.
QString fenceFor(const QString &body) {
    QString fence = QStringLiteral("```");
    while (body.contains(fence))
        fence += QLatin1Char('`');
    return fence;
}

void writePairs(QString *out, const QVector<Pair> &pairs) {
    if (pairs.isEmpty()) {
        *out += QStringLiteral("(none)\n\n");
        return;
    }
    for (const Pair &pair : pairs) {
        *out += QStringLiteral("- ") + pair.key + QStringLiteral(": ") + pair.value;
        if (!pair.included)
            *out += QStringLiteral(" (disabled)");
        *out += QLatin1Char('\n');
    }
    *out += QLatin1Char('\n');
}

void writeRequest(QString *out, const Request &request) {
    const QString method = request.method.isEmpty() ? QStringLiteral("GET") : request.method;
    *out += QStringLiteral("Method: ") + method + QStringLiteral("\n\n");
    *out += QStringLiteral("URL: ") + request.url + QStringLiteral("\n\n");
    if (request.auth == QLatin1String("bearer")) {
        *out += QStringLiteral("Auth: Bearer\n\n");
        if (!request.token.isEmpty())
            *out += QStringLiteral("Token: ") + request.token + QStringLiteral("\n\n");
    } else if (request.auth == QLatin1String("basic")) {
        *out += QStringLiteral("Auth: Basic\n\n");
        if (!request.username.isEmpty())
            *out += QStringLiteral("Username: ") + request.username + QStringLiteral("\n\n");
    }
    if (!request.params.isEmpty()) {
        *out += QStringLiteral("Params:\n\n");
        writePairs(out, request.params);
    }
    *out += QStringLiteral("Headers:\n\n");
    writePairs(out, request.headers);
    *out += QStringLiteral("Body:\n\n");
    if (request.body.isEmpty()) {
        *out += QStringLiteral("(none)\n\n");
        return;
    }
    const QString fence = fenceFor(request.body);
    *out += fence + QLatin1Char('\n') + request.body;
    if (!request.body.endsWith(QLatin1Char('\n')))
        *out += QLatin1Char('\n');
    *out += fence + QStringLiteral("\n\n");
}

void writeNodes(QString *out, const QVector<CollectionNode> &nodes, int level) {
    const QString heading = marks(level);
    for (const CollectionNode &node : nodes) {
        if (node.folder) {
            *out += heading + QLatin1Char(' ') + headingText(node.name) + QStringLiteral("\n\n");
            writeNodes(out, node.children, level + 1);
            continue;
        }
        const QString name = node.name.isEmpty() ? node.request.name : node.name;
        *out += heading + QLatin1Char(' ') + headingText(name) + QStringLiteral("\n\n");
        writeRequest(out, node.request);
    }
}

} // namespace

QString collectionMarkdown(const QVector<CollectionNode> &items, const QVector<Pair> &variables) {
    QString out;
    if (!variables.isEmpty()) {
        out += QStringLiteral("# Variables\n\n");
        writePairs(&out, variables);
    }
    writeNodes(&out, items, 1);
    return out;
}
