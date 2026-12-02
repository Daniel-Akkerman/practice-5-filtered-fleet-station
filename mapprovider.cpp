#include "mapprovider.h"
#include <QGraphicsEllipseItem>
#include <QNetworkDiskCache>
#include <QNetworkReply>
#include <QPainter>
#include <QStandardPaths>
#include <QtMath>
#include <algorithm>
#include <cmath>

QImage OfflineTileProvider::tile(int zoom, int x, int y)
{
    QImage image(256, 256, QImage::Format_RGB32);
    image.fill(QColor("#eef4f7"));
    QPainter painter(&image);
    painter.setPen(QColor("#d0dce5"));
    for (int i = 0; i < 256; i += 32) {
        painter.drawLine(i, 0, i, 255);
        painter.drawLine(0, i, 255, i);
    }
    painter.setPen(QColor("#496478"));
    painter.drawRect(0, 0, 255, 255);
    painter.drawText(10, 22, QString("%1 / %2 / %3").arg(zoom).arg(x).arg(y));
    return image;
}

NetworkTileProvider::NetworkTileProvider(QString baseUrl) : baseUrl_(std::move(baseUrl))
{
    auto *cache = new QNetworkDiskCache(&network_);
    cache->setCacheDirectory(QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/tiles");
    cache->setMaximumCacheSize(50 * 1024 * 1024);
    network_.setCache(cache);
}

QImage NetworkTileProvider::tile(int zoom, int x, int y)
{
    const QString key = QString("%1/%2/%3").arg(zoom).arg(x).arg(y);
    auto cached = tiles_.constFind(key);
    if (cached != tiles_.cend())
        return cached.value();
    if (!pending_.contains(key) && !failed_.contains(key) && pending_.size() < 12) {
        pending_.insert(key);
        QNetworkRequest request(QUrl(baseUrl_ + '/' + key + ".png"));
        request.setRawHeader("User-Agent", "Practical05FilteredFleetStation/1.0 (Qt education demo)");
        request.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::PreferCache);
        request.setTransferTimeout(5000);
        auto *reply = network_.get(request);
        connect(reply, &QNetworkReply::finished, this, [this, reply, key] {
            pending_.remove(key);
            QImage tile;
            if (reply->error() == QNetworkReply::NoError)
                tile.loadFromData(reply->readAll(), "PNG");
            if (tile.isNull()) {
                failed_.insert(key);
                emit problem("Тайл недоступен. Показана офлайн-сетка.");
            } else {
                if (tiles_.size() >= 96)
                    tiles_.erase(tiles_.begin());
                tiles_.insert(key, tile);
            }
            reply->deleteLater();
            emit tilesChanged();
        });
    }
    return fallback_.tile(zoom, x, y);
}

FleetMap::FleetMap(QWidget *parent) : QGraphicsView(parent), scene_(new QGraphicsScene(this))
{
    setScene(scene_);
    setRenderHint(QPainter::Antialiasing);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setSceneRect(-200, -135, 400, 270);
    background_ = scene_->addPixmap({});
    background_->setZValue(-1);
}

QPointF FleetMap::point(double latitude, double longitude) const
{
    const double n = 256.0 * (1 << zoom_);
    const double angle = qDegreesToRadians(std::clamp(latitude, -85.05112878, 85.05112878));
    return {n * (longitude + 180.0) / 360.0,
            n * (1 - std::asinh(std::tan(angle)) / 3.141592653589793) / 2};
}

void FleetMap::setProvider(MapProvider *provider)
{
    if (provider_)
        disconnect(provider_, &MapProvider::tilesChanged, this, &FleetMap::redraw);
    provider_ = provider;
    connect(provider_, &MapProvider::tilesChanged, this, &FleetMap::redraw);
    redraw();
}

void FleetMap::changeZoom(int step)
{
    const int next = std::clamp(zoom_ + step, 11, 19);
    if (next != zoom_) {
        zoom_ = next;
        redraw();
    }
}

void FleetMap::redraw()
{
    const auto center = point(55.752220, 37.615560);
    const auto bounds = sceneRect().translated(center);
    QPixmap background(400, 270);
    background.fill(Qt::white);
    QPainter painter(&background);
    for (int y = int(bounds.top()) / 256; y <= int(bounds.bottom()) / 256; ++y)
        for (int x = int(bounds.left()) / 256; x <= int(bounds.right()) / 256; ++x)
            painter.drawImage(QPointF(x * 256, y * 256) - bounds.topLeft(), provider_->tile(zoom_, x, y));
    painter.end();
    background_->setPixmap(background);
    background_->setPos(sceneRect().topLeft());
    for (const auto &marker : markers_)
        marker.item->setPos(point(marker.latitude, marker.longitude) - center);
}

void FleetMap::updateMarker(int system, double latitude, double longitude, bool online)
{
    if (!markers_.contains(system)) {
        auto *item = scene_->addEllipse(-5, -5, 10, 10, QPen(Qt::white));
        auto *label = new QGraphicsSimpleTextItem(QString::number(system), item);
        label->setPos(7, -11);
        markers_.insert(system, {item, latitude, longitude});
    }
    auto &marker = markers_[system];
    marker.latitude = latitude;
    marker.longitude = longitude;
    marker.item->setBrush(QColor(online ? (system % 2 ? "#1769ad" : "#13826b") : "#87949e"));
    marker.item->setPos(point(latitude, longitude) - point(55.752220, 37.615560));
}

void FleetMap::clearMarkers()
{
    for (const auto &marker : markers_)
        delete marker.item;
    markers_.clear();
}
