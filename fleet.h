#pragma once
#include "telemetrymodel.h"
#include <QElapsedTimer>
#include <QObject>
#include <optional>

class AltitudeFilter {
public:
    double update(double sample, double alpha);
private:
    std::optional<double> estimate_;
};

class ComplementaryFilter {
public:
    double update(double gyroRate, double accelAngle, double dt);
private:
    std::optional<double> angle_;
};

class KalmanFilter1D {
public:
    double update(double measurement, double dt);
private:
    std::optional<double> estimate_;
    double velocity_ = 0, variance_ = 1;
};

struct FilterSample {
    double time, raw, exponential, kalman, truth, roll, accel;
};

struct FleetEntry {
    VehicleTelemetry telemetry;
    QVector<FilterSample> history;
    AltitudeFilter exponential;
    KalmanFilter1D kalman;
    ComplementaryFilter complementary;
};

class FleetRegistry : public QObject {
    Q_OBJECT
public:
    explicit FleetRegistry(TelemetryModel &model);
    const QMap<int, FleetEntry> &entries() const { return entries_; }
    void setAlpha(double alpha);
    void applySample(int key, double raw, double truth, double gyro, double accel);
signals:
    void changed();
    void vehicleUpdated(int system, double latitude, double longitude, double altitude, double raw, double roll);
    void event(int system, const QString &severity, const QString &message);
private:
    void synchronize();
    TelemetryModel &model_;
    QMap<int, FleetEntry> entries_;
    QElapsedTimer clock_;
    double alpha_ = 0.2;
};
