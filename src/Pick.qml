import QtQuick
import QtQuick.Templates as T

// One choice from a short list, at the window's density.
T.ComboBox {
    id: control
    property color textColor: theme.foreground
    property bool strong: false

    implicitWidth: 150
    implicitHeight: Math.round(theme.textSize * 2.7)
    leftPadding: mirrored ? 26 : 10
    rightPadding: mirrored ? 10 : 26
    font.pixelSize: theme.textSize
    hoverEnabled: true

    contentItem: Text {
        text: control.displayText
        font.pixelSize: control.font.pixelSize
        font.bold: control.strong
        color: control.textColor
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }

    indicator: Chevron {
        x: control.mirrored ? 10 : control.width - width - 10
        y: (control.height - height) / 2
        color: Qt.alpha(theme.foreground, 0.6)
    }

    background: Rectangle {
        radius: Math.min(6, theme.radius)
        color: Qt.alpha(theme.foreground, control.down || control.hovered ? 0.08 : 0.04)
        border.width: 1
        border.color: control.visualFocus || control.popup.visible ? theme.accent : Qt.alpha(theme.foreground, 0.14)
    }

    delegate: T.ItemDelegate {
        id: option
        required property var modelData
        required property int index
        width: ListView.view ? ListView.view.width : 0
        height: control.implicitHeight
        leftPadding: 10
        rightPadding: 10
        hoverEnabled: true
        highlighted: control.highlightedIndex === index
        contentItem: Text {
            text: option.modelData
            font.pixelSize: control.font.pixelSize
            font.bold: control.currentIndex === option.index
            color: theme.foreground
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
        }
        background: Rectangle {
            radius: Math.min(4, theme.radius)
            color: option.highlighted ? Qt.alpha(theme.foreground, 0.10) : "transparent"
        }
    }

    popup: T.Popup {
        y: control.height + 4
        width: Math.max(control.width, 140)
        height: Math.min(contentItem.implicitHeight + topPadding + bottomPadding, 320)
        padding: 4
        contentItem: ListView {
            clip: true
            implicitHeight: contentHeight
            model: control.delegateModel
            currentIndex: control.highlightedIndex
            boundsBehavior: Flickable.StopAtBounds
            T.ScrollBar.vertical: ThinBar {}
        }
        background: Rectangle {
            radius: Math.min(8, theme.radius)
            color: theme.background
            border.width: 1
            border.color: Qt.alpha(theme.foreground, 0.2)
        }
    }
}
