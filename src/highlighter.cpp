#include "highlighter.h"

#include <QRegularExpression>

namespace {

// Qt lays out a line's formats in quadratic time, so a minified response on
// one very long line is left plain rather than freezing the window.
constexpr int kMaxLine = 4000;

} // namespace

JsonHighlighter::JsonHighlighter(QTextDocument *document) : QSyntaxHighlighter(document) {}

void JsonHighlighter::setActive(bool active) {
    if (m_active == active)
        return;
    m_active = active;
    emit changed();
    rehighlight();
}

void JsonHighlighter::setColors(const QVariantMap &colors) {
    if (m_colors == colors)
        return;
    m_colors = colors;
    emit changed();
    if (m_active)
        rehighlight();
}

QColor JsonHighlighter::color(const QString &key) const {
    return m_colors.value(key).value<QColor>();
}

void JsonHighlighter::highlightBlock(const QString &text) {
    if (!m_active || text.size() > kMaxLine)
        return;
    static const QRegularExpression token(
        QStringLiteral("(\"(?:[^\"\\\\]|\\\\.)*\")(\\s*:)?|(-?\\b\\d+(?:\\.\\d+)?(?:[eE][+-]?\\d+)?\\b)|\\b(true|false|null)\\b"));
    for (auto it = token.globalMatch(text); it.hasNext();) {
        const QRegularExpressionMatch match = it.next();
        QColor paint;
        int start = match.capturedStart();
        int length = match.capturedLength();
        if (match.hasCaptured(1)) {
            // A string before a colon is a key; the colon keeps the text color.
            paint = color(match.hasCaptured(2) ? QStringLiteral("blue") : QStringLiteral("green"));
            start = match.capturedStart(1);
            length = match.capturedLength(1);
        } else if (match.hasCaptured(3)) {
            paint = color(QStringLiteral("orange"));
        } else {
            paint = color(QStringLiteral("magenta"));
        }
        if (paint.isValid())
            setFormat(start, length, paint);
    }
}
