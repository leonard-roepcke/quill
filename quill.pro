QT += core gui qml quick quickcontrols2 concurrent

CONFIG += c++20 release
TARGET = quill
TEMPLATE = app

HEADERS += $$files($$PWD/src/*.h)
SOURCES += $$files($$PWD/src/*.cpp)

RESOURCES += src/resources.qrc

!android {
    QT += dbus
    CONFIG += link_pkgconfig
    PKGCONFIG += mupdf
}

android {
    HEADERS -= $$PWD/src/portalfilepicker.h
    SOURCES -= $$PWD/src/portalfilepicker.cpp
    HEADERS += $$files($$PWD/src/android/*.h)
    SOURCES += $$files($$PWD/src/android/*.cpp)
    INCLUDEPATH += $$PWD/src $$PWD/src/android

    CONFIG += ltcg qtquickcompiler
    QMAKE_CXXFLAGS_RELEASE -= $$QMAKE_CFLAGS_OPTIMIZE
    QMAKE_CXXFLAGS_RELEASE += -O2 -ffunction-sections -fdata-sections
    QMAKE_LFLAGS += -Wl,--gc-sections -Wl,--icf=safe -Wl,--exclude-libs,ALL -Wl,-z,max-page-size=16384

    MUPDF_PREFIX = $$PWD/build/android/mupdf/$$ANDROID_TARGET_ARCH
    INCLUDEPATH += $$MUPDF_PREFIX/include
    LIBS += -L$$MUPDF_PREFIX/lib -lmupdf -lmupdf-third
    PRE_TARGETDEPS += $$MUPDF_PREFIX/lib/libmupdf.a

    QML_ROOT_PATH = $$PWD/src
    ANDROID_PACKAGE_SOURCE_DIR = $$PWD/android
    ANDROID_MIN_SDK_VERSION = 28
    ANDROID_TARGET_SDK_VERSION = 34
    ANDROID_VERSION_NAME = 0.1.0
    ANDROID_VERSION_CODE = 1
}
