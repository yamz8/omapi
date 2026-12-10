import QtQuick
import QtQuick.Templates as T

// Whether a row is sent. A box, without a caption.
T.CheckBox {
    id: control
    implicitWidth: 24
    implicitHeight: Math.round(theme.textSize * 2.7)
    hoverEnabled: true

    indicator: Rectangle {
        anchors.centerIn: parent
        width: 16
        height: 16
        radius: Math.min(4, theme.radius)
        color: control.checked ? theme.accent : "transparent"
        border.width: 1
        border.color: control.checked || control.visualFocus ? theme.accent
                    : Qt.alpha(theme.foreground, control.hovered ? 0.5 : 0.3)

        Canvas {
            id: mark
            anchors.fill: parent
            visible: control.checked
            property color color: theme.accentForeground
            onColorChanged: requestPaint()
            onPaint: {
                const g = getContext("2d")
                g.reset()
                g.strokeStyle = mark.color
                g.lineWidth = 1.8
                g.lineCap = "round"
                g.lineJoin = "round"
                g.beginPath()
                g.moveTo(4, 8.2)
                g.lineTo(7, 11)
                g.lineTo(12, 5)
                g.stroke()
            }
        }
    }
}
