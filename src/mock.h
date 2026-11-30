#pragma once

#include <QByteArray>
#include <QObject>
#include <QString>
#include <QTcpServer>
#include <QVector>

class QTcpSocket;

// One canned response. method and path are matched against the request line;
// status, body, and contentType are what the client receives.
struct Example {
    QString method;
    QString path;
    int status = 200;
    QByteArray body;
    QString contentType;
};

// A loopback HTTP server for tests. It listens on 127.0.0.1 and a free port,
// and answers only from its example list, so a check never leaves the machine.
class MockServer : public QObject {
public:
    explicit MockServer(QObject *parent = nullptr);

    // Replaces the one example list. Read when a request arrives, so it may be
    // set before listen or changed afterwards.
    void setExamples(const QVector<Example> &examples);
    bool listen();
    void close();
    QString errorString() const;
    quint16 port() const;

private:
    void acceptPending();
    void readRequest(QTcpSocket *socket);

    QTcpServer m_server;
    QVector<Example> m_examples;
};
