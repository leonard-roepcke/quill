import QtQuick

Loader {
    id: loader
    readonly property bool opened: item !== null && item.opened
    active: false

    function open() {
        active = true
        item.open()
    }

    function close() {
        if (item)
            item.close()
    }

    function toggle() {
        if (opened)
            close()
        else
            open()
    }
}
