import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The open folder: its child folders, then the requests that belong to it.
// An empty one still has a message, so the pane is never blank.
Item {
    id: root

    function methodColor(method) {
        if (method === "GET")
            return theme.colors.green
        if (method === "POST")
            return theme.colors.yellow
        if (method === "PUT")
            return theme.colors.blue
        if (method === "PATCH")
            return theme.colors.magenta
        if (method === "DELETE")
            return theme.colors.red
        if (method === "OPTIONS")
            return theme.colors.cyan
        return theme.colors.muted
    }

    readonly property var entries: {
        const here = backend.currentFolderId || ""
        const next = []
        const folders = backend.folders
        for (let i = 0; i < folders.length; ++i) {
            const folder = folders[i]
            if ((folder.parentId || "") !== here)
                continue
            next.push({
                kind: "folder",
                entryId: folder.id || "",
                name: folder.name || "",
                method: "",
                requestIndex: -1
            })
        }
        const requests = backend.requestSummaries
        for (let i = 0; i < requests.length; ++i) {
            const request = requests[i]
            if ((request.folderId || "") !== here)
                continue
            next.push({
                kind: "request",
                entryId: request.id || "",
                name: request.name || "",
                method: request.method || "",
                requestIndex: request.index
            })
        }
        return next
    }

    ListView {
        id: requestList
        objectName: "requestList"
        anchors.fill: parent
        clip: true
        spacing: 2
        model: root.entries
        boundsBehavior: Flickable.StopAtBounds

        delegate: Item {
            id: row
            required property int index
            required property var modelData
            objectName: modelData.kind === "folder" ? "folderRow" : "requestRow"
            width: ListView.view.width
            height: 40

            Rectangle {
                anchors.fill: parent
                radius: Math.min(4, theme.radius)
                color: row.modelData.kind === "request" && row.modelData.requestIndex === backend.currentIndex
                       ? theme.colors.selection : "transparent"

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 8
                    anchors.rightMargin: 8
                    spacing: 8
                    Label {
                        text: row.modelData.kind === "folder" ? qsTr("Folder") : row.modelData.method
                        color: row.modelData.kind === "folder" ? theme.accent : root.methodColor(row.modelData.method)
                        font.bold: true
                        font.pixelSize: Math.max(11, theme.textSize - 1)
                        Layout.preferredWidth: 68
                        elide: Text.ElideRight
                    }
                    Label {
                        text: row.modelData.name.length ? row.modelData.name : qsTr("Untitled")
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                        font.pixelSize: theme.textSize
                        font.bold: row.modelData.kind === "folder"
                    }
                }
                MouseArea {
                    anchors.fill: parent
                    preventStealing: true
                    onClicked: {
                        if (row.modelData.kind === "folder")
                            backend.openFolder(row.modelData.entryId)
                        else
                            backend.currentIndex = row.modelData.requestIndex
                    }
                }
            }
        }
    }

    Column {
        anchors.centerIn: parent
        width: parent.width - 16
        spacing: 8
        visible: root.entries.length === 0

        Label {
            objectName: "emptyFolder"
            width: parent.width
            visible: backend.currentFolderId !== ""
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: qsTr("This folder is empty")
            color: theme.colors.muted
            font.pixelSize: theme.textSize
        }
        Label {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: qsTr("Press Ctrl+N to add a request")
            color: theme.colors.muted
            font.pixelSize: theme.textSize
        }
    }
}
