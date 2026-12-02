#pragma once
#include "fleet.h"
#include "flightlogger.h"
#include "mapprovider.h"
#include "mavlinkmanager.h"
#include "telemetryhub.h"
#include <QMainWindow>

class QLabel;
class QTableWidget;
class QComboBox;
class QPushButton;
class QLineSeries;
class QValueAxis;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    MainWindow();
private:
    void refresh();
    void exportCsv();
    TelemetryModel model_;
    MavlinkManager network_{model_};
    FleetRegistry fleet_{model_};
    FlightLogger logger_;
    TelemetryHub hub_;
    OfflineTileProvider offline_;
    NetworkTileProvider online_;
    FleetMap *map_;
    QTableWidget *table_;
    QComboBox *filter_;
    QLabel *link_, *metrics_, *zoom_, *mapStatus_;
    QPushButton *takeoff_, *land_;
    QLineSeries *raw_, *exponential_, *kalman_;
    QValueAxis *time_, *height_;
};
