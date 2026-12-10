#pragma once

#include <QColor>
#include <QSyntaxHighlighter>
#include <QVariantMap>

// Colors JSON in a text document: keys, strings, numbers, and the three
// words. It only paints; the text it is given is never changed.
class JsonHighlighter : public QSyntaxHighlighter {
    Q_OBJECT
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY changed)
    Q_PROPERTY(QVariantMap colors READ colors WRITE setColors NOTIFY changed)

public:
    explicit JsonHighlighter(QTextDocument *document);

    bool active() const { return m_active; }
    void setActive(bool active);
    QVariantMap colors() const { return m_colors; }
    void setColors(const QVariantMap &colors);

signals:
    void changed();

protected:
    void highlightBlock(const QString &text) override;

private:
    QColor color(const QString &key) const;

    bool m_active = false;
    QVariantMap m_colors;
};
