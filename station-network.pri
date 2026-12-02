QT += network
CONFIG += c++17
SOURCES += mavlinkmanager.cpp mavlinkmessageparser.cpp telemetrymodel.cpp uavsimulator.cpp
HEADERS += mavlinkmanager.h mavlinkmessageparser.h telemetrymodel.h uavsimulator.h
OBJECTS_DIR = .qmake/$$TARGET/obj
MOC_DIR = .qmake/$$TARGET/moc
UI_DIR = .qmake/$$TARGET/ui
RCC_DIR = .qmake/$$TARGET/rcc
