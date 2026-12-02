#include "mainwindow.h"
#include "mavlinkmessageparser.h"
#include "ui_mainwindow.h"
#include <QChart>
#include <QChartView>
#include <QComboBox>
#include <QDesktopServices>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QHeaderView>
#include <QLabel>
#include <QLineSeries>
#include <QListView>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QValueAxis>
#include <algorithm>
#include <cmath>

MainWindow::MainWindow()
{
    Ui::StationWindow ui;
    ui.setupUi(this);
    setWindowTitle("Практика №5 · Фильтрация и мониторинг парка");
    auto *layout = ui.stationLayout;
    auto *title = new QLabel("Мониторинг парка");
    title->setStyleSheet("font-size: 24px; font-weight: bold;");
    layout->addWidget(title);

    auto *networkRow = new QHBoxLayout;
    auto *start = new QPushButton("Открыть UDP · 14540");
    auto *stop = new QPushButton("Закрыть канал");
    auto *browser = new QPushButton("Открыть веб-панель");
    auto *exportLog = new QPushButton("Экспорт CSV");
    link_ = new QLabel;
    networkRow->addWidget(start);
    networkRow->addWidget(stop);
    networkRow->addWidget(link_, 1);
    networkRow->addWidget(browser);
    networkRow->addWidget(exportLog);
    layout->addLayout(networkRow);

    table_ = new QTableWidget(0, 8);
    table_->setHorizontalHeaderLabels({"System ID", "Последний пакет", "Широта", "Долгота",
        "Высота, м", "Статус", "Принято", "Потеряно"});
    table_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    table_->verticalHeader()->hide();
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::SingleSelection);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->setMaximumHeight(145);
    layout->addWidget(table_);

    auto *controls = new QHBoxLayout;
    controls->addWidget(new QLabel("График"));
    filter_ = new QComboBox;
    filter_->setObjectName("comboFilter");
    filter_->addItems({"Сравнение", "Без фильтра", "Экспоненциальный", "Калман"});
    controls->addWidget(filter_);
    controls->addWidget(new QLabel("Коэффициент α"));
    auto *alpha = new QDoubleSpinBox;
    alpha->setRange(0.05, 1.0);
    alpha->setSingleStep(0.05);
    alpha->setValue(0.2);
    controls->addWidget(alpha);
    metrics_ = new QLabel;
    controls->addWidget(metrics_, 1);
    layout->addLayout(controls);

    auto *chart = new QChart;
    raw_ = new QLineSeries;
    raw_->setName("Сырая");
    raw_->setColor(QColor("#8496aa"));
    exponential_ = new QLineSeries;
    exponential_->setName("Экспоненциальная");
    exponential_->setColor(QColor("#1466a6"));
    kalman_ = new QLineSeries;
    kalman_->setName("Калман");
    kalman_->setColor(QColor("#15846f"));
    time_ = new QValueAxis;
    height_ = new QValueAxis;
    time_->setTitleText("Время, с");
    height_->setTitleText("Высота, м");
    chart->addAxis(time_, Qt::AlignBottom);
    chart->addAxis(height_, Qt::AlignLeft);
    for (auto *series : {raw_, exponential_, kalman_}) {
        chart->addSeries(series);
        series->attachAxis(time_);
        series->attachAxis(height_);
    }
    auto *view = new QChartView(chart);
    view->setRenderHint(QPainter::Antialiasing);
    auto *visual = new QHBoxLayout;
    visual->addWidget(view, 3);
    auto *mapLayout = new QVBoxLayout;
    auto *mapControls = new QHBoxLayout;
    auto *maps = new QComboBox;
    for (auto *provider : {static_cast<MapProvider *>(&offline_), static_cast<MapProvider *>(&online_)})
        maps->addItem(provider->name(), QVariant::fromValue(static_cast<QObject *>(provider)));
    auto *minus = new QPushButton("−");
    auto *plus = new QPushButton("+");
    zoom_ = new QLabel;
    mapControls->addWidget(maps, 1);
    mapControls->addWidget(minus);
    mapControls->addWidget(zoom_);
    mapControls->addWidget(plus);
    mapLayout->addLayout(mapControls);
    map_ = new FleetMap;
    mapLayout->addWidget(map_);
    mapStatus_ = new QLabel;
    mapLayout->addWidget(mapStatus_);
    visual->addLayout(mapLayout, 2);
    layout->addLayout(visual, 1);

    auto *commands = new QHBoxLayout;
    auto *target = new QDoubleSpinBox;
    target->setRange(10, 500);
    target->setDecimals(0);
    target->setValue(50);
    target->setSuffix(" м");
    takeoff_ = new QPushButton("Взлёт выбранного борта");
    land_ = new QPushButton("Посадка");
    commands->addWidget(new QLabel("Цель"));
    commands->addWidget(target);
    commands->addWidget(takeoff_);
    commands->addWidget(land_);
    commands->addStretch();
    layout->addLayout(commands);

    layout->addWidget(new QLabel("Журнал полётов"));
    auto *list = new QListView;
    list->setModel(&logger_);
    list->setMaximumHeight(106);
    layout->addWidget(list);

    connect(&network_, &MavlinkManager::sensorSample, &fleet_, &FleetRegistry::applySample);
    connect(&fleet_, &FleetRegistry::vehicleUpdated, &hub_, &TelemetryHub::publish);
    connect(&fleet_, &FleetRegistry::changed, this, &MainWindow::refresh);
    connect(&fleet_, &FleetRegistry::event, &logger_, &FlightLogger::append);
    connect(&network_, &MavlinkManager::commandEvent, &logger_, &FlightLogger::append);
    auto send = [this, target](quint16 command) {
        const auto *selected = table_->item(table_->currentRow(), 0);
        if (selected) {
            const auto &v = fleet_.entries().value(selected->text().toInt()).telemetry;
            network_.sendCommand((v.system << 8) | v.component, command, target->value());
        }
    };
    connect(takeoff_, &QPushButton::clicked, this, [send] { send(Mavlink::Takeoff); });
    connect(land_, &QPushButton::clicked, this, [send] { send(Mavlink::Land); });
    connect(&network_, &MavlinkManager::commandStatus, this, &MainWindow::refresh);
    connect(&network_, &MavlinkManager::eventLogged, this, [this](const QString &type, const QString &message) {
        if (type == "UDP" || type == "Пакет")
            logger_.append(0, type == "Пакет" ? "warning" : "info", type + " · " + message);
    });
    connect(&network_, &MavlinkManager::channelChanged, this, [this, start, stop] {
        start->setEnabled(!network_.isOpen());
        stop->setEnabled(network_.isOpen());
        refresh();
    });
    connect(start, &QPushButton::clicked, this, [this] { network_.start(); });
    connect(stop, &QPushButton::clicked, &network_, &MavlinkManager::stop);
    stop->setEnabled(false);
    connect(filter_, &QComboBox::currentIndexChanged, this, &MainWindow::refresh);
    connect(table_, &QTableWidget::currentCellChanged, this, &MainWindow::refresh);
    connect(alpha, &QDoubleSpinBox::valueChanged, &fleet_, &FleetRegistry::setAlpha);
    auto selectMap = [this, maps] {
        auto *provider = qobject_cast<MapProvider *>(maps->currentData().value<QObject *>());
        map_->setProvider(provider);
        mapStatus_->setText(maps->currentIndex() == 0 ? "Учебная координатная сетка" : "© OpenStreetMap contributors");
    };
    connect(maps, &QComboBox::currentIndexChanged, this, selectMap);
    auto changeZoom = [this](int step) {
        map_->changeZoom(step);
        zoom_->setText(QString::number(map_->zoom()));
    };
    connect(plus, &QPushButton::clicked, this, [changeZoom] { changeZoom(1); });
    connect(minus, &QPushButton::clicked, this, [changeZoom] { changeZoom(-1); });
    connect(&online_, &MapProvider::problem, this, [this, maps](const QString &message) {
        if (maps->currentIndex())
            mapStatus_->setText("© OpenStreetMap contributors · " + message);
    });
    connect(exportLog, &QPushButton::clicked, this, &MainWindow::exportCsv);
    browser->setEnabled(hub_.start());
    if (!browser->isEnabled())
        logger_.append(0, "warning", "Веб-панель: " + hub_.error());
    connect(browser, &QPushButton::clicked, this, [this] {
        QDesktopServices::openUrl(QUrl(QString("http://127.0.0.1:%1/").arg(hub_.webPort())));
    });
    selectMap();
    changeZoom(0);
    resize(1130, 760);
    refresh();
}

void MainWindow::refresh()
{
    const auto &entries = fleet_.entries();
    const QSignalBlocker guard(table_);
    auto *selected = table_->item(table_->currentRow(), 0);
    int id = selected ? selected->text().toInt() : -1;
    int row = 0, selectedRow = 0, onlineCount = 0;
    table_->setRowCount(entries.size());
    if (entries.isEmpty())
        map_->clearMarkers();
    for (auto it = entries.cbegin(); it != entries.cend(); ++it, ++row) {
        const auto &v = it->telemetry;
        if (id == it.key())
            selectedRow = row;
        onlineCount += v.online;
        if (v.positioned)
            map_->updateMarker(it.key(), v.latitude, v.longitude, v.online);
        const auto fmt = [](double n, int digits) { return QString::number(n, 'f', digits); };
        const QStringList values{QString::number(it.key()), v.received.toString("HH:mm:ss"),
            v.positioned ? fmt(v.latitude, 7) : "—", v.positioned ? fmt(v.longitude, 7) : "—",
            it->history.isEmpty() ? "—" : fmt(it->history.last().exponential, 2),
            v.online ? "Online" : "Offline", QString::number(v.receivedCount), QString::number(v.lost)};
        for (int col = 0; col < values.size(); ++col) {
            if (!table_->item(row, col))
                table_->setItem(row, col, new QTableWidgetItem);
            table_->item(row, col)->setText(values[col]);
        }
        table_->item(row, 5)->setForeground(QColor(v.online ? "#147052" : "#a72e38"));
    }
    if (row)
        table_->setCurrentCell(selectedRow, 0);
    link_->setText(onlineCount ? QString("Бортов на связи: %1").arg(onlineCount) :
        network_.isOpen() ? "Канал открыт · ожидание HEARTBEAT" : "Связь отсутствует");

    selected = table_->item(table_->currentRow(), 0);
    id = selected ? selected->text().toInt() : -1;
    const auto found = entries.constFind(id);
    takeoff_->setEnabled(found != entries.cend() && found->telemetry.online && !network_.waiting());
    land_->setEnabled(takeoff_->isEnabled());
    QList<QPointF> raw, exp, kalman;
    double rawError = 0, expError = 0, kalmanError = 0;
    double low = 0, high = 20;
    if (found != entries.cend()) {
        for (const auto &s : found->history) {
            raw.append({s.time, s.raw});
            exp.append({s.time, s.exponential});
            kalman.append({s.time, s.kalman});
            rawError += std::pow(s.raw - s.truth, 2);
            expError += std::pow(s.exponential - s.truth, 2);
            kalmanError += std::pow(s.kalman - s.truth, 2);
            low = std::min(low, s.raw - 2);
            high = std::max(high, s.raw + 3);
        }
    }
    raw_->replace(raw);
    exponential_->replace(exp);
    kalman_->replace(kalman);
    exponential_->setVisible(filter_->currentIndex() == 0 || filter_->currentIndex() == 2);
    kalman_->setVisible(filter_->currentIndex() == 0 || filter_->currentIndex() == 3);
    const double now = raw.isEmpty() ? 0 : raw.last().x();
    time_->setRange(std::max(0.0, now - 30.0), std::max(10.0, now));
    height_->setRange(low, high);
    if (raw.isEmpty()) {
        metrics_->setText("СКО и оценка крена появятся с телеметрией");
    } else {
        const auto &s = found->history.last();
        metrics_->setText(QString("СКО, м: %1 / %2 / %3   ·   Крен: %4° (акс. %5°)")
            .arg(std::sqrt(rawError / raw.size()), 0, 'f', 2)
            .arg(std::sqrt(expError / raw.size()), 0, 'f', 2)
            .arg(std::sqrt(kalmanError / raw.size()), 0, 'f', 2)
            .arg(s.roll, 0, 'f', 1).arg(s.accel, 0, 'f', 1));
    }
}

void MainWindow::exportCsv()
{
    const auto path = QFileDialog::getSaveFileName(this, "Экспорт журнала", "flight-log.csv", "CSV (*.csv)");
    QString error;
    if (!path.isEmpty() && !logger_.saveCsv(path, error))
        QMessageBox::warning(this, "Ошибка записи", error);
}
