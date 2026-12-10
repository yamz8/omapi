import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T

// Every folder and request, as a tree. A folder folds on a click, and the
// folder you last touched is where a new request or folder goes.
Item {
    id: root

    signal deleteRequestAsked()
    signal deleteFolderAsked()

    // Folded folder ids. Replaced, never changed in place, so the list follows.
    property var folded: ({})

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
        return Qt.alpha(theme.foreground, 0.6)
    }

    readonly property var entries: {
        const folders = backend.folders
        const requests = backend.requestSummaries
        const hidden = root.folded
        const known = {}
        for (let i = 0; i < folders.length; ++i)
            known[folders[i].id] = true
        // A parent that no longer exists must not hide what was inside it.
        const home = function(id) { return id && known[id] ? id : "" }
        const rows = []
        const seen = {}
        const walk = function(parent, depth) {
            for (let i = 0; i < folders.length; ++i) {
                const folder = folders[i]
                if (home(folder.parentId) !== parent || seen[folder.id])
                    continue
                seen[folder.id] = true
                const open = !hidden[folder.id]
                rows.push({ kind: "folder", entryId: folder.id, name: folder.name || "", method: "",
                            requestIndex: -1, depth: depth, open: open })
                if (open)
                    walk(folder.id, depth + 1)
            }
            for (let i = 0; i < requests.length; ++i) {
                const request = requests[i]
                if (home(request.folderId) !== parent)
                    continue
                rows.push({ kind: "request", entryId: home(request.folderId), name: request.name || "",
                            method: request.method || "", requestIndex: request.index, depth: depth, open: false })
            }
        }
        walk("", 0)
        return rows
    }

    function toggle(id) {
        const next = {}
        for (const key in folded)
            next[key] = folded[key]
        if (next[id])
            delete next[id]
        else
            next[id] = true
        folded = next
    }

    // The request above or below the selected one, among the rows showing.
    function step(by) {
        const shown = []
        for (let i = 0; i < entries.length; ++i)
            if (entries[i].kind === "request")
                shown.push(entries[i])
        if (shown.length === 0)
            return
        let at = -1
        for (let i = 0; i < shown.length; ++i)
            if (shown[i].requestIndex === backend.currentIndex)
                at = i
        const next = at < 0 ? 0 : Math.max(0, Math.min(shown.length - 1, at + by))
        backend.openFolder(shown[next].entryId)
        backend.currentIndex = shown[next].requestIndex
    }

    // A new array resets the view, so put it back where it was.
    property real keptY: 0
    onEntriesChanged: {
        const y = keptY
        Qt.callLater(function() { list.contentY = Math.max(0, Math.min(y, list.contentHeight - list.height)) })
    }

    ListView {
        id: list
        objectName: "requestList"
        anchors.fill: parent
        clip: true
        spacing: 1
        model: root.entries
        boundsBehavior: Flickable.StopAtBounds
        T.ScrollBar.vertical: ThinBar {}
        onContentYChanged: if (moving || dragging || flicking) root.keptY = contentY
        onMovementEnded: root.keptY = contentY

        delegate: Item {
            id: row
            required property int index
            required property var modelData
            readonly property bool isFolder: modelData.kind === "folder"
            readonly property bool current: !isFolder && modelData.requestIndex === backend.currentIndex
            objectName: isFolder ? "folderRow" : "requestRow"
            width: ListView.view.width
            height: Math.round(theme.textSize * 2.5)

            Rectangle {
                anchors.fill: parent
                radius: Math.min(6, theme.radius)
                color: row.current ? theme.colors.selection
                     : hover.hovered ? Qt.alpha(theme.foreground, 0.06) : "transparent"
            }
            HoverHandler { id: hover }
            MouseArea {
                anchors.fill: parent
                preventStealing: true
                onClicked: {
                    if (row.isFolder) {
                        backend.openFolder(row.modelData.entryId)
                        root.toggle(row.modelData.entryId)
                    } else {
                        backend.openFolder(row.modelData.entryId)
                        backend.currentIndex = row.modelData.requestIndex
                    }
                }
            }
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 8 + row.modelData.depth * 14
                anchors.rightMargin: 4
                spacing: 8

                Chevron {
                    visible: row.isFolder
                    open: row.modelData.open
                    color: Qt.alpha(theme.foreground, 0.6)
                    Layout.alignment: Qt.AlignVCenter
                }
                Text {
                    visible: !row.isFolder
                    text: row.modelData.method === "DELETE" ? "DEL" : row.modelData.method === "OPTIONS" ? "OPT" : row.modelData.method
                    color: root.methodColor(row.modelData.method)
                    font.bold: true
                    font.pixelSize: Math.max(10, theme.textSize - 2)
                    Layout.preferredWidth: Math.round(theme.textSize * 3.2)
                    elide: Text.ElideRight
                }
                Text {
                    text: row.modelData.name.length ? row.modelData.name : qsTr("Untitled")
                    color: row.modelData.name.length ? theme.foreground : Qt.alpha(theme.foreground, 0.6)
                    opacity: row.isFolder || row.current ? 1 : 0.86
                    font.pixelSize: theme.textSize
                    font.bold: row.isFolder
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
                Btn {
                    visible: hover.hovered
                    quiet: true
                    text: "×"
                    font.pixelSize: theme.textSize + 3
                    leftPadding: 0
                    rightPadding: 0
                    implicitHeight: row.height - 6
                    tint: Qt.alpha(theme.foreground, 0.6)
                    Accessible.name: row.isFolder ? qsTr("Delete folder") : qsTr("Delete request")
                    onClicked: {
                        backend.openFolder(row.modelData.entryId)
                        if (row.isFolder) {
                            root.deleteFolderAsked()
                        } else {
                            backend.currentIndex = row.modelData.requestIndex
                            root.deleteRequestAsked()
                        }
                    }
                }
            }
        }
    }

    Text {
        anchors.centerIn: parent
        width: parent.width - 24
        visible: root.entries.length === 0
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
        text: qsTr("Press Ctrl+N to add a request")
        color: Qt.alpha(theme.foreground, 0.5)
        font.pixelSize: theme.textSize
    }
}
