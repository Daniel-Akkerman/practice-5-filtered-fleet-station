#pragma once
#include <QGraphicsView>
#include <QHash>
#include <QImage>
#include <QNetworkAccessManager>
#include <QSet>

class MapProvider : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    virtual QImage tile(int zoom, int x, int y) = 0;
    virtual QString name() const = 0;
signals:
    void tilesChanged();
    void problem(const QString &message);
};

class OfflineTileProvider : public MapProvider {
public:
    QImage tile(int zoom, int x, int y) override;
    QString name() const override { return "Офлайн-сетка"; }
};

class NetworkTileProvider : public MapProvider {
public:
    explicit NetworkTileProvider(QString baseUrl = "https://tile.openstreetmap.org");
    QImage tile(int zoom, int x, int y) override;
    QString name() const override { return "OpenStreetMap"; }
private:
    QNetworkAccessManager network_;
    QHash<QString, QImage> tiles_;
    QSet<QString> pending_, failed_;
    OfflineTileProvider fallback_;
    QString baseUrl_;
};

class FleetMap : public QGraphicsView {
    Q_OBJECT
public:
    explicit FleetMap(QWidget *parent = nullptr);
    void setProvider(MapProvider *provider);
    void changeZoom(int step);
    void updateMarker(int system, double latitude, double longitude, bool online);
    void clearMarkers();
    int zoom() const { return zoom_; }
private:
    struct Marker {
        QGraphicsEllipseItem *item;
        double latitude, longitude;
    };
    void redraw();
    QPointF point(double latitude, double longitude) const;
    QGraphicsScene *scene_;
    QGraphicsPixmapItem *background_;
    QHash<int, Marker> markers_;
    MapProvider *provider_ = nullptr;
    int zoom_ = 15;
};
