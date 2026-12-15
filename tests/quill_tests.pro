QT += core gui gui-private qml quick quick-private quickcontrols2 dbus concurrent testlib

CONFIG += c++20 testcase link_pkgconfig
PKGCONFIG += mupdf
TARGET = quill_tests
TEMPLATE = app

INCLUDEPATH += ../src $$PWD

HEADERS += $$files($$PWD/../src/*.h) $$files($$PWD/*.h)
SOURCES += $$files($$PWD/../src/*.cpp) $$files($$PWD/*.cpp)
SOURCES -= $$PWD/../src/main.cpp

RESOURCES += ../src/resources.qrc
