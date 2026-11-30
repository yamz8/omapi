#include "mock.h"

#include <QHostAddress>
#include <QTcpSocket>
#include <QUrl>

namespace {

QByteArray reasonPhrase(int status) {
    switch (status) {
    case 200: return "OK";
    case 201: return "Created";
    case 204: return "No Content";
    case 400: return "Bad Request";
    case 404: return "Not Found";
    case 500: return "Internal Server Error";
    default: return "Response";
    }
}

// One response, then close. A keep-alive loop is unnecessary: the next request
// opens its own connection, and closing means the client does not wait for a
// body that will never grow.
void writeResponse(QTcpSocket *socket, int status, const QByteArray &body, const QString &contentType) {
    QByteArray response;
    response += "HTTP/1.1 ";
    response += QByteArray::number(status);
    response += ' ';
    response += reasonPhrase(status);
    response += "\r\n";
    if (!contentType.isEmpty()) {
        response += "Content-Type: ";
        response += contentType.toUtf8();
        response += "\r\n";
    }
    response += "Content-Length: ";
    response += QByteArray::number(body.size());
    response += "\r\nConnection: close\r\n\r\n";
    response += body;
    socket->write(response);
    socket->disconnectFromHost();
}

int contentLength(const QByteArray &header) {
    for (const QByteArray &line : header.split('\n')) {
        const QByteArray trimmed = line.trimmed();
        if (!trimmed.toLower().startsWith("content-length:"))
            continue;
        const int length = trimmed.mid(trimmed.indexOf(':') + 1).trimmed().toInt();
        return length < 0 ? 0 : length;
    }
    return 0;
}

} // namespace

MockServer::MockServer(QObject *parent) : QObject(parent) {
    connect(&m_server, &QTcpServer::newConnection, this, [this] { acceptPending(); });
}

void MockServer::setExamples(const QVector<Example> &examples) {
    m_examples = examples;
}

bool MockServer::listen() {
    if (m_server.isListening())
        return true;
    // LocalHost is 127.0.0.1, not the wildcard, so nothing off this machine can
    // connect. Port 0 lets the kernel pick a free port.
    return m_server.listen(QHostAddress::LocalHost, 0);
}

quint16 MockServer::port() const {
    return m_server.serverPort();
}

void MockServer::close() {
    m_server.close();
}

QString MockServer::errorString() const {
    return m_server.errorString();
}

void MockServer::acceptPending() {
    while (QTcpSocket *socket = m_server.nextPendingConnection()) {
        connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
        connect(socket, &QTcpSocket::readyRead, this, [this, socket] { readRequest(socket); });
        // readyRead is not emitted for bytes that arrived before the connection
        // above, and a fast client can already have written the request.
        if (socket->bytesAvailable() > 0)
            readRequest(socket);
    }
}

void MockServer::readRequest(QTcpSocket *socket) {
    if (socket->property("done").toBool()) {
        socket->readAll();
        return;
    }

    QByteArray buffer = socket->property("buffer").toByteArray();
    buffer.append(socket->readAll());
    const qsizetype headerEnd = buffer.indexOf("\r\n\r\n");
    if (headerEnd < 0) {
        socket->setProperty("buffer", buffer);
        return;
    }
    const int length = contentLength(buffer.left(headerEnd));
    if (buffer.size() < headerEnd + 4 + length) {
        socket->setProperty("buffer", buffer);
        return;
    }
    socket->setProperty("done", true);
    socket->setProperty("buffer", {});

    const QByteArray requestLine = buffer.left(headerEnd).split('\n').value(0).trimmed();
    const QList<QByteArray> parts = requestLine.split(' ');
    if (parts.size() < 2) {
        writeResponse(socket, 400, "bad request", QStringLiteral("text/plain"));
        return;
    }

    const QString method = QString::fromLatin1(parts.at(0));
    // An example names a path. The query string is not part of that name, so
    // GET /health?x=1 still matches an example for /health.
    const QString path = QUrl::fromEncoded(parts.at(1)).path();
    for (const Example &example : m_examples) {
        if (example.method.compare(method, Qt::CaseInsensitive) == 0 && example.path == path) {
            writeResponse(socket, example.status, example.body, example.contentType);
            return;
        }
    }
    // A miss is not an empty 200. The short text makes a wrong path obvious
    // when a test compares the body.
    writeResponse(socket, 404, "not found", QStringLiteral("text/plain"));
}
