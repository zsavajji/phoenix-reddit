# Phoenix for Reddit's UI is a shared object, the bar's Qnx/Cascades entry point, which the
# launcher's /bin/cascades loads and whose exported main() it calls. Built out of tree by
# scripts/build-app.sh (build/app-ui).
TEMPLATE = lib
TARGET = phoenix
CONFIG += qt warn_on release plugin
QT += declarative
LIBS += -lbbcascades -lbbdata -lbbsystem -lbbplatform -lbb -lbps
# Loaded into a process that already holds the system's libraries: bind our references to our
# own definitions.
QMAKE_LFLAGS += -Wl,-Bsymbolic
QMAKE_CXXFLAGS += -Wno-psabi

SOURCES += src/main.cpp src/EngineLink.cpp src/Thumbs.cpp src/Prefs.cpp src/Opener.cpp src/Session.cpp src/Checker.cpp
HEADERS += src/EngineLink.h src/UiLog.h src/Thumbs.h src/Prefs.h src/Opener.h src/Session.h src/Router.h src/Checker.h

DESTDIR = app
OBJECTS_DIR = obj
MOC_DIR = moc

# The .ts files: scripts/build-app.sh updates them from the QML and compiles them to build/qm.
TRANSLATIONS += translations/phoenix_it.ts translations/phoenix_fr.ts translations/phoenix_de.ts \
    translations/phoenix_pl.ts translations/phoenix_ru.ts translations/phoenix_hi.ts \
    translations/phoenix_vi.ts translations/phoenix_id.ts
