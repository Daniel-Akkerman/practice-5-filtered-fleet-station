#include "flightlogger.h"
#include <QSaveFile>
#include <QTextStream>

int FlightLogger::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : records_.size();
}

QVariant FlightLogger::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= records_.size() || role != Qt::DisplayRole)
        return {};
    const auto &r = records_.at(index.row());
    return QString("%1 · %2 · sysid %3 · %4").arg(r.time.toString("HH:mm:ss"), r.severity)
        .arg(r.system).arg(r.message);
}

void FlightLogger::append(int system, const QString &severity, const QString &message)
{
    if (records_.size() == 200) {
        beginRemoveRows({}, 199, 199);
        records_.removeLast();
        endRemoveRows();
    }
    beginInsertRows({}, 0, 0);
    records_.prepend({QDateTime::currentDateTime(), system, severity, message});
    endInsertRows();
}

bool FlightLogger::saveCsv(const QString &path, QString &error) const
{
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        error = file.errorString();
        return false;
    }
    auto quote = [](QString value) {
        return QString("\"%1\"").arg(value.replace('"', "\"\""));
    };
    QTextStream out(&file);
    out.setGenerateByteOrderMark(true);
    out << "время;серьёзность;sysid;сообщение\r\n";
    for (auto it = records_.crbegin(); it != records_.crend(); ++it)
        out << quote(it->time.toString(Qt::ISODateWithMs)) << ';' << quote(it->severity)
            << ';' << it->system << ';' << quote(it->message) << "\r\n";
    out.flush();
    if (out.status() != QTextStream::Ok || !file.commit()) {
        error = file.errorString();
        return false;
    }
    error.clear();
    return true;
}
