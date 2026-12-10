import QtQuick
import QtQuick.Templates as T

// One line of text at the window's density. Material's outlined field is 56
// pixels tall with a floating label; a request editor is mostly fields, and
// that left the body and the response a few lines each.
T.TextField {
    id: control
    // A title you can type into: no box until it is hovered or focused.
    property bool plain: false

    implicitWidth: 160
    implicitHeight: Math.round(theme.textSize * 2.7)
    leftPadding: 10
    rightPadding: 10
    verticalAlignment: TextInput.AlignVCenter
    color: theme.foreground
    selectionColor: theme.accent
    selectedTextColor: theme.accentForeground
    placeholderTextColor: Qt.alpha(theme.foreground, 0.42)
    font.pixelSize: theme.textSize
    selectByMouse: true
    hoverEnabled: true
    // A long URL or name reads from its start until you are typing in it.
    onTextChanged: if (!activeFocus) cursorPosition = 0
    onActiveFocusChanged: if (!activeFocus) cursorPosition = 0

    Text {
        anchors.fill: parent
        anchors.leftMargin: control.leftPadding
        anchors.rightMargin: control.rightPadding
        visible: control.length === 0 && control.preeditText === ""
        text: control.placeholderText
        font: control.font
        color: control.placeholderTextColor
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }

    background: Rectangle {
        radius: Math.min(6, theme.radius)
        color: control.plain && !control.activeFocus && !control.hovered
               ? "transparent" : Qt.alpha(theme.foreground, control.activeFocus ? 0.07 : 0.04)
        border.width: 1
        border.color: control.activeFocus ? theme.accent
                    : control.plain && !control.hovered ? "transparent" : Qt.alpha(theme.foreground, 0.14)
    }
}
