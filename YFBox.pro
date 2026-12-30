QT += core gui widgets concurrent
CONFIG += c++17
RESOURCES += resources/yfbrand.qrc engine/worker.qrc
CONFIG -= app_bundle
INCLUDEPATH += $$PWD/src
msvc:QMAKE_CXXFLAGS += /utf-8
win32 {
    SOURCES += src/winfiles.cpp src/recycle.cpp src/cache.cpp src/cache_dialog.cpp
    SOURCES += src/document.cpp src/winoffice.cpp src/hotkey.cpp src/streams.cpp src/chatassist.cpp
    HEADERS += src/streams.h
    HEADERS += src/winfiles.h src/cache.h src/cache_dialog.h
    equals(SUITE, cache):DEFINES += YFBOX_CACHE_FIXTURES=1
    LIBS += -lole32 -loleaut32 -lshell32 -luuid -lwintrust -lcrypt32 -lgdi32
    DEFINES += NOMINMAX WIN32_LEAN_AND_MEAN
}
SOURCES += src/shelf.cpp src/convert.cpp src/visual.cpp src/window.cpp src/support.cpp
SOURCES += src/studio.cpp src/transform_page.cpp src/workflows.cpp src/preferences.cpp src/job.cpp src/markup.cpp
HEADERS += src/studio.h src/choice.h
SOURCES += src/transfer.cpp src/edge.cpp src/inbox.cpp src/browser.cpp src/station.cpp src/catalog.cpp src/pipeline.cpp src/flows.cpp
HEADERS += src/pipeline.h
HEADERS += src/inbox.h src/browser.h src/edge.h
HEADERS += src/transfer.h
HEADERS += src/shelf.h src/convert.h src/visual.h src/window.h src/support.h
isEmpty(SUITE) {
    TARGET = YFBox
    SOURCES += src/main.cpp
} else {
    CONFIG += console
    TARGET = $${SUITE}_test
    SOURCES += tests/$${SUITE}_test.cpp
}
