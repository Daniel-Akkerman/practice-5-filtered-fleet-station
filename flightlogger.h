#pragma once
#include <QAbstractListModel>
#include <QDateTime>
#include <QVector>

class FlightLogger : public QAbstractListModel {
    Q_OBJECT
public:
    using QAbstractListModel::QAbstractListModel;
    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    void append(int system, const QString &severity, const QString &message);
    bool saveCsv(const QString &path, QString &error) const;
private:
    struct Record { QDateTime time; int system; QString severity, message; };
    QVector<Record> records_;
};
