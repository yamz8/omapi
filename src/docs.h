#pragma once

#include "folders.h"

// Markdown a person can read. Each folder and each request is a heading, and
// a request section lists its method, URL, headers, and body. No HTML.
QString collectionMarkdown(const QVector<CollectionNode> &items, const QVector<Pair> &variables);
