#include "folders.h"

namespace {

void collect(const QVector<CollectionNode> &nodes, QVector<Request> &out) {
    for (const CollectionNode &node : nodes) {
        if (!node.folder)
            out.append(node.request);
        if (!node.children.isEmpty())
            collect(node.children, out);
    }
}

} // namespace

QVector<Request> flatten(const QVector<CollectionNode> &roots) {
    QVector<Request> requests;
    collect(roots, requests);
    return requests;
}

CollectionNode *findById(QVector<CollectionNode> &roots, const QString &id) {
    for (int i = 0; i < roots.size(); ++i) {
        // The node itself comes before its children, so a parent and a child
        // that share an id resolve to the parent.
        if (roots[i].id == id)
            return &roots[i];
        if (CollectionNode *found = findById(roots[i].children, id))
            return found;
    }
    return nullptr;
}
