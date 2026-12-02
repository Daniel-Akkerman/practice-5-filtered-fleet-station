QT += widgets charts
SOURCES += fleet.cpp flightlogger.cpp mapprovider.cpp telemetryhub.cpp mainwindow.cpp
HEADERS += fleet.h flightlogger.h mapprovider.h telemetryhub.h mainwindow.h
FORMS += mainwindow.ui
RESOURCES += dashboard.qrc
qtHaveModule(websockets) {
    QT += websockets
} else {
    QT_WEBSOCKETS_ROOT = $$(QT_WEBSOCKETS_ROOT)
    isEmpty(QT_WEBSOCKETS_ROOT): error("Install Qt WebSockets for this kit or set QT_WEBSOCKETS_ROOT.")
    INCLUDEPATH += "$$QT_WEBSOCKETS_ROOT/include" "$$QT_WEBSOCKETS_ROOT/include/QtWebSockets"
    LIBS += -L"$$QT_WEBSOCKETS_ROOT/lib" -lQt6WebSockets
}
