#include "runner.h"

RunReport runCollection(const QVector<Request> &requests, const QVector<Check> &checks, const SendFunction &send) {
    RunReport report;
    // A failure does not stop the run. The report is the whole collection, so
    // a later request still counts after an earlier one could not be sent.
    for (const Request &request : requests) {
        RunRow row;
        row.name = request.name;
        row.method = request.method;
        row.url = request.url;

        const RunExchange exchange = send(request);
        if (!exchange.error.isEmpty()) {
            // There is no response, so the checks would be guessing.
            row.summary = exchange.error;
        } else {
            row.passed = true;
            row.summary = QStringLiteral("OK");
            for (const CheckResult &result : runChecks(checks, exchange.status, exchange.headers, exchange.body)) {
                if (!result.passed) {
                    row.passed = false;
                    row.summary = result.message;
                    break;
                }
            }
        }

        if (row.passed)
            ++report.passed;
        else
            ++report.failed;
        report.rows.append(row);
    }
    return report;
}
