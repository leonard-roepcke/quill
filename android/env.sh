QT_VERSION=6.12.0
QT_ROOT="${QT_ROOT:-$HOME/Qt/$QT_VERSION}"
QT_ANDROID_MODULES="qtbase qtdeclarative"
NDK_VERSION=27.2.12479018
BUILD_TOOLS=36.0.0
JAVA_TOOL="java@temurin-21.0.13.1+2.0.LTS"
MIN_SDK=28
MUPDF_VERSION=1.28.5
MUPDF_SHA256=98a5c10cda20c3992cdf76ff6b2a1149c32bd79cc796d3f703230b1185b7e934
MUPDF_URL="https://github.com/ArtifexSoftware/mupdf-downloads/releases/download/$MUPDF_VERSION/mupdf-$MUPDF_VERSION-source.tar.gz"

export ANDROID_SDK_ROOT="${ANDROID_SDK_ROOT:-$HOME/Android/Sdk}"
export ANDROID_HOME="$ANDROID_SDK_ROOT"
export ANDROID_NDK_ROOT="$ANDROID_SDK_ROOT/ndk/$NDK_VERSION"

ANDROID_BUILD="$ROOT/build/android"
NDK_BIN="$ANDROID_NDK_ROOT/toolchains/llvm/prebuilt/linux-x86_64/bin"
ADB="$ANDROID_SDK_ROOT/platform-tools/adb"
JOBS="${JOBS:-$(nproc)}"

fail() {
    echo "$1" >&2
    exit 1
}

with_java() {
    mise x "$JAVA_TOOL" -- "$@"
}

abi_triple() {
    case "$1" in
        arm64-v8a) echo aarch64-linux-android ;;
        x86_64) echo x86_64-linux-android ;;
        *) fail "Unsupported ABI: $1 (use arm64-v8a or x86_64)" ;;
    esac
}

qt_arch() {
    case "$1" in
        arm64-v8a) echo android_arm64_v8a ;;
        x86_64) echo android_x86_64 ;;
        *) fail "Unsupported ABI: $1 (use arm64-v8a or x86_64)" ;;
    esac
}

system_qt_matches() {
    [ "$(qmake6 -query QT_VERSION 2>/dev/null || true)" = "$QT_VERSION" ]
}
