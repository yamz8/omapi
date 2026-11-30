#pragma once

#include "backend.h"

// A request, or a folder of requests. A folder is not itself a request: the
// requests are its children. request is meaningful only when folder is false.
struct CollectionNode {
    QString id;
    QString name;
    bool folder = false;
    Request request;
    QVector<CollectionNode> children;
};

// Every request in the tree, depth-first. Folders are skipped. A nested
// request keeps the name it already has, rather than a path through its
// folders. An empty id is left empty: inventing one would make two calls
// disagree about a request the caller has not identified yet.
QVector<Request> flatten(const QVector<CollectionNode> &roots);

// The first node with this id, depth-first, or nullptr. The pointer addresses
// a node inside roots, so it lasts only until that vector is mutated.
CollectionNode *findById(QVector<CollectionNode> &roots, const QString &id);
