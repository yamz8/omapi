#pragma once

#include <QAbstractListModel>
#include <QVector>

// One header, query parameter, or variable: a name, a value, and whether it
// is included when the request is sent.
struct Pair {
    QString key;
    QString value;
    bool included = true;

    bool operator==(const Pair &other) const {
        return key == other.key && value == other.value && included == other.included;
    }
};

// The rows of a key/value editor. setPairs replaces them without counting as
// an edit, so loading a request does not rewrite the URL or schedule a save.
class PairModel : public QAbstractListModel {
    Q_OBJECT

public:
    enum Roles { KeyRole = Qt::UserRole + 1, ValueRole, IncludedRole };

    explicit PairModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    QVector<Pair> pairs() const { return m_pairs; }
    void setPairs(const QVector<Pair> &pairs);

    Q_INVOKABLE void add(const QString &key = {}, const QString &value = {});
    Q_INVOKABLE void remove(int row);
    Q_INVOKABLE void setKey(int row, const QString &key);
    Q_INVOKABLE void setValue(int row, const QString &value);
    Q_INVOKABLE void setIncluded(int row, bool included);

signals:
    void edited();
    void added(int row);

private:
    QVector<Pair> m_pairs;
};
