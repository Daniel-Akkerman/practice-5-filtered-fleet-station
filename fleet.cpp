#include "fleet.h"
#include <algorithm>
#include <cmath>

double AltitudeFilter::update(double sample, double alpha)
{
    estimate_ = estimate_ ? *estimate_ + alpha * (sample - *estimate_) : sample;
    return *estimate_;
}

double ComplementaryFilter::update(double gyroRate, double accelAngle, double dt)
{
    angle_ = angle_ ? 0.98 * (*angle_ + gyroRate * dt) + 0.02 * accelAngle : accelAngle;
    return *angle_;
}

double KalmanFilter1D::update(double measurement, double dt)
{
    if (!estimate_) {
        estimate_ = measurement;
        return measurement;
    }
    const double prediction = *estimate_ + velocity_ * dt;
    variance_ += 0.04 * (dt / 0.1);
    const double gain = variance_ / (variance_ + 1.0 / 3.0);
    const double residual = measurement - prediction;
    estimate_ = prediction + gain * residual;
    variance_ *= 1 - gain;
    velocity_ = std::clamp(0.9 * velocity_ + 0.10 * gain * residual / dt, -25.0, 25.0);
    return *estimate_;
}

FleetRegistry::FleetRegistry(TelemetryModel &model) : model_(model)
{
    clock_.start();
    connect(&model_, &TelemetryModel::changed, this, &FleetRegistry::synchronize);
}

void FleetRegistry::setAlpha(double alpha)
{
    if (std::isfinite(alpha))
        alpha_ = std::clamp(alpha, 0.05, 1.0);
}

void FleetRegistry::synchronize()
{
    const auto &vehicles = model_.vehicles();
    if (vehicles.isEmpty())
        entries_.clear();
    for (auto it = vehicles.cbegin(); it != vehicles.cend(); ++it) {
        auto &entry = entries_[it->system];
        const auto previous = entry.telemetry;
        entry.telemetry = it.value();
        if (!previous.online && it->online)
            emit event(it->system, "info", "Борт на связи");
        if (previous.online && !it->online)
            emit event(it->system, "critical", "Нет HEARTBEAT более 3 с");
        if (it->mode != previous.mode)
            emit event(it->system, "info", "Режим: " + it->mode);
        if (it->lost > previous.lost)
            emit event(it->system, "warning", QString("Пропущено кадров: %1").arg(it->lost - previous.lost));
    }
    emit changed();
}

void FleetRegistry::applySample(int key, double raw, double truth, double gyro, double accel)
{
    const auto vehicle = model_.vehicles().value(key);
    if (!vehicle.online || !std::isfinite(raw) || !std::isfinite(truth) ||
        !std::isfinite(gyro) || !std::isfinite(accel))
        return;

    auto &entry = entries_[vehicle.system];
    const double time = clock_.elapsed() / 1000.0;
    const double elapsed = entry.history.isEmpty() ? 0.1 : time - entry.history.last().time;
    if (elapsed > 3.0) {
        entry.exponential = {};
        entry.kalman = {};
        entry.complementary = {};
    }

    const double dt = std::clamp(elapsed, 0.02, 0.5);
    const double filtered = entry.exponential.update(raw, alpha_);
    const double kalman = entry.kalman.update(raw, dt);
    const double roll = entry.complementary.update(gyro, accel, dt);
    entry.history.append({time, raw, filtered, kalman, truth, roll, accel});
    if (entry.history.size() > 300)
        entry.history.removeFirst();
    emit vehicleUpdated(vehicle.system, vehicle.latitude, vehicle.longitude, filtered, raw, roll);
    emit changed();
}
