QT += core gui qml quick quickcontrols2 dbus concurrent

CONFIG += c++20 release link_pkgconfig
PKGCONFIG += mupdf
TARGET = quill
TEMPLATE = app

HEADERS += $$files($$PWD/src/*.h)
SOURCES += $$files($$PWD/src/*.cpp)

RESOURCES += src/resources.qrc
