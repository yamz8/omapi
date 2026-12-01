import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: win
    width: 1180
    height: 800
    minimumWidth: 900
    minimumHeight: 620
    visible: true
    title: {
        if (backend.currentIndex < 0)
            return "Omapi"
        const label = backend.name.length ? backend.name : qsTr("Untitled")
        return label + " — Omapi"
    }
    color: theme.background
    font.pixelSize: theme.textSize

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    property int editorTab: 0
    property int responseTab: 0
    // Set when the split handle is dragged, so a later row does not snap the
    // panes back. Switching tabs clears it: body wants room, a list does not.
    property bool editorSizedByUser: false
    property bool applying: false
    property bool forceQuit: false

    readonly property var methods: ["GET", "POST", "PUT", "PATCH", "DELETE", "HEAD", "OPTIONS"]
    readonly property var authValues: ["none", "bearer", "basic", "apikey", "oauth"]
    readonly property var bodyModes: ["raw", "form", "multipart", "graphql"]
    readonly property var contentTypes: ["", "application/json", "text/plain", "application/xml", "application/x-www-form-urlencoded"]
    readonly property var editorTabs: [qsTr("Params"), qsTr("Headers"), qsTr("Body"), qsTr("Auth"), qsTr("Variables"), qsTr("Checks")]
    readonly property var authLabels: [qsTr("None"), qsTr("Bearer token"), qsTr("Basic"), qsTr("API key"), qsTr("OAuth")]
    readonly property var bodyModeLabels: [qsTr("Raw"), qsTr("Form"), qsTr("Multipart"), qsTr("GraphQL")]
    readonly property var contentLabels: [qsTr("None"), qsTr("JSON"), qsTr("Text"), qsTr("XML"), qsTr("Form")]
    readonly property var checkKinds: ["status", "header", "json"]
    readonly property var checkKindLabels: [qsTr("Status"), qsTr("Header"), qsTr("JSON")]
    readonly property var shortcuts: [
            { keys: "Ctrl+Enter", action: qsTr("Send or cancel") },
            { keys: "Ctrl+N", action: qsTr("New request") },
            { keys: "Ctrl+Shift+N", action: qsTr("New folder") },
            { keys: "Ctrl+D", action: qsTr("Duplicate request") },
            { keys: "Ctrl+Shift+Backspace", action: qsTr("Delete this request") },
            { keys: "Ctrl+S", action: qsTr("Save requests") },
            { keys: "Ctrl+Up / Ctrl+Down", action: qsTr("Previous or next request") },
            { keys: "Ctrl+1 … 6", action: qsTr("Params, headers, body, auth, variables, or checks") },
            { keys: "Ctrl+Shift+Enter", action: qsTr("Run all requests") },
            { keys: "Ctrl+M", action: qsTr("Toggle the mock server") },
            { keys: "Ctrl+Shift+I", action: qsTr("Import a cURL command") },
            { keys: "Ctrl+Shift+O", action: qsTr("Import a Postman collection") },
            { keys: "Ctrl+Shift+P", action: qsTr("Export a Postman collection") },
            { keys: "Ctrl+Shift+K", action: qsTr("Export a Markdown document") },
            { keys: "Ctrl+Shift+E", action: qsTr("Copy the request as cURL, Python, or JavaScript") },
            { keys: "Ctrl+Shift+G", action: qsTr("Focus the environment list") },
            { keys: "Ctrl+Shift+C", action: qsTr("Copy the response") },
            { keys: "Ctrl+Shift+H", action: qsTr("Show or hide history") },
            { keys: "Ctrl+Z", action: qsTr("Undo typing") },
            { keys: "Ctrl+Shift+Z", action: qsTr("Redo typing") },
            { keys: "F1, Ctrl+?", action: qsTr("Show or hide the shortcuts") },
            { keys: "Ctrl+Q, Ctrl+W", action: qsTr("Quit") }
    ]

    readonly property string errorText: {
        const code = backend.errorCode
        if (code === "")
            return ""
        if (code === "no-request")
            return qsTr("Add a request first")
        if (code === "empty-url")
            return qsTr("Enter a URL first")
        if (code === "bad-url")
            return qsTr("The URL needs to start with http:// or https://")
        if (code === "unknown-variable")
            return qsTr("Unknown variable: %1").arg(backend.errorDetail)
        if (code === "empty-token")
            return qsTr("Enter a token first")
        if (code === "empty-username")
            return qsTr("Enter a username first")
        if (code === "empty-key")
            return qsTr("Enter a key name first")
        if (code === "empty-token-url")
            return qsTr("Enter a token URL first")
        if (code === "empty-client")
            return qsTr("Enter a client ID first")
        if (code === "bad-graphql")
            return qsTr("Variables are not JSON: %1").arg(backend.errorDetail)
        if (code === "oauth")
            return qsTr("Could not fetch a token: %1").arg(backend.errorDetail)
        if (code === "mock")
            return qsTr("Could not start the mock server: %1").arg(backend.errorDetail)
        if (code === "curl")
            return qsTr("Could not read that cURL command: %1").arg(backend.errorDetail)
        if (code === "postman")
            return qsTr("Could not read that Postman collection: %1").arg(backend.errorDetail)
        if (code === "export")
            return qsTr("Could not write that file: %1").arg(backend.errorDetail)
        if (code === "timeout")
            return qsTr("Timed out after %1 seconds").arg(backend.timeoutSeconds.toLocaleString(Qt.locale(translator.language), "f", 0))
        if (code === "too-large")
            return qsTr("Response is larger than %1 MB").arg(backend.maxMegabytes.toLocaleString(Qt.locale(translator.language), "f", 0))
        if (code === "network")
            return qsTr("Request failed: %1").arg(backend.errorDetail)
        return ""
    }

    readonly property string responseText: {
        if (!backend.hasResponse || backend.binary)
            return ""
        if (responseTab === 1)
            return backend.responseHeadersText
        if (backend.showPretty && backend.json)
            return backend.prettyBody
        return backend.responseBody
    }

    function methodColor(method, colors) {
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

    function statusColor(code, colors) {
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

    function formatSize(bytes, language) {
        const locale = Qt.locale(language)
        if (bytes < 1024)
            return qsTr("%1 B").arg(bytes.toLocaleString(locale, "f", 0))
        if (bytes < 1048576)
            return qsTr("%1 KB").arg((bytes / 1024).toLocaleString(locale, "f", 1))
        return qsTr("%1 MB").arg((bytes / 1048576).toLocaleString(locale, "f", 1))
    }

    function reloadFields() {
        applying = true
        nameField.text = backend.name
        urlField.text = backend.url
        bodyField.text = backend.body
        graphqlField.text = backend.graphqlVariables
        tokenField.text = backend.token
        userField.text = backend.username
        passField.text = backend.password
        keyNameField.text = backend.apiKeyName
        keyValueField.text = backend.apiKeyValue
        tokenUrlField.text = backend.oauthTokenUrl
        clientIdField.text = backend.oauthClientId
        clientSecretField.text = backend.oauthClientSecret
        scopeField.text = backend.oauthScope
        reloadCombos()
        applying = false
    }

    function reloadCombos() {
        applying = true
        methodBox.currentIndex = Math.max(0, methods.indexOf(backend.method))
        const authIndex = authValues.indexOf(backend.auth)
        authBox.currentIndex = authIndex < 0 ? 0 : authIndex
        const typeIndex = contentTypes.indexOf(backend.contentType)
        contentBox.currentIndex = typeIndex < 0 ? 0 : typeIndex
        const modeIndex = bodyModes.indexOf(backend.bodyMode)
        bodyModeBox.currentIndex = modeIndex < 0 ? 0 : modeIndex
        keyInBox.currentIndex = backend.apiKeyIn === "query" ? 1 : 0
        applying = false
        syncFolderBox()
    }

    function addRequest() {
        backend.addRequest()
    }

    property var folderChoiceIds: [""]
    property var folderChoiceLabels: [qsTr("No folder")]

    function folderPath(id, folders) {
        const byId = {}
        for (let i = 0; i < folders.length; ++i)
            byId[folders[i].id] = folders[i]
        const names = []
        const seen = {}
        let current = id
        while (current && byId[current] && !seen[current]) {
            seen[current] = true
            const name = byId[current].name
            names.unshift(name && name.length ? name : qsTr("Untitled"))
            current = byId[current].parentId || ""
        }
        return names.join(" / ")
    }

    function reloadFolderChoices() {
        const folders = backend.folders
        const ids = [""]
        const labels = [qsTr("No folder")]
        for (let i = 0; i < folders.length; ++i) {
            ids.push(folders[i].id)
            labels.push(folderPath(folders[i].id, folders))
        }
        folderChoiceIds = ids
        folderChoiceLabels = labels
        syncFolderBox()
    }

    function syncFolderBox() {
        if (!folderBox)
            return
        applying = true
        const id = backend.currentRequestFolderId || ""
        const index = folderChoiceIds.indexOf(id)
        folderBox.currentIndex = index < 0 ? 0 : index
        applying = false
    }

    function quit() {
        if (!backend.saveNow())
            quitDialog.open()
        else {
            forceQuit = true
            backend.cancel()
            Qt.quit()
        }
    }

    function copyResponse() {
        backend.copyToClipboard(responseText)
    }

    // A list sizes to its rows. Body and auth ask for room, and the handle can
    // still give them more. Capped so a long list scrolls instead of hiding
    // the response.
    readonly property int editorPreferred: {
        const floor = 72
        const cap = 280
        if (editorTab === 2)
            return 280
        if (editorTab === 3)
            return Math.max(floor, Math.min(cap, authColumn.implicitHeight))
        if (editorTab === 0)
            return Math.max(floor, Math.min(cap, paramsEditor.fittedHeight))
        if (editorTab === 1)
            return Math.max(floor, Math.min(cap, headersEditor.fittedHeight))
        if (editorTab === 4)
            return Math.max(floor, Math.min(cap, variablesNote.implicitHeight + 8 + variablesEditor.fittedHeight))
        // contentHeight is still 0 until the list has laid out, so a check row
        // is reserved up front. Otherwise the second check is clipped.
        const checksBody = backend.checks.length === 0
                           ? checksEmpty.implicitHeight
                           : Math.max(checksList.contentHeight, backend.checks.length * 48)
        const checksFloor = backend.checks.length === 0 ? floor : 220
        return Math.max(checksFloor, Math.min(cap, checksNote.implicitHeight + checksAdd.implicitHeight + checksBody + 24))
    }

    function fitEditor() {
        if (editorSizedByUser)
            return
        editorPane.SplitView.preferredHeight = editorPreferred
    }

    function toggleHistory() {
        if (historyPane.opened)
            historyPane.close()
        else
            historyPane.open()
    }

    // Open into the editor, below the environment bar. Starting at the button
    // cut through that bar and left Add sticking out of the menu.
    function openMenu() {
        const menuWidth = Math.max(appMenu.implicitWidth, 440)
        const menuHeight = Math.max(appMenu.implicitHeight, 360)
        const origin = menuButton.mapToItem(Overlay.overlay, win.rightToLeft ? 0 : menuButton.width, 0)
        const belowBar = environmentBar.mapToItem(Overlay.overlay, 0, environmentBar.height).y + 8
        let x = win.rightToLeft ? origin.x - menuWidth : origin.x
        x = Math.max(8, Math.min(x, Overlay.overlay.width - menuWidth - 8))
        let y = Math.max(menuButton.mapToItem(Overlay.overlay, 0, menuButton.height).y, belowBar)
        if (y + menuHeight > Overlay.overlay.height - 8)
            y = Math.max(8, Overlay.overlay.height - menuHeight - 8)
        appMenu.popup(Overlay.overlay, x, y)
    }

    function runAll() {
        runDialog.open()
        backend.runAll()
    }

    Shortcut { sequence: "Ctrl+Return"; onActivated: backend.sendOrCancel() }
    Shortcut { sequence: "Ctrl+Enter"; onActivated: backend.sendOrCancel() }
    Shortcut { sequence: "Ctrl+N"; onActivated: win.addRequest() }
    Shortcut { sequence: "Ctrl+Shift+N"; onActivated: folderDialog.open() }
    Shortcut { sequence: "Ctrl+D"; onActivated: backend.duplicateRequest() }
    Shortcut { sequence: "Ctrl+Shift+Backspace"; enabled: backend.currentIndex >= 0; onActivated: deleteDialog.open() }
    Shortcut { sequence: "Ctrl+S"; onActivated: backend.saveNow() }
    Shortcut { sequence: "Ctrl+Up"; onActivated: backend.selectPrevious() }
    Shortcut { sequence: "Ctrl+Down"; onActivated: backend.selectNext() }
    Shortcut { sequence: "Ctrl+1"; onActivated: win.editorTab = 0 }
    Shortcut { sequence: "Ctrl+2"; onActivated: win.editorTab = 1 }
    Shortcut { sequence: "Ctrl+3"; onActivated: win.editorTab = 2 }
    Shortcut { sequence: "Ctrl+4"; onActivated: win.editorTab = 3 }
    Shortcut { sequence: "Ctrl+5"; onActivated: win.editorTab = 4 }
    Shortcut { sequence: "Ctrl+6"; onActivated: win.editorTab = 5 }
    Shortcut { sequence: "Ctrl+Shift+Return"; onActivated: win.runAll() }
    Shortcut { sequence: "Ctrl+Shift+Enter"; onActivated: win.runAll() }
    Shortcut { sequence: "Ctrl+M"; onActivated: backend.toggleMock() }
    Shortcut { sequence: "Ctrl+Shift+I"; onActivated: importDialog.open() }
    Shortcut { sequence: "Ctrl+Shift+O"; onActivated: postmanImportDialog.open() }
    Shortcut { sequence: "Ctrl+Shift+P"; onActivated: postmanExportDialog.open() }
    Shortcut { sequence: "Ctrl+Shift+K"; onActivated: docsExportDialog.open() }
    Shortcut { sequence: "Ctrl+Shift+E"; onActivated: exportDialog.open() }
    Shortcut { sequence: "Ctrl+Shift+G"; onActivated: environmentBar.focusEnvironment() }
    Shortcut { sequence: "Ctrl+Shift+C"; onActivated: win.copyResponse() }
    Shortcut { sequence: "Ctrl+Shift+H"; context: Qt.ApplicationShortcut; onActivated: win.toggleHistory() }
    Shortcut { sequence: "F1"; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequence: "Ctrl+?"; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequence: "Ctrl+Q"; onActivated: win.quit() }
    Shortcut { sequence: "Ctrl+W"; onActivated: win.quit() }

    onClosing: function(close) {
        if (forceQuit)
            return
        if (!backend.saveNow()) {
            close.accepted = false
            quitDialog.open()
        } else {
            backend.cancel()
        }
    }

    Connections {
        target: backend
        function onCurrentIndexChanged() { win.reloadFields() }
        function onUrlChanged() {
            if (!urlField.activeFocus && !win.applying)
                urlField.text = backend.url
        }
        function onRequestAdded() { urlField.forceActiveFocus() }
    }

    Connections {
        target: translator
        function onChanged() { Qt.callLater(function() { win.reloadCombos(); win.reloadFolderChoices() }) }
    }

    Component.onCompleted: {
        reloadFields()
        reloadFolderChoices()
        fitEditor()
    }

    onEditorTabChanged: {
        editorSizedByUser = false
        fitEditor()
    }
    onEditorPreferredChanged: fitEditor()

    Connections {
        target: backend
        function onFoldersChanged() { win.reloadFolderChoices() }
    }

    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        RowLayout {
            anchors.fill: parent
            spacing: 0

            Rectangle {
                Layout.preferredWidth: 280
                Layout.fillHeight: true
                color: theme.background

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 12
                    spacing: 8

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 4
                        Button {
                            objectName: "folderUp"
                            visible: backend.currentFolderId !== ""
                            text: qsTr("Up")
                            flat: true
                            font.pixelSize: theme.textSize
                            Material.roundedScale: theme.radius
                            onClicked: backend.folderUp()
                        }
                        Label {
                            text: backend.currentFolderId === ""
                                  ? qsTr("Requests")
                                  : (backend.currentFolderName.length ? backend.currentFolderName : qsTr("Untitled"))
                            font.pixelSize: theme.textSize + 2
                            font.bold: true
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        Button {
                            objectName: "deleteFolderButton"
                            visible: backend.currentFolderId !== ""
                            text: qsTr("Delete folder")
                            flat: true
                            font.pixelSize: theme.textSize
                            Material.roundedScale: theme.radius
                            onClicked: deleteFolderDialog.open()
                        }
                        Item { Layout.fillWidth: true }
                        Button {
                            id: menuButton
                            objectName: "menuButton"
                            text: qsTr("Menu")
                            flat: true
                            font.pixelSize: theme.textSize
                            Material.roundedScale: theme.radius
                            onClicked: win.openMenu()
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        Button {
                            text: qsTr("New")
                            font.pixelSize: theme.textSize
                            Material.roundedScale: theme.radius
                            onClicked: win.addRequest()
                        }
                        Button {
                            objectName: "newFolderButton"
                            text: qsTr("Folder")
                            font.pixelSize: theme.textSize
                            Material.roundedScale: theme.radius
                            onClicked: folderDialog.open()
                        }
                        Button {
                            text: qsTr("Delete")
                            enabled: backend.currentIndex >= 0
                            font.pixelSize: theme.textSize
                            Material.roundedScale: theme.radius
                            onClicked: deleteDialog.open()
                        }
                        Item { Layout.fillWidth: true }
                    }

                    FolderList {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                    }
                }
            }

            Rectangle {
                Layout.preferredWidth: 1
                Layout.fillHeight: true
                color: theme.colors.selection
            }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 0

                EnvironmentBar {
                    id: environmentBar
                    Layout.fillWidth: true
                    Layout.fillHeight: false
                    Layout.leftMargin: 16
                    Layout.rightMargin: 16
                    Layout.topMargin: 16
                    // The variable list must not take the request's height. A
                    // fillHeight child inside it would otherwise grow without a cap.
                    Layout.maximumHeight: environmentBar.implicitHeight
                }

            StackLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                currentIndex: backend.requestCount === 0 ? 0 : 1

                Item {
                    Label {
                        id: emptyHint
                        objectName: "emptyHint"
                        anchors.centerIn: parent
                        width: Math.min(420, parent.width - 64)
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                        text: qsTr("Press Ctrl+N to add a request")
                        color: theme.colors.muted
                        font.pixelSize: theme.textSize + 2
                    }
                    Label {
                        objectName: "emptyError"
                        anchors.top: emptyHint.bottom
                        anchors.topMargin: 16
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: Math.min(420, parent.width - 64)
                        visible: win.errorText !== ""
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                        text: win.errorText
                        color: theme.colors.red
                        font.pixelSize: theme.textSize
                    }
                }

                Item {
                    ColumnLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 16
                        anchors.rightMargin: 16
                        anchors.bottomMargin: 16
                        anchors.topMargin: 8
                        spacing: 8

                        TextField {
                            id: nameField
                            objectName: "nameField"
                            Layout.fillWidth: true
                            placeholderText: qsTr("Name")
                            font.pixelSize: theme.textSize
                            Material.roundedScale: theme.radius
                            selectByMouse: true
                            onTextEdited: if (!win.applying) backend.setName(text)
                            onAccepted: urlField.forceActiveFocus()
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            visible: backend.folderCount > 0
                            Label {
                                text: qsTr("Folder")
                                font.pixelSize: theme.textSize
                            }
                            ComboBox {
                                id: folderBox
                                objectName: "folderBox"
                                Layout.fillWidth: true
                                model: win.folderChoiceLabels
                                font.pixelSize: theme.textSize
                                Material.roundedScale: theme.radius
                                onActivated: {
                                    if (win.applying)
                                        return
                                    const id = win.folderChoiceIds[currentIndex] || ""
                                    if ((backend.currentRequestFolderId || "") !== id)
                                        backend.setRequestFolder(backend.currentRequestId, id)
                                }
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            ComboBox {
                                id: methodBox
                                objectName: "methodBox"
                                model: win.methods
                                Layout.preferredWidth: 132
                                font.pixelSize: theme.textSize
                                Material.roundedScale: theme.radius
                                onActivated: if (!win.applying) backend.setMethod(currentText)
                            }
                            TextField {
                                id: urlField
                                objectName: "urlField"
                                Layout.fillWidth: true
                                placeholderText: qsTr("URL")
                                font.family: "monospace"
                                font.pixelSize: theme.textSize
                                Material.roundedScale: theme.radius
                                selectByMouse: true
                                onTextEdited: if (!win.applying) backend.setUrl(text)
                                onAccepted: backend.sendOrCancel()
                            }
                            TextMetrics {
                                id: sendMetrics
                                text: qsTr("Send")
                                font.pixelSize: theme.textSize
                            }
                            TextMetrics {
                                id: cancelMetrics
                                text: qsTr("Cancel")
                                font.pixelSize: theme.textSize
                            }
                            Button {
                                id: sendButton
                                objectName: "sendButton"
                                text: backend.busy ? qsTr("Cancel") : qsTr("Send")
                                highlighted: !backend.busy
                                font.pixelSize: theme.textSize
                                Material.roundedScale: theme.radius
                                Layout.preferredWidth: Math.max(sendMetrics.width, cancelMetrics.width) + 48
                                onClicked: backend.sendOrCancel()
                                contentItem: Label {
                                    text: sendButton.text
                                    font: sendButton.font
                                    color: sendButton.highlighted ? theme.accentForeground : theme.foreground
                                    horizontalAlignment: Text.AlignHCenter
                                    verticalAlignment: Text.AlignVCenter
                                }
                            }
                            BusyIndicator {
                                running: backend.busy
                                visible: backend.busy
                                Layout.preferredWidth: 28
                                Layout.preferredHeight: 28
                            }
                        }

                        Label {
                            id: errorLabel
                            objectName: "errorLabel"
                            visible: win.errorText !== ""
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            text: win.errorText
                            color: theme.colors.red
                            font.pixelSize: theme.textSize
                        }

                        Flickable {
                            Layout.fillWidth: true
                            Layout.preferredHeight: tabRow.implicitHeight
                            contentWidth: tabRow.implicitWidth
                            contentHeight: tabRow.implicitHeight
                            flickableDirection: Flickable.HorizontalFlick
                            clip: true
                            Row {
                                id: tabRow
                                spacing: 4
                                Repeater {
                                    model: win.editorTabs
                                    delegate: Button {
                                        id: editorTabButton
                                        required property int index
                                        required property string modelData
                                        text: modelData
                                        flat: true
                                        font.pixelSize: theme.textSize
                                        font.bold: win.editorTab === index
                                        Material.roundedScale: theme.radius
                                        onClicked: win.editorTab = index
                                        contentItem: Label {
                                            text: editorTabButton.text
                                            font: editorTabButton.font
                                            color: win.editorTab === index ? theme.accent : theme.colors.muted
                                            horizontalAlignment: Text.AlignHCenter
                                            verticalAlignment: Text.AlignVCenter
                                        }
                                    }
                                }
                            }
                        }

                        // The editor and the response share the leftover height. A list
                        // stays as tall as its rows; drag the handle to give the body more.
                        SplitView {
                            id: editorSplit
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            orientation: Qt.Vertical
                            onResizingChanged: if (resizing) win.editorSizedByUser = true
                            handle: Rectangle {
                                id: splitHandle
                                implicitWidth: editorSplit.width
                                implicitHeight: 12
                                color: "transparent"
                                // A line you can see, and a grip so it reads as a handle
                                // rather than the response border.
                                Rectangle {
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.verticalCenter: parent.verticalCenter
                                    height: splitHandle.SplitHandle.hovered || splitHandle.SplitHandle.pressed ? 3 : 2
                                    color: splitHandle.SplitHandle.hovered || splitHandle.SplitHandle.pressed
                                           ? theme.accent : theme.colors.muted
                                }
                                Rectangle {
                                    anchors.centerIn: parent
                                    width: 36
                                    height: splitHandle.SplitHandle.hovered || splitHandle.SplitHandle.pressed ? 6 : 4
                                    radius: Math.min(2, theme.radius)
                                    color: splitHandle.SplitHandle.hovered || splitHandle.SplitHandle.pressed
                                           ? theme.accent : theme.foreground
                                }
                            }

                        StackLayout {
                            id: editorPane
                            clip: true
                            SplitView.fillWidth: true
                            SplitView.minimumHeight: win.editorTab === 5 && backend.checks.length > 0 ? 200 : 72
                            SplitView.preferredHeight: 120
                            currentIndex: win.editorTab

                            Item {
                                PairEditor {
                                    id: paramsEditor
                                    anchors.fill: parent
                                    pairModel: backend.params
                                    keyPlaceholder: qsTr("Name")
                                    valuePlaceholder: qsTr("Value")
                                }
                            }
                            Item {
                                PairEditor {
                                    id: headersEditor
                                    anchors.fill: parent
                                    pairModel: backend.headers
                                }
                            }
                            Item {
                                ColumnLayout {
                                    anchors.fill: parent
                                    spacing: 8
                                    ComboBox {
                                        id: bodyModeBox
                                        model: win.bodyModeLabels
                                        Layout.preferredWidth: 220
                                        font.pixelSize: theme.textSize
                                        Material.roundedScale: theme.radius
                                        onActivated: if (!win.applying) backend.setBodyMode(win.bodyModes[currentIndex])
                                    }
                                    RowLayout {
                                        visible: backend.bodyMode === "raw"
                                        Layout.fillWidth: true
                                        Label {
                                            text: qsTr("Content type")
                                            font.pixelSize: theme.textSize
                                            color: theme.colors.muted
                                        }
                                        ComboBox {
                                            id: contentBox
                                            objectName: "contentBox"
                                            model: win.contentLabels
                                            Layout.fillWidth: true
                                            font.pixelSize: theme.textSize
                                            Material.roundedScale: theme.radius
                                            onActivated: if (!win.applying) backend.setContentType(win.contentTypes[currentIndex])
                                        }
                                    }
                                    TextArea {
                                        id: bodyField
                                        objectName: "bodyField"
                                        visible: backend.bodyMode === "raw" || backend.bodyMode === "graphql"
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true
                                        placeholderText: backend.bodyMode === "graphql" ? qsTr("Query") : qsTr("Body")
                                        wrapMode: TextEdit.Wrap
                                        font.family: "monospace"
                                        font.pixelSize: theme.textSize
                                        Material.roundedScale: theme.radius
                                        selectByMouse: true
                                        onTextEdited: if (!win.applying) backend.setBody(text)
                                    }
                                    TextField {
                                        id: graphqlField
                                        visible: backend.bodyMode === "graphql"
                                        Layout.fillWidth: true
                                        placeholderText: qsTr("Variables JSON")
                                        font.family: "monospace"
                                        font.pixelSize: theme.textSize
                                        Material.roundedScale: theme.radius
                                        selectByMouse: true
                                        onTextEdited: if (!win.applying) backend.setGraphqlVariables(text)
                                    }
                                    PairEditor {
                                        visible: backend.bodyMode === "form" || backend.bodyMode === "multipart"
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true
                                        pairModel: backend.formFields
                                    }
                                }
                            }
                            Item {
                                ColumnLayout {
                                    id: authColumn
                                    anchors.fill: parent
                                    spacing: 8
                                    ComboBox {
                                        id: authBox
                                        objectName: "authBox"
                                        model: win.authLabels
                                        Layout.preferredWidth: 240
                                        font.pixelSize: theme.textSize
                                        Material.roundedScale: theme.radius
                                        onActivated: if (!win.applying) backend.setAuth(win.authValues[currentIndex])
                                    }
                                    TextField {
                                        id: tokenField
                                        objectName: "tokenField"
                                        visible: backend.auth === "bearer"
                                        Layout.fillWidth: true
                                        placeholderText: qsTr("Token")
                                        font.pixelSize: theme.textSize
                                        Material.roundedScale: theme.radius
                                        selectByMouse: true
                                        echoMode: TextInput.Password
                                        onTextEdited: if (!win.applying) backend.setToken(text)
                                    }
                                    TextField {
                                        id: userField
                                        visible: backend.auth === "basic"
                                        Layout.fillWidth: true
                                        placeholderText: qsTr("Username")
                                        font.pixelSize: theme.textSize
                                        Material.roundedScale: theme.radius
                                        selectByMouse: true
                                        onTextEdited: if (!win.applying) backend.setUsername(text)
                                    }
                                    TextField {
                                        id: passField
                                        visible: backend.auth === "basic"
                                        Layout.fillWidth: true
                                        placeholderText: qsTr("Password")
                                        font.pixelSize: theme.textSize
                                        Material.roundedScale: theme.radius
                                        selectByMouse: true
                                        echoMode: TextInput.Password
                                        onTextEdited: if (!win.applying) backend.setPassword(text)
                                    }
                                    TextField {
                                        id: keyNameField
                                        visible: backend.auth === "apikey"
                                        Layout.fillWidth: true
                                        placeholderText: qsTr("Key name")
                                        font.pixelSize: theme.textSize
                                        Material.roundedScale: theme.radius
                                        selectByMouse: true
                                        onTextEdited: if (!win.applying) backend.setApiKeyName(text)
                                    }
                                    TextField {
                                        id: keyValueField
                                        visible: backend.auth === "apikey"
                                        Layout.fillWidth: true
                                        placeholderText: qsTr("Key value")
                                        font.pixelSize: theme.textSize
                                        Material.roundedScale: theme.radius
                                        selectByMouse: true
                                        echoMode: TextInput.Password
                                        onTextEdited: if (!win.applying) backend.setApiKeyValue(text)
                                    }
                                    ComboBox {
                                        id: keyInBox
                                        visible: backend.auth === "apikey"
                                        model: [qsTr("Header"), qsTr("Query")]
                                        Layout.preferredWidth: 180
                                        font.pixelSize: theme.textSize
                                        Material.roundedScale: theme.radius
                                        onActivated: if (!win.applying) backend.setApiKeyIn(currentIndex === 1 ? "query" : "header")
                                    }
                                    TextField {
                                        id: tokenUrlField
                                        visible: backend.auth === "oauth"
                                        Layout.fillWidth: true
                                        placeholderText: qsTr("Token URL")
                                        font.pixelSize: theme.textSize
                                        Material.roundedScale: theme.radius
                                        selectByMouse: true
                                        onTextEdited: if (!win.applying) backend.setOauthTokenUrl(text)
                                    }
                                    TextField {
                                        id: clientIdField
                                        visible: backend.auth === "oauth"
                                        Layout.fillWidth: true
                                        placeholderText: qsTr("Client ID")
                                        font.pixelSize: theme.textSize
                                        Material.roundedScale: theme.radius
                                        selectByMouse: true
                                        onTextEdited: if (!win.applying) backend.setOauthClientId(text)
                                    }
                                    TextField {
                                        id: clientSecretField
                                        visible: backend.auth === "oauth"
                                        Layout.fillWidth: true
                                        placeholderText: qsTr("Client secret")
                                        font.pixelSize: theme.textSize
                                        Material.roundedScale: theme.radius
                                        selectByMouse: true
                                        echoMode: TextInput.Password
                                        onTextEdited: if (!win.applying) backend.setOauthClientSecret(text)
                                    }
                                    TextField {
                                        id: scopeField
                                        visible: backend.auth === "oauth"
                                        Layout.fillWidth: true
                                        placeholderText: qsTr("Scope")
                                        font.pixelSize: theme.textSize
                                        Material.roundedScale: theme.radius
                                        selectByMouse: true
                                        onTextEdited: if (!win.applying) backend.setOauthScope(text)
                                    }
                                    Button {
                                        visible: backend.auth === "oauth"
                                        text: qsTr("Fetch token")
                                        font.pixelSize: theme.textSize
                                        Material.roundedScale: theme.radius
                                        onClicked: backend.fetchOAuthToken()
                                    }
                                    Label {
                                        visible: backend.auth === "bearer" || backend.auth === "basic" || backend.auth === "oauth"
                                        Layout.fillWidth: true
                                        wrapMode: Text.Wrap
                                        text: qsTr("Sent as an Authorization header, ahead of any Authorization header you added.")
                                        color: theme.colors.muted
                                        font.pixelSize: theme.textSize
                                    }
                                    Label {
                                        visible: backend.auth === "apikey"
                                        Layout.fillWidth: true
                                        wrapMode: Text.Wrap
                                        text: qsTr("Sent as a header or a query parameter, using the name you give.")
                                        color: theme.colors.muted
                                        font.pixelSize: theme.textSize
                                    }
                                }
                            }
                            Item {
                                ColumnLayout {
                                    anchors.fill: parent
                                    spacing: 8
                                    Label {
                                        id: variablesNote
                                        Layout.fillWidth: true
                                        wrapMode: Text.Wrap
                                        text: qsTr("Shared by every request. Write {{name}} in the URL, headers, or body.")
                                        color: theme.colors.muted
                                        font.pixelSize: theme.textSize
                                    }
                                    PairEditor {
                                        id: variablesEditor
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true
                                        pairModel: backend.variables
                                    }
                                }
                            }
                            Item {
                                ColumnLayout {
                                    anchors.fill: parent
                                    spacing: 8
                                    Label {
                                        id: checksNote
                                        Layout.fillWidth: true
                                        wrapMode: Text.Wrap
                                        text: qsTr("Checked after each send.")
                                        color: theme.colors.muted
                                        font.pixelSize: theme.textSize
                                    }
                                    Button {
                                        id: checksAdd
                                        text: qsTr("Add")
                                        flat: true
                                        font.pixelSize: theme.textSize
                                        Material.roundedScale: theme.radius
                                        onClicked: backend.addCheck()
                                    }
                                    Label {
                                        id: checksEmpty
                                        visible: backend.checks.length === 0
                                        text: qsTr("No checks yet")
                                        color: theme.colors.muted
                                        font.pixelSize: theme.textSize
                                    }
                                    ListView {
                                        id: checksList
                                        visible: backend.checks.length > 0
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true
                                        clip: true
                                        spacing: 4
                                        model: backend.checks
                                        delegate: RowLayout {
                                            required property int index
                                            required property string kind
                                            required property string path
                                            required property string expected
                                            width: ListView.view.width
                                            spacing: 6
                                            ComboBox {
                                                model: win.checkKindLabels
                                                currentIndex: Math.max(0, win.checkKinds.indexOf(kind))
                                                Layout.preferredWidth: 120
                                                font.pixelSize: theme.textSize
                                                Material.roundedScale: theme.radius
                                                onActivated: backend.setCheck(index, win.checkKinds[currentIndex], pathField.text, expectedField.text)
                                            }
                                            TextField {
                                                id: pathField
                                                visible: kind !== "status"
                                                Layout.fillWidth: true
                                                placeholderText: qsTr("Path")
                                                font.pixelSize: theme.textSize
                                                Material.roundedScale: theme.radius
                                                text: path
                                                onTextEdited: backend.setCheck(index, kind, text, expectedField.text)
                                            }
                                            TextField {
                                                id: expectedField
                                                Layout.fillWidth: true
                                                placeholderText: qsTr("Expected")
                                                font.pixelSize: theme.textSize
                                                Material.roundedScale: theme.radius
                                                text: expected
                                                onTextEdited: backend.setCheck(index, kind, pathField.text, text)
                                            }
                                            Button {
                                                text: qsTr("Remove")
                                                flat: true
                                                font.pixelSize: theme.textSize
                                                Material.roundedScale: theme.radius
                                                onClicked: backend.removeCheck(index)
                                            }
                                        }
                                    }
                                }
                            }
                        }

                        Rectangle {
                            SplitView.fillWidth: true
                            SplitView.fillHeight: true
                            SplitView.minimumHeight: 140
                            radius: Math.min(4, theme.radius)
                            color: "transparent"
                            border.color: theme.colors.selection
                            border.width: 1

                            ColumnLayout {
                                anchors.fill: parent
                                anchors.margins: 12
                                spacing: 6

                                RowLayout {
                                    Layout.fillWidth: true
                                    Label {
                                        objectName: "responseStatus"
                                        visible: backend.hasResponse
                                        text: backend.status
                                        color: win.statusColor(backend.status, theme.colors)
                                        font.bold: true
                                        font.pixelSize: Math.round(theme.textSize * 1.6)
                                    }
                                    Label {
                                        visible: backend.hasResponse && backend.statusText !== ""
                                        text: backend.statusText
                                        color: theme.colors.muted
                                        font.pixelSize: theme.textSize
                                    }
                                    Label {
                                        visible: backend.checksPassed + backend.checksFailed > 0
                                        text: backend.checksFailed === 0
                                              ? qsTr("%1 checks passed").arg(backend.checksPassed)
                                              : qsTr("Check failed: %1").arg(backend.checkDetail)
                                        color: backend.checksFailed === 0 ? theme.colors.green : theme.colors.red
                                        font.pixelSize: theme.textSize
                                        Layout.fillWidth: true
                                        elide: Text.ElideRight
                                    }
                                    Label {
                                        visible: backend.hasResponse
                                        text: qsTr("%1 ms").arg(backend.elapsedMs.toLocaleString(Qt.locale(translator.language), "f", 0))
                                        font.pixelSize: theme.textSize
                                    }
                                    Label {
                                        visible: backend.hasResponse
                                        text: win.formatSize(backend.sizeBytes, translator.language)
                                        color: theme.colors.muted
                                        font.pixelSize: theme.textSize
                                    }
                                    Item { Layout.fillWidth: true }
                                    Button {
                                        visible: backend.json && win.responseTab === 0
                                        text: backend.showPretty ? qsTr("Raw") : qsTr("Pretty")
                                        flat: true
                                        font.pixelSize: theme.textSize
                                        Material.roundedScale: theme.radius
                                        onClicked: backend.showPretty = !backend.showPretty
                                    }
                                    Button {
                                        objectName: "copyButton"
                                        text: backend.copied ? qsTr("Copied") : qsTr("Copy")
                                        enabled: win.responseText !== ""
                                        flat: true
                                        font.pixelSize: theme.textSize
                                        Material.roundedScale: theme.radius
                                        onClicked: win.copyResponse()
                                    }
                                }

                                Label {
                                    visible: backend.hopsText !== ""
                                    Layout.fillWidth: true
                                    wrapMode: Text.Wrap
                                    text: backend.hopsText
                                    color: theme.colors.muted
                                    font.family: "monospace"
                                    font.pixelSize: Math.max(11, theme.textSize - 1)
                                }
                                Label {
                                    visible: backend.hasResponse && backend.finalUrl !== ""
                                    Layout.fillWidth: true
                                    elide: Text.ElideMiddle
                                    text: backend.finalUrl
                                    color: theme.colors.muted
                                    font.family: "monospace"
                                    font.pixelSize: Math.max(11, theme.textSize - 1)
                                }

                                Row {
                                    visible: backend.hasResponse && !backend.binary
                                    spacing: 4
                                    Button {
                                        id: responseBodyTab
                                        text: qsTr("Body")
                                        flat: true
                                        font.bold: win.responseTab === 0
                                        font.pixelSize: theme.textSize
                                        Material.roundedScale: theme.radius
                                        onClicked: win.responseTab = 0
                                        contentItem: Label {
                                            text: responseBodyTab.text
                                            font: responseBodyTab.font
                                            color: win.responseTab === 0 ? theme.accent : theme.colors.muted
                                            horizontalAlignment: Text.AlignHCenter
                                            verticalAlignment: Text.AlignVCenter
                                        }
                                    }
                                    Button {
                                        id: responseHeadersTab
                                        text: qsTr("Headers")
                                        flat: true
                                        font.bold: win.responseTab === 1
                                        font.pixelSize: theme.textSize
                                        Material.roundedScale: theme.radius
                                        onClicked: win.responseTab = 1
                                        contentItem: Label {
                                            text: responseHeadersTab.text
                                            font: responseHeadersTab.font
                                            color: win.responseTab === 1 ? theme.accent : theme.colors.muted
                                            horizontalAlignment: Text.AlignHCenter
                                            verticalAlignment: Text.AlignVCenter
                                        }
                                    }
                                }

                                Label {
                                    visible: backend.binary
                                    Layout.fillWidth: true
                                    wrapMode: Text.Wrap
                                    text: qsTr("Binary response (%1)").arg(win.formatSize(backend.sizeBytes, translator.language))
                                    font.pixelSize: theme.textSize
                                }
                                Label {
                                    objectName: "responseEmpty"
                                    visible: !backend.hasResponse && !backend.busy
                                    Layout.fillWidth: true
                                    wrapMode: Text.Wrap
                                    text: qsTr("Send a request to see the response")
                                    color: theme.colors.muted
                                    font.pixelSize: theme.textSize
                                }
                                Label {
                                    visible: backend.hasResponse && !backend.binary && win.responseText === ""
                                    Layout.fillWidth: true
                                    text: qsTr("Empty response")
                                    color: theme.colors.muted
                                    font.pixelSize: theme.textSize
                                }

                                Flickable {
                                    id: responseFlick
                                    visible: backend.hasResponse && !backend.binary && win.responseText !== ""
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true
                                    clip: true
                                    contentWidth: Math.max(width, responseBody.implicitWidth)
                                    contentHeight: responseBody.implicitHeight
                                    flickableDirection: Flickable.HorizontalAndVerticalFlick
                                    ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                                    ScrollBar.horizontal: ScrollBar { policy: ScrollBar.AsNeeded }

                                    TextEdit {
                                        id: responseBody
                                        objectName: "responseBody"
                                        width: Math.max(responseFlick.width, implicitWidth)
                                        text: win.responseText
                                        readOnly: true
                                        selectByMouse: true
                                        wrapMode: TextEdit.NoWrap
                                        textFormat: TextEdit.PlainText
                                        color: theme.foreground
                                        font.family: "monospace"
                                        font.pixelSize: theme.textSize
                                        selectionColor: theme.accent
                                        selectedTextColor: theme.accentForeground
                                    }
                                }
                            }
                        }
                        }
                    }
                }
            }
            }

        }

        Label {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: backend.saveFailed ? saveBanner.top : parent.bottom
            anchors.margins: 12
            visible: backend.mockRunning
            wrapMode: Text.Wrap
            text: qsTr("Mocking at %1").arg(backend.mockUrl)
            color: theme.colors.green
            font.pixelSize: theme.textSize
        }
        Label {
            id: saveBanner
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.margins: 12
            visible: backend.saveFailed
            wrapMode: Text.Wrap
            text: qsTr("Requests could not be saved: %1").arg(backend.saveError)
            color: theme.colors.red
            font.pixelSize: theme.textSize
        }
    }

    HistoryPane {
        id: historyPane
        windowWidth: win.width
        windowHeight: win.height
    }

    Popup {
        id: help
        objectName: "help"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 24
        width: Math.min(560, win.width - 64)
        height: Math.min(helpColumn.implicitHeight + topPadding + bottomPadding, win.height - 48)
        Material.roundedScale: theme.radius
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }

        contentItem: Flickable {
            id: helpFlick
            clip: true
            contentWidth: width
            contentHeight: helpColumn.implicitHeight
            boundsBehavior: Flickable.StopAtBounds
            flickableDirection: Flickable.VerticalFlick
            ScrollBar.vertical: ScrollBar {
                id: helpBar
                policy: helpBar.size < 1 ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
                contentItem: Rectangle {
                    implicitWidth: 6
                    radius: 3
                    color: theme.foreground
                    opacity: helpBar.active ? 0.9 : 0.45
                }
            }

            ColumnLayout {
                id: helpColumn
                width: Math.max(0, helpFlick.width - 12)
                spacing: 6
                LayoutMirroring.enabled: win.rightToLeft
                LayoutMirroring.childrenInherit: true

                Label {
                    text: qsTr("Shortcuts")
                    font.bold: true
                    font.pixelSize: theme.textSize + 2
                }
                Repeater {
                    model: win.shortcuts
                    delegate: RowLayout {
                        required property var modelData
                        Layout.fillWidth: true
                        spacing: 16
                        Label {
                            Layout.preferredWidth: 210
                            text: modelData.keys
                            color: theme.accent
                            font.bold: true
                            font.pixelSize: theme.textSize
                            elide: Text.ElideRight
                        }
                        Label {
                            Layout.fillWidth: true
                            text: modelData.action
                            wrapMode: Text.Wrap
                            font.pixelSize: theme.textSize
                        }
                    }
                }
            }
        }
    }

    component ShortcutMenuItem: MenuItem {
        id: item
        property string keys: ""
        font.pixelSize: theme.textSize
        leftPadding: 16
        rightPadding: 16
        contentItem: RowLayout {
            LayoutMirroring.enabled: win.rightToLeft
            spacing: 16
            Label {
                text: item.text
                font: item.font
                color: item.enabled ? theme.foreground : theme.colors.muted
                Layout.fillWidth: true
                elide: Text.ElideRight
            }
            Label {
                text: item.keys
                font: item.font
                color: theme.colors.muted
                visible: item.keys.length > 0
            }
        }
    }

    Menu {
        id: appMenu
        objectName: "appMenu"
        font.pixelSize: theme.textSize
        Material.roundedScale: theme.radius
        background: Rectangle {
            implicitWidth: 440
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }

        ShortcutMenuItem {
            text: qsTr("Import cURL")
            keys: "Ctrl+Shift+I"
            onTriggered: importDialog.open()
        }
        ShortcutMenuItem {
            text: qsTr("Import Postman")
            keys: "Ctrl+Shift+O"
            onTriggered: postmanImportDialog.open()
        }
        MenuSeparator {}
        ShortcutMenuItem {
            text: qsTr("Export Postman")
            keys: "Ctrl+Shift+P"
            onTriggered: postmanExportDialog.open()
        }
        ShortcutMenuItem {
            text: qsTr("Export Markdown")
            keys: "Ctrl+Shift+K"
            onTriggered: docsExportDialog.open()
        }
        ShortcutMenuItem {
            text: qsTr("Copy request as")
            keys: "Ctrl+Shift+E"
            enabled: backend.currentIndex >= 0
            onTriggered: exportDialog.open()
        }
        MenuSeparator {}
        ShortcutMenuItem {
            text: qsTr("History")
            keys: "Ctrl+Shift+H"
            onTriggered: win.toggleHistory()
        }
        ShortcutMenuItem {
            text: qsTr("Run all requests")
            keys: "Ctrl+Shift+Enter"
            enabled: backend.requestCount > 0
            onTriggered: win.runAll()
        }
        ShortcutMenuItem {
            text: backend.mockRunning ? qsTr("Stop mock server") : qsTr("Start mock server")
            keys: "Ctrl+M"
            onTriggered: backend.toggleMock()
        }
        MenuSeparator {}
        ShortcutMenuItem {
            text: qsTr("Shortcuts")
            keys: "F1"
            onTriggered: help.open()
        }
    }

    Dialog {
        id: deleteDialog
        objectName: "deleteDialog"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        title: qsTr("Delete request")
        padding: 24
        standardButtons: Dialog.NoButton
        Material.roundedScale: theme.radius
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }
        onOpened: cancelDelete.forceActiveFocus()
        onAccepted: backend.deleteRequest()

        ColumnLayout {
            implicitWidth: 400
            spacing: 16
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("Delete %1? This cannot be undone.").arg(backend.name.length ? backend.name : qsTr("Untitled"))
                font.pixelSize: theme.textSize
            }
            DialogButtonBox {
                Layout.fillWidth: true
                LayoutMirroring.enabled: win.rightToLeft
                Button {
                    id: cancelDelete
                    text: qsTr("Cancel")
                    DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
                    font.pixelSize: theme.textSize
                    Material.roundedScale: theme.radius
                }
                Button {
                    text: qsTr("Delete")
                    DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
                    font.pixelSize: theme.textSize
                    Material.roundedScale: theme.radius
                }
            }
        }
    }

    Dialog {
        id: quitDialog
        objectName: "quitDialog"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        title: qsTr("Couldn't save")
        padding: 24
        standardButtons: Dialog.NoButton
        Material.roundedScale: theme.radius
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }
        onOpened: stayButton.forceActiveFocus()
        onAccepted: {
            win.forceQuit = true
            backend.cancel()
            Qt.quit()
        }

        ColumnLayout {
            implicitWidth: 420
            spacing: 16
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("Requests could not be saved: %1").arg(backend.saveError)
                font.pixelSize: theme.textSize
            }
            DialogButtonBox {
                Layout.fillWidth: true
                LayoutMirroring.enabled: win.rightToLeft
                Button {
                    id: stayButton
                    text: qsTr("Stay")
                    DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
                    font.pixelSize: theme.textSize
                    Material.roundedScale: theme.radius
                }
                Button {
                    text: qsTr("Quit anyway")
                    DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
                    font.pixelSize: theme.textSize
                    Material.roundedScale: theme.radius
                }
            }
        }
    }

    Dialog {
        id: importDialog
        objectName: "importDialog"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        title: qsTr("Import cURL")
        padding: 24
        standardButtons: Dialog.NoButton
        Material.roundedScale: theme.radius
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }
        onOpened: importField.forceActiveFocus()
        onAccepted: if (backend.importCurlCommand(importField.text)) importField.text = ""

        ColumnLayout {
            implicitWidth: 480
            spacing: 12
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true
            TextArea {
                id: importField
                implicitWidth: 440
                implicitHeight: 120
                placeholderText: qsTr("cURL command")
                wrapMode: TextEdit.Wrap
                font.family: "monospace"
                font.pixelSize: theme.textSize
                Material.roundedScale: theme.radius
                selectByMouse: true
            }
            DialogButtonBox {
                Layout.fillWidth: true
                LayoutMirroring.enabled: win.rightToLeft
                Button {
                    text: qsTr("Cancel")
                    DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
                    font.pixelSize: theme.textSize
                    Material.roundedScale: theme.radius
                }
                Button {
                    text: qsTr("Import")
                    DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
                    font.pixelSize: theme.textSize
                    Material.roundedScale: theme.radius
                }
            }
        }
    }

    Dialog {
        id: exportDialog
        objectName: "exportDialog"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        title: qsTr("Copy request as")
        padding: 24
        standardButtons: Dialog.NoButton
        Material.roundedScale: theme.radius
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }

        ColumnLayout {
            implicitWidth: 360
            spacing: 8
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true
            Button {
                text: qsTr("cURL")
                Layout.fillWidth: true
                font.pixelSize: theme.textSize
                Material.roundedScale: theme.radius
                onClicked: { backend.copyRequestAs("curl"); exportDialog.close() }
            }
            Button {
                text: qsTr("Python")
                Layout.fillWidth: true
                font.pixelSize: theme.textSize
                Material.roundedScale: theme.radius
                onClicked: { backend.copyRequestAs("python"); exportDialog.close() }
            }
            Button {
                text: qsTr("JavaScript")
                Layout.fillWidth: true
                font.pixelSize: theme.textSize
                Material.roundedScale: theme.radius
                onClicked: { backend.copyRequestAs("javascript"); exportDialog.close() }
            }
        }
    }

    Dialog {
        id: runDialog
        objectName: "runDialog"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        title: qsTr("Run")
        padding: 24
        standardButtons: Dialog.NoButton
        Material.roundedScale: theme.radius
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }
        onRejected: backend.stopRun()

        ColumnLayout {
            implicitWidth: 460
            implicitHeight: 280
            spacing: 12
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Label {
                Layout.fillWidth: true
                text: backend.running
                      ? qsTr("Sending…")
                      : qsTr("%1 passed, %2 failed").arg(backend.runPassed).arg(backend.runFailed)
                font.pixelSize: theme.textSize
                wrapMode: Text.Wrap
            }
            ListView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                spacing: 4
                model: backend.runRows
                delegate: RowLayout {
                    required property var modelData
                    width: ListView.view.width
                    spacing: 8
                    Label {
                        text: modelData.method
                        font.bold: true
                        font.pixelSize: theme.textSize
                        color: modelData.passed ? theme.colors.green : theme.colors.red
                        Layout.preferredWidth: 64
                    }
                    Label {
                        text: modelData.name.length ? modelData.name : qsTr("Untitled")
                        Layout.fillWidth: true
                        elide: Text.ElideRight
                        font.pixelSize: theme.textSize
                    }
                    Label {
                        text: modelData.passed ? qsTr("OK") : modelData.summary
                        color: theme.colors.muted
                        font.pixelSize: theme.textSize
                        Layout.preferredWidth: 160
                        elide: Text.ElideRight
                    }
                }
            }
            DialogButtonBox {
                Layout.fillWidth: true
                LayoutMirroring.enabled: win.rightToLeft
                Button {
                    text: qsTr("Close")
                    DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
                    font.pixelSize: theme.textSize
                    Material.roundedScale: theme.radius
                }
            }
        }
    }

    PostmanDialog {
        id: postmanImportDialog
        objectName: "postmanImportDialog"
        title: qsTr("Import Postman")
        placeholder: qsTr("File path")
        acceptText: qsTr("Import")
        note: qsTr("Replaces the saved requests and variables.")
        onAccepted: backend.importPostmanFile(path)
    }

    PostmanDialog {
        id: postmanExportDialog
        objectName: "postmanExportDialog"
        title: qsTr("Export Postman")
        placeholder: qsTr("File path")
        acceptText: qsTr("Export")
        onAccepted: backend.exportPostmanFile(path)
    }

    PostmanDialog {
        id: docsExportDialog
        objectName: "docsExportDialog"
        title: qsTr("Export Markdown")
        placeholder: qsTr("File path")
        acceptText: qsTr("Export")
        onAccepted: backend.exportDocsFile(path)
    }


    Dialog {
        id: folderDialog
        objectName: "folderDialog"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        title: qsTr("New folder")
        padding: 24
        standardButtons: Dialog.NoButton
        Material.roundedScale: theme.radius
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }
        onOpened: {
            folderNameField.text = ""
            folderNameField.forceActiveFocus()
        }
        onAccepted: {
            backend.addFolder(folderNameField.text)
            folderNameField.text = ""
        }

        ColumnLayout {
            implicitWidth: 360
            spacing: 12
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true
            TextField {
                id: folderNameField
                objectName: "folderNameField"
                Layout.fillWidth: true
                placeholderText: qsTr("Name")
                font.pixelSize: theme.textSize
                Material.roundedScale: theme.radius
                selectByMouse: true
                onAccepted: folderDialog.accept()
            }
            DialogButtonBox {
                Layout.fillWidth: true
                LayoutMirroring.enabled: win.rightToLeft
                Button {
                    text: qsTr("Cancel")
                    DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
                    font.pixelSize: theme.textSize
                    Material.roundedScale: theme.radius
                }
                Button {
                    text: qsTr("Add")
                    DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
                    font.pixelSize: theme.textSize
                    Material.roundedScale: theme.radius
                }
            }
        }
    }

    Dialog {
        id: deleteFolderDialog
        objectName: "deleteFolderDialog"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        title: qsTr("Delete folder")
        padding: 24
        standardButtons: Dialog.NoButton
        Material.roundedScale: theme.radius
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }
        onOpened: cancelDeleteFolder.forceActiveFocus()
        onAccepted: backend.deleteFolder(backend.currentFolderId)

        ColumnLayout {
            implicitWidth: 400
            spacing: 16
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("Delete %1? Everything inside moves up a level.").arg(backend.currentFolderName.length ? backend.currentFolderName : qsTr("Untitled"))
                font.pixelSize: theme.textSize
            }
            DialogButtonBox {
                Layout.fillWidth: true
                LayoutMirroring.enabled: win.rightToLeft
                Button {
                    id: cancelDeleteFolder
                    text: qsTr("Cancel")
                    DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
                    font.pixelSize: theme.textSize
                    Material.roundedScale: theme.radius
                }
                Button {
                    text: qsTr("Delete")
                    DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
                    font.pixelSize: theme.textSize
                    Material.roundedScale: theme.radius
                }
            }
        }
    }
}
