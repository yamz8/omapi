import QtQuick
import QtQuick.Templates as T

// A scroll bar that is there when the content is longer than its view.
T.ScrollBar {
    id: bar
    implicitWidth: 8
    implicitHeight: 8
    padding: 2
    minimumSize: 0.08
    visible: bar.size < 1
    contentItem: Rectangle {
        implicitWidth: 4
        implicitHeight: 4
        radius: 2
        color: theme.foreground
        opacity: bar.pressed ? 0.6 : bar.hovered || bar.active ? 0.4 : 0.2
    }
}
