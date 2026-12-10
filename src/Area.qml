import QtQuick
import QtQuick.Templates as T

// Several lines of monospace text that scroll inside their box.
Rectangle {
    id: box
    property alias text: input.text
    property alias placeholderText: input.placeholderText
    property alias textDocument: input.textDocument
    signal textEdited()

    implicitWidth: 240
    implicitHeight: 96
    radius: Math.min(6, theme.radius)
    color: Qt.alpha(theme.foreground, input.activeFocus ? 0.07 : 0.04)
    border.width: 1
    border.color: input.activeFocus ? theme.accent : Qt.alpha(theme.foreground, 0.14)

    function forceActiveFocus() {
        input.forceActiveFocus()
    }

    Flickable {
        id: flick
        anchors.fill: parent
        anchors.margins: 1
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        flickableDirection: Flickable.VerticalFlick
        T.ScrollBar.vertical: ThinBar {}

        T.TextArea.flickable: T.TextArea {
            id: input
            padding: 10
            color: theme.foreground
            selectionColor: theme.accent
            selectedTextColor: theme.accentForeground
            placeholderTextColor: Qt.alpha(theme.foreground, 0.42)
            font.family: "monospace"
            font.pixelSize: theme.textSize
            wrapMode: TextEdit.Wrap
            selectByMouse: true
            // textEdited is not a TextArea signal; only a change made while
            // the field has focus is the user's.
            onTextChanged: if (activeFocus) box.textEdited()

            Text {
                x: input.leftPadding
                y: input.topPadding
                width: input.width - input.leftPadding - input.rightPadding
                visible: input.length === 0 && input.preeditText === ""
                text: input.placeholderText
                font: input.font
                color: input.placeholderTextColor
                elide: Text.ElideRight
            }
        }
    }
}
