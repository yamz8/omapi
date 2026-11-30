#include "redirects.h"

#include <QEventLoop>
#include <QHttpHeaders>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QTimer>
#include <QUrl>
#include <QVariant>

#include <utility>

namespace {

// One megabyte is enough to show a response and small enough that a runaway
// body cannot fill memory while this function waits.
constexpr qsizetype kMaxBody = 1024 * 1024;

// A server that never answers would block the caller, and this function has
// no other owner that can cancel it.
constexpr int kTimeoutMs = 10000;

bool isRedirect(int status) {
    return status == 301 || status == 302 || status == 303 || status == 307 || status == 308;
}

// 301, 302, and 303 are answered as GET by browsers and by Qt. 307 and 308
// keep the method and the body. HEAD stays HEAD so a header probe is not
// turned into a download.
bool switchesToGet(int status, const QByteArray &method) {
    if (method.compare("HEAD", Qt::CaseInsensitive) == 0)
        return false;
    if (method.compare("GET", Qt::CaseInsensitive) == 0)
        return false;
    return status == 301 || status == 302 || status == 303;
}

QNetworkRequest prepared(QNetworkRequest request) {
    // The manager policy can be overridden per request. Set both so a request
    // that already asked to follow still stops here, where the hop is recorded.
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QVariant::fromValue(QNetworkRequest::ManualRedirectPolicy));
    request.setAttribute(QNetworkRequest::AutoDeleteReplyOnFinishAttribute, false);
    return request;
}

QUrl locationOf(const QNetworkReply *reply) {
    QUrl target = reply->attribute(QNetworkRequest::RedirectionTargetAttribute).toUrl();
    if (!target.isValid() || target.isEmpty()) {
        const QByteArray location = reply->rawHeader(QByteArrayLiteral("Location")).trimmed();
        if (location.isEmpty())
            return {};
        target = QUrl::fromEncoded(location, QUrl::TolerantMode);
    }
    if (target.isRelative())
        target = reply->url().resolved(target);
    return target;
}

void dropBodyHeaders(QNetworkRequest *request) {
    // A GET must not still claim the POST body it no longer carries.
    QHttpHeaders headers = request->headers();
    headers.removeAll(QHttpHeaders::WellKnownHeader::ContentType);
    headers.removeAll(QAnyStringView("Content-Length"));
    request->setHeaders(std::move(headers));
}

struct Waited {
    int status = 0;
    bool haveStatus = false;
    bool timedOut = false;
    bool capped = false;
    QByteArray body;
    QString url;
    QList<QPair<QByteArray, QByteArray>> headers;
    QString networkError;
};

Waited waitFor(QNetworkReply *reply) {
    Waited waited;
    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);

    auto noteStatus = [&] {
        const QVariant value = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
        if (!value.isValid())
            return;
        waited.status = value.toInt();
        waited.haveStatus = true;
    };
    auto takeBody = [&] {
        if (waited.body.size() >= kMaxBody)
            return;
        waited.body.append(reply->read(qint64(kMaxBody - waited.body.size())));
        if (waited.body.size() >= kMaxBody) {
            waited.body.truncate(kMaxBody);
            waited.capped = true;
            reply->abort();
        }
    };

    QObject::connect(reply, &QNetworkReply::metaDataChanged, &loop, noteStatus);
    QObject::connect(reply, &QNetworkReply::readyRead, &loop, takeBody);
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    QObject::connect(&timer, &QTimer::timeout, &loop, [&] {
        waited.timedOut = true;
        loop.quit();
    });
    timer.start(kTimeoutMs);
    // The reply can finish before the loop starts when the error is immediate.
    if (!reply->isFinished())
        loop.exec();
    timer.stop();

    if (waited.timedOut && !reply->isFinished()) {
        reply->abort();
        waited.networkError = QStringLiteral("Timed out waiting for a response");
        return waited;
    }

    noteStatus();
    if (!waited.capped)
        takeBody();
    waited.url = reply->url().toString(QUrl::FullyEncoded);
    waited.headers = reply->rawHeaderPairs();
    if (!waited.haveStatus)
        waited.networkError = reply->errorString().isEmpty() ? QStringLiteral("Network error") : reply->errorString();
    return waited;
}

} // namespace

RedirectResult followRedirects(const QNetworkRequest &request, const QByteArray &method, const QByteArray &body,
                               int maxHops) {
    RedirectResult result;
    if (maxHops < 1) {
        result.error = QStringLiteral("Redirect limit is zero");
        return result;
    }

    QNetworkAccessManager nam;
    nam.setRedirectPolicy(QNetworkRequest::ManualRedirectPolicy);

    QNetworkRequest current = prepared(request);
    QByteArray verb = method.isEmpty() ? QByteArrayLiteral("GET") : method;
    QByteArray payload = body;

    for (int made = 0; made < maxHops; ++made) {
        QNetworkReply *reply = nam.sendCustomRequest(current, verb, payload);
        if (!reply) {
            result.error = QStringLiteral("Could not start the request");
            return result;
        }
        const Waited waited = waitFor(reply);
        const QUrl target = locationOf(reply);
        reply->disconnect();
        delete reply;

        const QString hopUrl = waited.url.isEmpty() ? current.url().toString(QUrl::FullyEncoded) : waited.url;
        result.hops.append(Hop{waited.haveStatus ? waited.status : 0, hopUrl});
        result.status = waited.haveStatus ? waited.status : 0;
        result.headers = waited.headers;
        result.body = waited.body;

        if (!waited.networkError.isEmpty()) {
            result.error = waited.networkError;
            return result;
        }

        // A 3xx without a Location has nowhere to go, so it is the response.
        if (!isRedirect(result.status) || !target.isValid() || target.isEmpty())
            return result;

        if (made + 1 >= maxHops) {
            result.error = QStringLiteral("Stopped after the redirect limit");
            return result;
        }

        // This function performs the next request itself, so a Location outside
        // http and https must not be fetched.
        if (target.scheme() != QLatin1String("http") && target.scheme() != QLatin1String("https")) {
            result.error = QStringLiteral("Refusing a redirect outside http and https");
            return result;
        }

        if (switchesToGet(result.status, verb)) {
            verb = QByteArrayLiteral("GET");
            payload.clear();
            dropBodyHeaders(&current);
        }
        current.setUrl(target);
        current = prepared(current);
    }

    result.error = QStringLiteral("Stopped after the redirect limit");
    return result;
}
