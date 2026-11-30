#pragma once

#include <QByteArray>
#include <QList>
#include <QNetworkRequest>
#include <QPair>
#include <QString>
#include <QVector>

// One response in a chain: the status it returned and the URL that returned it.
struct Hop {
    int status = 0;
    QString url;
};

// The hops we saw, and the response we stopped on. error is set when the
// network fails or the hop limit cuts the chain short.
struct RedirectResult {
    QVector<Hop> hops;
    int status = 0;
    QByteArray body;
    QString error;
    QList<QPair<QByteArray, QByteArray>> headers;
};

// Follow redirects one hop at a time. ManualRedirectPolicy is what makes each
// hop visible; a local event loop runs only inside this function because tests
// call it directly and have no other loop waiting. The body is capped at 1 MB.
RedirectResult followRedirects(const QNetworkRequest &request, const QByteArray &method, const QByteArray &body,
                               int maxHops = 8);
