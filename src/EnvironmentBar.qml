import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Named variables a send checks before the shared Variables tab. Switching
// the combo does not rewrite the request; the next send reads the new choice.
ColumnLayout {
    id: root
    spacing: 8

    property bool applying: false

    // Index 0 is None, then the saved names, matching activeEnvironmentIndex.
    readonly property var choices: {
        const names = [qsTr("None")]
        const stored = backend.environmentNames
        for (let i = 0; i < stored.length; ++i)
            names.push(stored[i])
        return names
    }

    function syncFromBackend() {
        applying = true
        environmentBox.currentIndex = backend.activeEnvironmentIndex
        if (!environmentNameField.activeFocus)
            environmentNameField.text = backend.activeEnvironmentName
        applying = false
    }

    function focusEnvironment() {
        environmentBox.forceActiveFocus()
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 8

        Label {
            text: qsTr("Environment")
            color: theme.colors.muted
            font.pixelSize: theme.textSize
        }
        ComboBox {
            id: environmentBox
            objectName: "environmentBox"
            model: root.choices
            Layout.fillWidth: true
            Layout.maximumWidth: 360
            font.pixelSize: theme.textSize
            Material.roundedScale: theme.radius
            onActivated: if (!root.applying) backend.activeEnvironmentIndex = currentIndex
        }
        TextField {
            id: environmentNameField
            visible: backend.activeEnvironmentIndex > 0
            Layout.fillWidth: true
            placeholderText: qsTr("Environment name")
            font.pixelSize: theme.textSize
            Material.roundedScale: theme.radius
            selectByMouse: true
            onTextEdited: if (!root.applying) backend.activeEnvironmentName = text
        }
        Button {
            text: qsTr("Add")
            font.pixelSize: theme.textSize
            Material.roundedScale: theme.radius
            onClicked: backend.addEnvironment()
        }
        Button {
            visible: backend.activeEnvironmentIndex > 0
            text: qsTr("Remove")
            flat: true
            font.pixelSize: theme.textSize
            Material.roundedScale: theme.radius
            onClicked: backend.removeActiveEnvironment()
        }
    }

    Label {
        visible: backend.activeEnvironmentIndex > 0
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        text: qsTr("Overrides Variables on the next send.")
        color: theme.colors.muted
        font.pixelSize: theme.textSize
    }

    PairEditor {
        visible: backend.activeEnvironmentIndex > 0
        Layout.fillWidth: true
        Layout.preferredHeight: 112
        Layout.maximumHeight: 112
        pairModel: backend.environmentVariables
    }

    Connections {
        target: backend
        function onEnvironmentsChanged() { Qt.callLater(root.syncFromBackend) }
    }

    Connections {
        target: translator
        function onChanged() { Qt.callLater(root.syncFromBackend) }
    }

    onChoicesChanged: Qt.callLater(root.syncFromBackend)
    Component.onCompleted: syncFromBackend()
}
