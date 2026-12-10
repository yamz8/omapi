#pragma once

#include <QObject>
#include <QStringList>
#include <QUrl>

// The desktop's own open and save dialogs. Abstract so the tests can answer
// for the user without a portal running.
class FilePicker : public QObject {
    Q_OBJECT

public:
    explicit FilePicker(QObject *parent = nullptr) : QObject(parent) {}
    ~FilePicker() override = default;

    // patterns are globs such as "*.json". filterName is what the dialog
    // calls them.
    virtual void open(const QString &title, const QString &filterName, const QStringList &patterns) = 0;
    virtual void save(const QString &title, const QString &suggestedName, const QString &filterName,
                      const QStringList &patterns) = 0;

signals:
    // Not emitted when the dialog is dismissed: nothing was chosen.
    void selected(const QUrl &url);
    void failed(const QString &message);
};
