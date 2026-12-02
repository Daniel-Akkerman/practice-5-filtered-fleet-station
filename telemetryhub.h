#pragma once
#include <QPointer>
#include <QTcpServer>
#include <QUdpSocket>
#include <QWebSocketServer>
#include <QWebSocket>

class TelemetryHub : public QObject {
    Q_OBJECT
public:
    TelemetryHub();
    bool start(quint16 webPort = 8095, quint16 socketPort = 8096, quint16 udpPort = 14560);
    quint16 socketPort() const { return websocket_.serverPort(); }
    quint16 webPort() const { return http_.serverPort(); }
    QString error() const { return error_; }
    void publish(int system, double latitude, double longitude, double altitude, double raw, double roll);
private:
    void acceptHttp();
    void acceptWebSocket();
    QTcpServer http_;
    QWebSocketServer websocket_;
    QUdpSocket udp_;
    quint16 udpPort_ = 0;
    QList<QPointer<QWebSocket>> clients_;
    QString error_;
};
