import QtQuick
import QtQuick.Layouts

ColumnLayout {
    id: account
    property string problem: ""
    readonly property bool busy: syncFolder.state === 2
    visible: syncFolder.accountSupported
    spacing: Mn.s2

    function reload() {
        remoteField.text = syncFolder.remoteUrl
        userField.text = syncFolder.userName
        nameField.text = syncFolder.authorName
        emailField.text = syncFolder.authorEmail
        tokenField.text = ""
        problem = ""
    }

    function save() {
        problem = syncFolder.saveAccount(remoteField.text, userField.text, tokenField.text, nameField.text, emailField.text)
        if (problem.length > 0)
            return false
        tokenField.text = ""
        return true
    }

    Component.onCompleted: reload()

    Label { text: qsTr("Repository address") }
    MnField {
        id: remoteField
        Layout.fillWidth: true
        placeholderText: "https://"
        inputMethodHints: Qt.ImhUrlCharactersOnly | Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
    }
    Label { text: qsTr("User name") }
    MnField {
        id: userField
        Layout.fillWidth: true
        inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
    }
    Label { text: qsTr("Access token") }
    RowLayout {
        Layout.fillWidth: true
        spacing: Mn.s2
        MnField {
            id: tokenField
            Layout.fillWidth: true
            echoMode: TextInput.Password
            placeholderText: syncFolder.hasToken ? qsTr("Stored, leave empty to keep it") : ""
            inputMethodHints: Qt.ImhSensitiveData | Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
        }
        MnButton {
            implicitHeight: Mn.controlHLg
            secondary: true
            visible: syncFolder.hasToken
            text: qsTr("Forget")
            onClicked: syncFolder.forgetToken()
        }
    }
    Label { text: qsTr("Author name") }
    MnField {
        id: nameField
        Layout.fillWidth: true
    }
    Label { text: qsTr("Author email") }
    MnField {
        id: emailField
        Layout.fillWidth: true
        inputMethodHints: Qt.ImhEmailCharactersOnly | Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
    }
    Text {
        Layout.fillWidth: true
        visible: account.problem.length > 0
        wrapMode: Text.WordWrap
        text: account.problem
        color: Mn.danger
        font.family: Mn.fontSans
        font.pixelSize: Mn.fsSm
    }
    MnButton {
        Layout.topMargin: Mn.s2
        implicitHeight: Mn.controlHLg
        enabled: !account.busy
        opacity: enabled || Mn.eink ? 1 : 0.5
        text: syncFolder.connecting ? qsTr("Connecting…") : syncFolder.isGit ? qsTr("Save account") : qsTr("Connect and download")
        onClicked: if (account.save()) syncFolder.connectRemote()
    }

    component Label: Text {
        Layout.topMargin: Mn.s1
        color: Mn.muted
        font.family: Mn.fontSans
        font.pixelSize: Mn.fsSm
        font.weight: Mn.weightMedium
    }
}
