#include "pairmodel.h"

PairModel::PairModel(QObject *parent) : QAbstractListModel(parent) {}

int PairModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : m_pairs.size();
}

QVariant PairModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_pairs.size())
        return {};
    const Pair &pair = m_pairs.at(index.row());
    switch (role) {
    case KeyRole:
        return pair.key;
    case ValueRole:
        return pair.value;
    case IncludedRole:
        return pair.included;
    default:
        return {};
    }
}

QHash<int, QByteArray> PairModel::roleNames() const {
    return {{KeyRole, "key"}, {ValueRole, "value"}, {IncludedRole, "included"}};
}

void PairModel::setPairs(const QVector<Pair> &pairs) {
    if (pairs == m_pairs)
        return;
    beginResetModel();
    m_pairs = pairs;
    endResetModel();
}

void PairModel::add(const QString &key, const QString &value) {
    const int row = m_pairs.size();
    beginInsertRows({}, row, row);
    m_pairs.append({key, value, true});
    endInsertRows();
    emit edited();
    emit added(row);
}

void PairModel::remove(int row) {
    if (row < 0 || row >= m_pairs.size())
        return;
    beginRemoveRows({}, row, row);
    m_pairs.removeAt(row);
    endRemoveRows();
    emit edited();
}

void PairModel::setKey(int row, const QString &key) {
    if (row < 0 || row >= m_pairs.size() || m_pairs.at(row).key == key)
        return;
    m_pairs[row].key = key;
    const QModelIndex idx = index(row);
    emit dataChanged(idx, idx, {KeyRole});
    emit edited();
}

void PairModel::setValue(int row, const QString &value) {
    if (row < 0 || row >= m_pairs.size() || m_pairs.at(row).value == value)
        return;
    m_pairs[row].value = value;
    const QModelIndex idx = index(row);
    emit dataChanged(idx, idx, {ValueRole});
    emit edited();
}

void PairModel::setIncluded(int row, bool included) {
    if (row < 0 || row >= m_pairs.size() || m_pairs.at(row).included == included)
        return;
    m_pairs[row].included = included;
    const QModelIndex idx = index(row);
    emit dataChanged(idx, idx, {IncludedRole});
    emit edited();
}
