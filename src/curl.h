#pragma once

#include <QString>

#include "backend.h"

// A curl command line turned into a request. error is set when the text is
// not a curl command, and request is then empty: a partial parse would look
// like a request the person did not write.
struct CurlImport {
    Request request;
    QString error;
};

// Parse one curl command. Quotes are kept so a JSON body stays one argument,
// and the command is never executed: pasting must not run a shell.
CurlImport importCurl(const QString &command);

// One line that can be pasted into a terminal. Disabled pairs are omitted so
// a header or query row the person turned off is not sent.
QString exportCurl(const Request &request);

// A requests snippet for the same request. It is only text: nothing is
// imported and nothing is sent.
QString exportPython(const Request &request);

// A fetch() snippet for the same request. It is only text, for the same
// reason as exportPython.
QString exportJavaScript(const Request &request);
