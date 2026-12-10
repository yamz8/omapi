import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T

// A column of name/value rows. The model is a PairModel. Each field copies
// its text when the row is created and writes it back on edit, so a
// dataChanged from that edit does not shove the cursor to the end.
ListView {
    id: root
    required property var pairModel
    property string keyPlaceholder: qsTr("Name")
    property string valuePlaceholder: qsTr("Value")

    clip: true
    spacing: 6
    model: root.pairModel
    boundsBehavior: Flickable.StopAtBounds
    T.ScrollBar.vertical: ThinBar {}

    delegate: RowLayout {
        id: row
        required property int index
        required property string key
        required property string value
        required property bool included
        width: ListView.view.width - 10
        spacing: 6

        Check {
            checked: row.included
            onToggled: root.pairModel.setIncluded(row.index, checked)
        }
        Field {
            Layout.fillWidth: true
            Layout.preferredWidth: 100
            placeholderText: root.keyPlaceholder
            opacity: row.included ? 1 : 0.5
            Component.onCompleted: text = row.key
            onTextEdited: root.pairModel.setKey(row.index, text)
        }
        Field {
            Layout.fillWidth: true
            Layout.preferredWidth: 160
            placeholderText: root.valuePlaceholder
            opacity: row.included ? 1 : 0.5
            Component.onCompleted: text = row.value
            onTextEdited: root.pairModel.setValue(row.index, text)
        }
        Btn {
            quiet: true
            text: "×"
            font.pixelSize: theme.textSize + 4
            leftPadding: 0
            rightPadding: 0
            tint: Qt.alpha(theme.foreground, 0.6)
            Accessible.name: qsTr("Remove")
            onClicked: root.pairModel.remove(row.index)
        }
    }

    footer: Item {
        width: ListView.view.width
        height: addButton.implicitHeight + (root.count > 0 ? root.spacing : 0)
        Btn {
            id: addButton
            anchors.bottom: parent.bottom
            quiet: root.count > 0
            text: qsTr("Add")
            onClicked: root.pairModel.add()
        }
    }
}
