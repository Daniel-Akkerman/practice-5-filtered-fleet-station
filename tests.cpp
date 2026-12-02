#include "fleet.h"
#include "flightlogger.h"
#include "mainwindow.h"
#include "mapprovider.h"
#include "mavlinkmanager.h"
#include "telemetryhub.h"
#include "uavsimulator.h"
#include <QChartView>
#include <QBuffer>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPushButton>
#include <QRandomGenerator>
#include <QTcpSocket>
#include <QSet>
#include <QTemporaryDir>
#include <QtTest>
#include <cmath>

class StationTests : public QObject {
    Q_OBJECT
private slots:
    void filters();
    void fleetAndPublishing();
    void maps();
    void window();
};

void StationTests::filters()
{
    AltitudeFilter exponential;
    KalmanFilter1D kalman;
    ComplementaryFilter complementary;
    double rawError = 0, expError = 0, kalmanError = 0, integrated = 0, roll = 0;
    QRandomGenerator noise(123456);
    for (int i = 0; i < 300; ++i) {
        const double offset = 2 * noise.generateDouble() - 1;
        const double raw = 20 + offset;
        const double exp = exponential.update(raw, 0.2);
        const double k = kalman.update(raw, 0.1);
        const double gyro = i * 0.001;
        integrated += gyro * 0.1;
        roll = complementary.update(gyro, offset, 0.1);
        if (i > 30) {
            rawError += offset * offset;
            expError += std::pow(exp - 20, 2);
            kalmanError += std::pow(k - 20, 2);
        }
    }
    QVERIFY(expError < rawError);
    QVERIFY(kalmanError < rawError);
    QVERIFY(std::abs(roll) < std::abs(integrated));
    AltitudeFilter step;
    step.update(0, 0.2);
    double value = 0;
    for (int i = 0; i < 5; ++i)
        value = step.update(1, 0.2);
    QVERIFY(value > 0.63);
    qInfo() << "seeded RMSE raw / exponential / Kalman:"
            << std::sqrt(rawError / 269) << std::sqrt(expError / 269) << std::sqrt(kalmanError / 269);
}

void StationTests::fleetAndPublishing()
{
    QUdpSocket udp;
    QVERIFY(udp.bind(QHostAddress::LocalHost, 0));
    TelemetryModel model;
    MavlinkManager network(model);
    FleetRegistry fleet(model);
    FlightLogger logger;
    TelemetryHub hub;
    QVERIFY2(hub.start(0, 0, udp.localPort()), qPrintable(hub.error()));
    connect(&network, &MavlinkManager::sensorSample, &fleet, &FleetRegistry::applySample);
    connect(&fleet, &FleetRegistry::vehicleUpdated, &hub, &TelemetryHub::publish);
    connect(&fleet, &FleetRegistry::event, &logger, &FlightLogger::append);
    QWebSocket subscription;
    QSet<int> socketIds, udpIds;
    connect(&subscription, &QWebSocket::textMessageReceived, this, [&socketIds](const QString &message) {
        socketIds.insert(QJsonDocument::fromJson(message.toUtf8()).object().value("sysid").toInt());
    });
    connect(&udp, &QUdpSocket::readyRead, this, [&] {
        while (udp.hasPendingDatagrams()) {
            QByteArray packet(udp.pendingDatagramSize(), '\0');
            udp.readDatagram(packet.data(), packet.size());
            udpIds.insert(QJsonDocument::fromJson(packet).object().value("sysid").toInt());
        }
    });
    subscription.open(QUrl(QString("ws://127.0.0.1:%1").arg(hub.socketPort())));
    QTRY_COMPARE(subscription.state(), QAbstractSocket::ConnectedState);
    QNetworkAccessManager http;
    auto *page = http.get(QNetworkRequest(QUrl(QString("http://127.0.0.1:%1/").arg(hub.webPort()))));
    QTRY_VERIFY(page->isFinished());
    QVERIFY(page->readAll().contains(QByteArray("ws://127.0.0.1:") + QByteArray::number(hub.socketPort())));

    UavSimulator first(1, 0), second(2, 0);
    QVERIFY(network.start(0));
    QVERIFY(first.start(network.localPort()));
    QVERIFY(second.start(network.localPort()));
    QTRY_COMPARE(socketIds, (QSet<int>{1, 2}));
    QTRY_COMPARE(udpIds, (QSet<int>{1, 2}));
    QTRY_VERIFY(!fleet.entries().value(1).history.isEmpty());
    first.skipPackets(2);
    QTRY_COMPARE(fleet.entries().value(1).telemetry.lost, quint64(2));
    QCOMPARE(fleet.entries().value(2).telemetry.lost, quint64(0));
    first.stop();
    QTRY_VERIFY_WITH_TIMEOUT(!fleet.entries().value(1).telemetry.online, 4100);
    QVERIFY(fleet.entries().value(2).telemetry.online);
    QCOMPARE(fleet.entries().size(), 2);

    QTemporaryDir directory;
    const auto path = directory.filePath("flight.csv");
    QString error;
    QVERIFY2(logger.saveCsv(path, error), qPrintable(error));
    QFile file(path);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const auto content = QString::fromUtf8(file.readAll());
    QVERIFY(content.contains("время;серьёзность;sysid;сообщение"));
    QVERIFY(content.contains("\"critical\";1;"));
}

void StationTests::maps()
{
    FleetMap map;
    OfflineTileProvider offline;
    map.setProvider(&offline);
    map.updateMarker(1, 55.752320, 37.615660, true);
    auto *marker = qgraphicsitem_cast<QGraphicsEllipseItem *>(map.scene()->items().value(1));
    for (auto *item : map.scene()->items())
        if (auto *candidate = qgraphicsitem_cast<QGraphicsEllipseItem *>(item))
            marker = candidate;
    QVERIFY(marker);
    const auto before = marker->pos();
    map.changeZoom(1);
    QVERIFY(QLineF(marker->pos(), before * 2).length() < 0.01);
    map.updateMarker(1, 55.752320, 37.615660, false);
    QCOMPARE(marker->brush().color(), QColor("#87949e"));

    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    int calls = 0;
    connect(&server, &QTcpServer::newConnection, this, [&] {
        auto *client = server.nextPendingConnection();
        connect(client, &QTcpSocket::readyRead, client, [client, &calls] {
            client->readAll();
            ++calls;
            QImage tile(256, 256, QImage::Format_RGB32);
            tile.fill(Qt::green);
            QByteArray body;
            QBuffer buffer(&body);
            buffer.open(QIODevice::WriteOnly);
            tile.save(&buffer, "PNG");
            client->write("HTTP/1.1 200 OK\r\nContent-Type: image/png\r\nConnection: close\r\nContent-Length: "
                + QByteArray::number(body.size()) + "\r\n\r\n" + body);
            client->disconnectFromHost();
        });
        connect(client, &QTcpSocket::disconnected, client, &QObject::deleteLater);
    });
    NetworkTileProvider network(QString("http://127.0.0.1:%1").arg(server.serverPort()));
    network.tile(15, 19810, 10277);
    QTRY_COMPARE(network.tile(15, 19810, 10277).pixelColor(20, 20), QColor(Qt::green));
    QCOMPARE(calls, 1);
    QCOMPARE(network.tile(15, 19810, 10277).pixelColor(20, 20), QColor(Qt::green));
    QCOMPARE(calls, 1);
}

void StationTests::window()
{
    MainWindow station;
    station.show();
    auto *filter = station.findChild<QComboBox *>("comboFilter");
    auto *chart = station.findChild<QChartView *>();
    QVERIFY(filter && chart);
    QCOMPARE(chart->chart()->series().size(), 3);
    filter->setCurrentIndex(1);
    QVERIFY(!chart->chart()->series().at(1)->isVisible());
    filter->setCurrentIndex(0);
    QVERIFY(chart->chart()->series().at(1)->isVisible());
    const auto screenshots = qEnvironmentVariable("STATION_SCREENSHOT_DIR");
    if (!screenshots.isEmpty()) {
        for (auto *button : station.findChildren<QPushButton *>())
            if (button->text().startsWith("Открыть UDP"))
                button->click();
        UavSimulator first(1, 14551), second(2, 14552);
        QVERIFY(first.start());
        QVERIFY(second.start());
        QTest::qWait(4200);
        QVERIFY(QDir().mkpath(screenshots));
        QVERIFY(station.grab().save(screenshots + "/05-fleet.png"));
    }
}

QTEST_MAIN(StationTests)
#include "tests.moc"
