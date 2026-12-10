#pragma once

#include <QByteArray>

#include "backend.h"
#include "folders.h"

// A Postman collection read into the tree. error is set only when the bytes
// are not a JSON object; a collection that omits optional fields still imports.
struct PostmanImport {
    QVector<CollectionNode> items;
    QVector<Pair> variables;
    QString error;
};

// Postman Collection v2.1. info.name becomes the root folder, because the
// result has nowhere else to put the collection's name. Scripts, events, and
// protocolProfileBehavior are ignored: they are not part of a request we can send.
PostmanImport importPostman(const QByteArray &json);

// Collection v2.1. info.name is always Omapi; the tree is the item array.
// Checks are not written: Postman's tests are scripts, and these are not.
QByteArray exportPostman(const QVector<CollectionNode> &items, const QVector<Pair> &variables);
