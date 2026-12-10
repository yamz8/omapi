import QtQuick
import QtQuick.Templates as T

// A button at the window's density. Primary is the one action a row is for
// and sits on the accent; quiet has no fill until the pointer is on it.
T.Button {
    id: control
    property bool primary: false
    property bool quiet: false
    property color tint: theme.foreground

    implicitHeight: Math.round(theme.textSize * 2.7)
    implicitWidth: Math.max(implicitHeight, Math.ceil(contentItem.implicitWidth) + leftPadding + rightPadding)
    leftPadding: 12
    rightPadding: 12
    font.pixelSize: theme.textSize
    hoverEnabled: true

    contentItem: Text {
        text: control.text
        font: control.font
        color: control.primary ? theme.accentForeground : control.tint
        opacity: control.enabled ? 1 : 0.4
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }

    background: Rectangle {
        radius: Math.min(6, theme.radius)
        opacity: control.enabled ? 1 : 0.5
        color: control.primary
               ? (control.down ? Qt.darker(theme.accent, 1.15) : control.hovered ? Qt.lighter(theme.accent, 1.08) : theme.accent)
               : Qt.alpha(theme.foreground, control.down ? 0.16 : control.hovered ? 0.10 : control.quiet ? 0 : 0.06)
        border.width: control.visualFocus ? 1 : 0
        border.color: control.primary ? theme.foreground : theme.accent
    }
}
