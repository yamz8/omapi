#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSignalSpy>
#include <QUrl>
#include <QtTest>

#include "checks.h"
#include "mock.h"
#include "runner.h"

namespace {

struct Fetched {
    bool finished = false;
    int status = 0;
    QByteArray body;
    QString contentType;
    QString error;
};

// A desktop proxy would send this GET off the machine, and the mock on
// 127.0.0.1 would never see it.
Fetched httpGet(const QString &url) {
    QNetworkAccessManager nam;
    nam.setProxy(QNetworkProxy::NoProxy);
    QNetworkReply *reply = nam.get(QNetworkRequest(QUrl(url)));
    QSignalSpy spy(reply, &QNetworkReply::finished);
    Fetched fetched;
    fetched.finished = spy.wait(5000);
    fetched.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    fetched.body = reply->readAll();
    fetched.contentType = reply->header(QNetworkRequest::ContentTypeHeader).toString();
    fetched.error = reply->errorString();
    return fetched;
}

} // namespace

class ModuleRunner : public QObject {
    Q_OBJECT

private slots:
    void statusCheckPassesAndFails() {
        const QVector<Check> checks{{QStringLiteral("status"), {}, QStringLiteral("200")}};
        const QVector<CheckResult> passed = runChecks(checks, 200, {}, {});
        QCOMPARE(passed.size(), 1);
        QVERIFY(passed.at(0).passed);

        const QVector<CheckResult> failed = runChecks(checks, 404, {}, {});
        QCOMPARE(failed.size(), 1);
        QVERIFY(!failed.at(0).passed);
        QCOMPARE(failed.at(0).message, QStringLiteral("status is 404, expected 200"));
    }

    void jsonCheckReadsNestedKey() {
        const QByteArray body = "{\"user\":{\"name\":\"Ada\",\"count\":2}}";
        const QVector<CheckResult> name = runChecks(
            {{QStringLiteral("json"), QStringLiteral("user.name"), QStringLiteral("Ada")}}, 200, {}, body);
        QCOMPARE(name.size(), 1);
        QVERIFY(name.at(0).passed);
        QCOMPARE(name.at(0).message, QStringLiteral("user.name is Ada"));

        // A number in the path steps into an array.
        const QByteArray list = "{\"users\":[{\"name\":\"Ada\"},{\"name\":\"Grace\"}]}";
        const QVector<CheckResult> second = runChecks(
            {{QStringLiteral("json"), QStringLiteral("users.1.name"), QStringLiteral("Grace")}}, 200, {}, list);
        QVERIFY2(second.at(0).passed, qPrintable(second.at(0).message));
        const QVector<CheckResult> past = runChecks(
            {{QStringLiteral("json"), QStringLiteral("users.2.name"), QStringLiteral("Grace")}}, 200, {}, list);
        QVERIFY(!past.at(0).passed);
        QCOMPARE(past.at(0).message, QStringLiteral("users.2 is missing"));

        // 2.0 is a whole number. Its text has no decimal, so the check says "2".
        const QVector<CheckResult> count =
            runChecks({{QStringLiteral("json"), QStringLiteral("count"), QStringLiteral("2")}}, 200, {},
                      "{\"count\":2.0}");
        QVERIFY(count.at(0).passed);

        const QVector<CheckResult> missing = runChecks(
            {{QStringLiteral("json"), QStringLiteral("user.email"), QStringLiteral("ada@example.com")}}, 200, {}, body);
        QVERIFY(!missing.at(0).passed);

        const QVector<CheckResult> invalid =
            runChecks({{QStringLiteral("json"), QStringLiteral("user.name"), QStringLiteral("Ada")}}, 200, {}, "{");
        QVERIFY(!invalid.at(0).passed);
        QCOMPARE(invalid.at(0).message, QStringLiteral("response is not JSON"));
    }

    void runCollectionCountsSuccessAndError() {
        Request broken;
        broken.name = QStringLiteral("Broken");
        broken.method = QStringLiteral("GET");
        broken.url = QStringLiteral("http://127.0.0.1/broken");

        Request healthy;
        healthy.name = QStringLiteral("Health");
        healthy.method = QStringLiteral("GET");
        healthy.url = QStringLiteral("http://127.0.0.1/health");

        const QVector<Check> checks{{QStringLiteral("status"), {}, QStringLiteral("200")}};
        int calls = 0;
        // The error is first on purpose: stopping at it would drop the success.
        const RunReport report = runCollection({broken, healthy}, checks, [&calls](const Request &request) {
            ++calls;
            RunExchange exchange;
            if (request.url.endsWith(QStringLiteral("/broken"))) {
                exchange.error = QStringLiteral("connection refused");
                return exchange;
            }
            exchange.status = 200;
            exchange.body = "{}";
            return exchange;
        });

        QCOMPARE(calls, 2);
        QCOMPARE(report.rows.size(), 2);
        QCOMPARE(report.passed, 1);
        QCOMPARE(report.failed, 1);
        QVERIFY(!report.rows.at(0).passed);
        QCOMPARE(report.rows.at(0).name, broken.name);
        QCOMPARE(report.rows.at(0).method, broken.method);
        QCOMPARE(report.rows.at(0).url, broken.url);
        QCOMPARE(report.rows.at(0).summary, QStringLiteral("connection refused"));
        QVERIFY(report.rows.at(1).passed);
        QCOMPARE(report.rows.at(1).name, healthy.name);
        QCOMPARE(report.rows.at(1).summary, QStringLiteral("OK"));
    }

    void runCollectionUsesFirstFailingCheck() {
        Request request;
        request.name = QStringLiteral("User");
        request.method = QStringLiteral("GET");
        request.url = QStringLiteral("http://127.0.0.1/user");
        const QVector<Check> checks{
            {QStringLiteral("status"), {}, QStringLiteral("200")},
            {QStringLiteral("json"), QStringLiteral("user.name"), QStringLiteral("Ada")},
        };
        const RunReport report = runCollection({request}, checks, [](const Request &) {
            RunExchange exchange;
            exchange.status = 200;
            exchange.body = "{\"user\":{\"name\":\"Grace\"}}";
            return exchange;
        });
        QCOMPARE(report.passed, 0);
        QCOMPARE(report.failed, 1);
        QVERIFY(!report.rows.at(0).passed);
        QCOMPARE(report.rows.at(0).summary, QStringLiteral("user.name is Grace, expected Ada"));
    }

    void headerCheckMatchesNameIgnoringCase() {
        const QList<QPair<QString, QString>> headers{
            {QStringLiteral("Content-Type"), QStringLiteral("application/json")}};
        const QVector<CheckResult> passed = runChecks(
            {{QStringLiteral("header"), QStringLiteral("content-type"), QStringLiteral("application/json")}}, 200,
            headers, {});
        QCOMPARE(passed.size(), 1);
        QVERIFY(passed.at(0).passed);

        const QVector<CheckResult> missing = runChecks(
            {{QStringLiteral("header"), QStringLiteral("X-Trace"), QStringLiteral("1")}}, 200, headers, {});
        QVERIFY(!missing.at(0).passed);
        QCOMPARE(missing.at(0).message, QStringLiteral("header X-Trace is missing"));
    }

    void mockServerReturnsExampleOrNotFound() {
        MockServer server;
        server.setExamples({{QStringLiteral("GET"), QStringLiteral("/health"), 200, "{\"ok\":true}",
                             QStringLiteral("application/json")}});
        QVERIFY(server.listen());
        QVERIFY(server.port() != 0);

        const QString root = QStringLiteral("http://127.0.0.1:%1").arg(server.port());
        const Fetched health = httpGet(root + QStringLiteral("/health"));
        QVERIFY2(health.finished, qPrintable(health.error));
        QCOMPARE(health.status, 200);
        QCOMPARE(health.body, QByteArray("{\"ok\":true}"));
        QCOMPARE(health.contentType, QStringLiteral("application/json"));

        const Fetched missing = httpGet(root + QStringLiteral("/missing"));
        QVERIFY2(missing.finished, qPrintable(missing.error));
        QCOMPARE(missing.status, 404);
        QCOMPARE(missing.body, QByteArray("not found"));
    }
};

QTEST_MAIN(ModuleRunner)
#include "module_runner.moc"
