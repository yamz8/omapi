import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// A column of name/value rows. The model is a PairModel. Each field copies
// its text when the row is created and writes it back on edit, so a
// dataChanged from that edit does not shove the cursor to the end.
ColumnLayout {
    id: root
    required property var pairModel
    property string keyPlaceholder: qsTr("Name")
    property string valuePlaceholder: qsTr("Value")

    // The rows, not the space the list is stretched into. The window uses this
    // so one parameter does not reserve a blank band above the response.
    readonly property int fittedHeight: addRow.implicitHeight + spacing + list.contentHeight

    RowLayout {
        id: addRow
        Layout.fillWidth: true
        Button {
            text: qsTr("Add")
            flat: true
            font.pixelSize: theme.textSize
            Material.roundedScale: theme.radius
            onClicked: root.pairModel.add()
        }
        Item { Layout.fillWidth: true }
    }

    ListView {
        id: list
        Layout.fillWidth: true
        Layout.fillHeight: true
        clip: true
        spacing: 4
        model: root.pairModel
        boundsBehavior: Flickable.StopAtBounds

        delegate: Item {
            id: row
            required property int index
            required property string key
            required property string value
            required property bool included
            width: ListView.view.width
            height: fields.implicitHeight

            RowLayout {
                id: fields
                width: parent.width
                spacing: 6

                CheckBox {
                    checked: row.included
                    padding: 4
                    Material.roundedScale: theme.radius
                    onToggled: root.pairModel.setIncluded(row.index, checked)
                }
                TextField {
                    id: keyField
                    Layout.fillWidth: true
                    placeholderText: root.keyPlaceholder
                    font.pixelSize: theme.textSize
                    Material.roundedScale: theme.radius
                    selectByMouse: true
                    Component.onCompleted: text = row.key
                    onTextEdited: root.pairModel.setKey(row.index, text)
                }
                TextField {
                    Layout.fillWidth: true
                    placeholderText: root.valuePlaceholder
                    font.pixelSize: theme.textSize
                    Material.roundedScale: theme.radius
                    selectByMouse: true
                    Component.onCompleted: text = row.value
                    onTextEdited: root.pairModel.setValue(row.index, text)
                }
                Button {
                    text: qsTr("Remove")
                    flat: true
                    font.pixelSize: theme.textSize
                    Material.roundedScale: theme.radius
                    onClicked: root.pairModel.remove(row.index)
                }
            }
        }
    }

}
