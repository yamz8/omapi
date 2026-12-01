import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Sends, newest first. A row is not a saved request: clicking copies that URL
// into the one that is open, and does nothing when none is selected.
Popup {
    id: pane
    objectName: "historyPane"

    property int windowWidth: 900
    property int windowHeight: 620

    anchors.centerIn: Overlay.overlay
    modal: true
    focus: true
    padding: 24
    width: Math.min(720, windowWidth - 64)
    height: Math.min(480, windowHeight - 64)
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    Material.roundedScale: theme.radius

    background: Rectangle {
        color: theme.background
        border.color: theme.colors.selection
        radius: theme.radius
    }

    function newestFirst(entries) {
        const out = []
        const count = entries ? entries.length : 0
        for (let i = count - 1; i >= 0; --i)
            out.push(entries[i])
        return out
    }

    readonly property var rows: newestFirst(backend.history)

    function methodColor(method) {
        const colors = theme.colors
        if (method === "GET")
            return colors.green
        if (method === "POST")
            return colors.yellow
        if (method === "PUT")
            return colors.blue
        if (method === "PATCH")
            return colors.magenta
        if (method === "DELETE")
            return colors.red
        if (method === "OPTIONS")
            return colors.cyan
        return colors.muted
    }

    function statusColor(code) {
        const colors = theme.colors
        if (code >= 200 && code < 300)
            return colors.green
        if (code >= 300 && code < 400)
            return colors.blue
        if (code >= 400 && code < 500)
            return colors.orange
        if (code >= 500)
            return colors.red
        return colors.muted
    }

    function formatSent(sentAt, language) {
        const patterns = ["yyyy-MM-ddTHH:mm:ss", "yyyy-MM-ddTHH:mm:ss t", "yyyy-MM-ddTHH:mm:sst"]
        for (let i = 0; i < patterns.length; ++i) {
            const when = Date.fromLocaleString(Qt.locale("C"), sentAt, patterns[i])
            if (!isNaN(when.getTime()))
                return when.toLocaleString(Qt.locale(language), "yyyy-MM-dd HH:mm")
        }
        return sentAt
    }

    function useUrl(url) {
        if (backend.currentIndex < 0)
            return
        backend.setUrl(url)
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 10
        LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
        LayoutMirroring.childrenInherit: true

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Label {
                text: qsTr("History")
                font.bold: true
                font.pixelSize: theme.textSize + 2
                elide: Text.ElideRight
                Layout.fillWidth: true
            }
            Button {
                objectName: "historyClear"
                text: qsTr("Clear history")
                enabled: backend.history.length > 0
                flat: true
                font.pixelSize: theme.textSize
                Material.roundedScale: theme.radius
                onClicked: backend.clearHistory()
            }
        }

        Label {
            visible: backend.history.length > 0
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: qsTr("Click a row to copy its URL into the selected request.")
            color: theme.colors.muted
            font.pixelSize: theme.textSize
        }

        Label {
            objectName: "historyEmpty"
            visible: backend.history.length === 0
            Layout.fillWidth: true
            Layout.fillHeight: true
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            wrapMode: Text.Wrap
            text: qsTr("No history yet")
            color: theme.colors.muted
            font.pixelSize: theme.textSize + 2
        }

        ListView {
            id: historyList
            objectName: "historyList"
            visible: backend.history.length > 0
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 2
            model: pane.rows
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

            delegate: Item {
                id: historyRow
                objectName: "historyRow"
                required property int index
                required property var modelData
                property string entryUrl: modelData.url
                property string entryMethod: modelData.method
                property int entryStatus: modelData.status
                width: ListView.view ? ListView.view.width : 0
                height: Math.max(40, theme.textSize + 24)

                Rectangle {
                    anchors.fill: parent
                    radius: Math.min(4, theme.radius)
                    color: rowClick.containsMouse ? theme.colors.selection : "transparent"

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 8
                        anchors.rightMargin: 8
                        spacing: 8
                        Label {
                            text: historyRow.entryMethod
                            color: pane.methodColor(historyRow.entryMethod)
                            font.bold: true
                            font.pixelSize: Math.max(11, theme.textSize - 1)
                            elide: Text.ElideRight
                            Layout.preferredWidth: Math.max(68, theme.textSize * 5)
                        }
                        Label {
                            text: historyRow.entryStatus > 0 ? historyRow.entryStatus : "\u2014"
                            color: historyRow.entryStatus > 0 ? pane.statusColor(historyRow.entryStatus)
                                                              : (historyRow.modelData.error ? theme.colors.red : theme.colors.muted)
                            font.bold: true
                            font.pixelSize: theme.textSize
                            Layout.preferredWidth: Math.max(40, theme.textSize * 3)
                        }
                        Label {
                            text: historyRow.entryUrl
                            elide: Text.ElideMiddle
                            font.family: "monospace"
                            font.pixelSize: theme.textSize
                            Layout.fillWidth: true
                        }
                        Label {
                            text: pane.formatSent(historyRow.modelData.sentAt, translator.language)
                            color: theme.colors.muted
                            font.pixelSize: Math.max(11, theme.textSize - 1)
                            elide: Text.ElideRight
                            Layout.preferredWidth: Math.max(128, theme.textSize * 9)
                        }
                    }

                    MouseArea {
                        id: rowClick
                        objectName: "historyClick"
                        anchors.fill: parent
                        hoverEnabled: true
                        preventStealing: true
                        cursorShape: backend.currentIndex >= 0 ? Qt.PointingHandCursor : Qt.ArrowCursor
                        onClicked: pane.useUrl(historyRow.entryUrl)
                    }
                }
            }
        }
    }
}
