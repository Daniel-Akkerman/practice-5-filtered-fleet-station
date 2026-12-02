#include "telemetryhub.h"
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTcpSocket>
#include <QTimer>
#include <QWebSocketCorsAuthenticator>
#include <algorithm>

TelemetryHub::TelemetryHub() : websocket_("Filtered fleet", QWebSocketServer::NonSecureMode)
{
    connect(&http_, &QTcpServer::newConnection, this, &TelemetryHub::acceptHttp);
    connect(&websocket_, &QWebSocketServer::newConnection, this, &TelemetryHub::acceptWebSocket);
    connect(&websocket_, &QWebSocketServer::originAuthenticationRequired, this,
        [this](QWebSocketCorsAuthenticator *request) {
            request->setAllowed(request->origin().isEmpty() ||
                request->origin() == QString("http://127.0.0.1:%1").arg(webPort()));
        });
}

bool TelemetryHub::start(quint16 webPort, quint16 socketPort, quint16 udpPort)
{
    if (http_.isListening())
        return true;
    if (!http_.listen(QHostAddress::LocalHost, webPort)) {
        error_ = http_.errorString();
        return false;
    }
    if (!websocket_.listen(QHostAddress::LocalHost, socketPort)) {
        error_ = websocket_.errorString();
        http_.close();
        return false;
    }
    udpPort_ = udpPort;
    error_.clear();
    return true;
}

void TelemetryHub::acceptWebSocket()
{
    while (auto *client = websocket_.nextPendingConnection()) {
        client->setParent(this);
        connect(client, &QWebSocket::disconnected, client, &QObject::deleteLater);
        clients_.erase(std::remove_if(clients_.begin(), clients_.end(), [](const auto &socket) {
            return socket.isNull() || socket->state() != QAbstractSocket::ConnectedState;
        }), clients_.end());
        if (clients_.size() >= 16) {
            client->close();
            client->deleteLater();
        } else {
            client->setMaxAllowedIncomingMessageSize(4096);
            clients_.append(client);
        }
    }
}

void TelemetryHub::acceptHttp()
{
    while (auto *client = http_.nextPendingConnection()) {
        connect(client, &QTcpSocket::disconnected, client, &QObject::deleteLater);
        QTimer::singleShot(3000, client, &QTcpSocket::disconnectFromHost);
        connect(client, &QTcpSocket::readyRead, this, [this, client] {
            auto bytes = client->peek(8193);
            if (bytes.size() > 8192) {
                client->disconnectFromHost();
                return;
            }
            if (!bytes.contains("\r\n\r\n"))
                return;
            client->readAll();
            QByteArray response = "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
            if (bytes.startsWith("GET / HTTP/1.")) {
                QFile page(":/dashboard.html");
                if (page.open(QIODevice::ReadOnly)) {
                    const QByteArray body = page.readAll().replace("__WS_PORT__", QByteArray::number(socketPort()));
                    response = "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\n"
                        "Connection: close\r\nCache-Control: no-store\r\nContent-Length: "
                        + QByteArray::number(body.size()) + "\r\n\r\n" + body;
                }
            }
            client->write(response);
            client->disconnectFromHost();
        });
    }
}

void TelemetryHub::publish(int system, double latitude, double longitude, double altitude, double raw, double roll)
{
    const auto json = QJsonDocument(QJsonObject{{"sysid", system}, {"lat", latitude}, {"lon", longitude},
        {"alt", altitude}, {"raw", raw}, {"roll", roll}}).toJson(QJsonDocument::Compact);
    for (const auto &client : clients_) {
        if (client && client->state() == QAbstractSocket::ConnectedState) {
            if (client->bytesToWrite() > 64 * 1024)
                client->close();
            else
                client->sendTextMessage(QString::fromUtf8(json));
        }
    }
    if (udpPort_)
        udp_.writeDatagram(json, QHostAddress::LocalHost, udpPort_);
}
