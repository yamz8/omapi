import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// A path, not a file chooser. Enter accepts and Escape cancels. Closing
// without accepting does not emit accepted, so the caller does not write.
Dialog {
    id: dialog
    property string placeholder: ""
    property string acceptText: ""
    property string note: ""
    property alias path: pathField.text

    anchors.centerIn: Overlay.overlay
    modal: true
    focus: true
    padding: 24
    standardButtons: Dialog.NoButton
    Material.roundedScale: theme.radius
    background: Rectangle {
        color: theme.background
        border.color: theme.colors.selection
        radius: theme.radius
    }
    onOpened: {
        pathField.forceActiveFocus()
        pathField.selectAll()
    }

    ColumnLayout {
        implicitWidth: 480
        spacing: 12
        LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
        LayoutMirroring.childrenInherit: true

        Label {
            visible: dialog.note !== ""
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: dialog.note
            color: theme.colors.muted
            font.pixelSize: theme.textSize
        }
        TextField {
            id: pathField
            objectName: "pathField"
            Layout.fillWidth: true
            placeholderText: dialog.placeholder
            font.family: "monospace"
            font.pixelSize: theme.textSize
            Material.roundedScale: theme.radius
            selectByMouse: true
            onAccepted: dialog.accept()
        }
        DialogButtonBox {
            Layout.fillWidth: true
            LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
            onAccepted: dialog.accept()
            onRejected: dialog.reject()
            Button {
                text: qsTr("Cancel")
                DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
                font.pixelSize: theme.textSize
                Material.roundedScale: theme.radius
            }
            Button {
                text: dialog.acceptText
                DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
                font.pixelSize: theme.textSize
                Material.roundedScale: theme.radius
            }
        }
    }
}
