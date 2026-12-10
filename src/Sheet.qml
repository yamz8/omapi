import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

// A question or a small form over the window. Escape and a press outside
// reject it, which is always the answer that loses nothing.
Dialog {
    id: sheet
    anchors.centerIn: Overlay.overlay
    modal: true
    focus: true
    padding: 20
    topPadding: 14
    standardButtons: Dialog.NoButton
    Material.roundedScale: theme.radius

    background: Rectangle {
        color: theme.background
        border.width: 1
        border.color: Qt.alpha(theme.foreground, 0.2)
        radius: theme.radius
    }
    header: Label {
        text: sheet.title
        visible: text !== ""
        font.bold: true
        font.pixelSize: theme.textSize + 2
        elide: Text.ElideRight
        leftPadding: 20
        rightPadding: 20
        topPadding: 18
    }
    // Material dims with the foreground color, which washes a dark window out.
    Overlay.modal: Rectangle {
        color: Qt.rgba(0, 0, 0, theme.light ? 0.3 : 0.55)
    }
}
