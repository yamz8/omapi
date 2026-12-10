import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import QtQuick.Templates as T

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

    // Secondary text and hairlines come from the foreground, so they read on
    // every theme; a theme's own muted color is often too faint for text.
    readonly property color dim: Qt.alpha(theme.foreground, 0.62)
    readonly property color line: Qt.alpha(theme.foreground, 0.14)
    readonly property int rowHeight: Math.round(theme.textSize * 2.7)

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    property int editorTab: 0
    property int responseTab: 0
    property bool applying: false
    property bool forceQuit: false

    readonly property var methods: ["GET", "POST", "PUT", "PATCH", "DELETE", "HEAD", "OPTIONS"]
    // An imported request may use another method, such as PROPFIND. It is listed while that request is open.
    readonly property var methodChoices: backend.method === "" || methods.indexOf(backend.method) >= 0
                                         ? methods : methods.concat([backend.method])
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

    // An error is a code and a detail, put into words here so it follows the language.
    function errorMessage(code, detail, language) {
        if (code === "")
            return ""
        if (code === "no-request")
            return qsTr("Add a request first")
        if (code === "empty-url")
            return qsTr("Enter a URL first")
        if (code === "bad-url")
            return qsTr("The URL needs to start with http:// or https://")
        if (code === "unknown-variable")
            return qsTr("Unknown variable: %1").arg(detail)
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
            return qsTr("Variables are not JSON: %1").arg(detail)
        if (code === "oauth")
            return qsTr("Could not fetch a token: %1").arg(detail)
        if (code === "mock")
            return qsTr("Could not start the mock server: %1").arg(detail)
        if (code === "curl")
            return qsTr("Could not read that cURL command: %1").arg(detail)
        if (code === "postman")
            return qsTr("Could not read that Postman collection: %1").arg(detail)
        if (code === "picker")
            return qsTr("Could not open the file dialog: %1").arg(detail)
        if (code === "export")
            return qsTr("Could not write that file: %1").arg(detail)
        if (code === "timeout")
            return qsTr("Timed out after %1 seconds").arg(backend.timeoutSeconds.toLocaleString(Qt.locale(translator.language), "f", 0))
        if (code === "too-large")
            return qsTr("Response is larger than %1 MB").arg(backend.maxMegabytes.toLocaleString(Qt.locale(translator.language), "f", 0))
        if (code === "network")
            return qsTr("Request failed: %1").arg(detail)
        return ""
    }
    readonly property string errorText: errorMessage(backend.errorCode, backend.errorDetail, translator.language)

    readonly property string responseText: {
        if (!backend.hasResponse)
            return ""
        if (responseTab === 1)
            return backend.responseHeadersText
        if (backend.binary)
            return ""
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
        return Qt.alpha(theme.foreground, 0.6)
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
        return Qt.alpha(theme.foreground, 0.6)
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
        methodBox.currentIndex = Math.max(0, methodChoices.indexOf(backend.method))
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

    function toggleHistory() {
        if (historyPane.opened)
            historyPane.close()
        else
            historyPane.open()
    }

    function openMenu() {
        appMenu.popup(menuButton, 0, menuButton.height + 4)
    }

    function runAll() {
        runDialog.open()
        backend.runAll()
    }

    // Index 0 is None, then the saved names, matching activeEnvironmentIndex.
    readonly property var environmentChoices: {
        const names = [qsTr("No environment")]
        const stored = backend.environmentNames
        for (let i = 0; i < stored.length; ++i)
            names.push(stored[i].length ? stored[i] : qsTr("Untitled"))
        return names
    }

    function syncEnvironment() {
        applying = true
        environmentBox.currentIndex = backend.activeEnvironmentIndex
        if (!environmentNameField.activeFocus)
            environmentNameField.text = backend.activeEnvironmentName
        applying = false
    }
    onEnvironmentChoicesChanged: Qt.callLater(win.syncEnvironment)

    Shortcut { sequence: "Ctrl+Return"; onActivated: backend.sendOrCancel() }
    Shortcut { sequence: "Ctrl+Enter"; onActivated: backend.sendOrCancel() }
    Shortcut { sequence: "Ctrl+N"; onActivated: win.addRequest() }
    Shortcut { sequence: "Ctrl+Shift+N"; onActivated: folderDialog.open() }
    Shortcut { sequence: "Ctrl+D"; onActivated: backend.duplicateRequest() }
    Shortcut { sequence: "Ctrl+Shift+Backspace"; enabled: backend.currentIndex >= 0; onActivated: deleteDialog.open() }
    Shortcut { sequence: "Ctrl+S"; onActivated: backend.saveNow() }
    Shortcut { sequence: "Ctrl+Up"; onActivated: tree.step(-1) }
    Shortcut { sequence: "Ctrl+Down"; onActivated: tree.step(1) }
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
    Shortcut { sequence: "Ctrl+Shift+O"; onActivated: backend.chooseFile("import-postman") }
    Shortcut { sequence: "Ctrl+Shift+P"; onActivated: backend.chooseFile("export-postman") }
    Shortcut { sequence: "Ctrl+Shift+K"; onActivated: backend.chooseFile("export-docs") }
    Shortcut { sequence: "Ctrl+Shift+E"; enabled: backend.currentIndex >= 0; onActivated: exportDialog.open() }
    Shortcut { sequence: "Ctrl+Shift+G"; onActivated: environmentBox.forceActiveFocus() }
    Shortcut { sequence: "Ctrl+Shift+C"; onActivated: win.copyResponse() }
    Shortcut { sequence: "Ctrl+Shift+H"; onActivated: win.toggleHistory() }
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
        function onFoldersChanged() { win.reloadFolderChoices() }
        function onEnvironmentsChanged() { Qt.callLater(win.syncEnvironment) }
    }

    Connections {
        target: translator
        function onChanged() {
            Qt.callLater(function() {
                win.reloadCombos()
                win.reloadFolderChoices()
                win.syncEnvironment()
            })
        }
    }

    // JSON is colored in the body you write and the one that comes back.
    property var requestColors: null
    property var responseColors: null
    Binding { target: win.requestColors; property: "colors"; value: theme.colors; when: win.requestColors !== null }
    Binding {
        target: win.requestColors
        property: "active"
        value: backend.bodyMode === "raw" && backend.contentType === "application/json"
        when: win.requestColors !== null
    }
    Binding { target: win.responseColors; property: "colors"; value: theme.colors; when: win.responseColors !== null }
    Binding {
        target: win.responseColors
        property: "active"
        value: backend.json && win.responseTab === 0
        when: win.responseColors !== null
    }

    Component.onCompleted: {
        reloadFields()
        reloadFolderChoices()
        syncEnvironment()
        requestColors = backend.highlighter(bodyField.textDocument)
        responseColors = backend.highlighter(responseBody.textDocument)
    }

    // A tab along the top of a pane: the open one is underlined.
    component TabChip: T.AbstractButton {
        id: chip
        property bool active: false
        implicitHeight: win.rowHeight
        implicitWidth: Math.ceil(chipLabel.implicitWidth) + 20
        hoverEnabled: true
        contentItem: Text {
            id: chipLabel
            text: chip.text
            font.pixelSize: theme.textSize
            font.weight: Font.Medium
            color: chip.active || chip.hovered || chip.visualFocus ? theme.foreground : win.dim
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
        background: Item {
            Rectangle {
                anchors.bottom: parent.bottom
                anchors.horizontalCenter: parent.horizontalCenter
                width: parent.width - 16
                height: 2
                radius: 1
                color: theme.accent
                visible: chip.active
            }
        }
    }

    // A caption beside its field in a form.
    component FormLabel: Label {
        color: win.dim
        // Every form's labels share one column, so the fields do not shift
        // from one kind of auth to the next.
        Layout.minimumWidth: formLabelMetrics.width
        Layout.alignment: Qt.AlignVCenter
    }

    TextMetrics {
        id: formLabelMetrics
        font.pixelSize: theme.textSize
        text: [qsTr("Client secret"), qsTr("Token URL"), qsTr("Username"), qsTr("Password"), qsTr("Key name"), qsTr("Key value")]
              .reduce((longest, label) => label.length > longest.length ? label : longest, "")
    }

    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        RowLayout {
            anchors.fill: parent
            spacing: 0

            Rectangle {
                Layout.preferredWidth: 264
                Layout.fillHeight: true
                color: Qt.alpha(theme.foreground, 0.03)

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 10
                    spacing: 8

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Label {
                            text: qsTr("Requests")
                            font.bold: true
                            leftPadding: 6
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                        Btn {
                            quiet: true
                            text: qsTr("New")
                            leftPadding: 8
                            rightPadding: 8
                            onClicked: win.addRequest()
                        }
                        Btn {
                            objectName: "newFolderButton"
                            quiet: true
                            text: qsTr("Folder")
                            leftPadding: 8
                            rightPadding: 8
                            onClicked: folderDialog.open()
                        }
                        Btn {
                            id: menuButton
                            objectName: "menuButton"
                            quiet: true
                            leftPadding: 0
                            rightPadding: 0
                            Accessible.name: qsTr("Menu")
                            onClicked: win.openMenu()
                            contentItem: Item {
                                implicitWidth: 16
                                Row {
                                    anchors.centerIn: parent
                                    spacing: 3
                                    Repeater {
                                        model: 3
                                        Rectangle { width: 3; height: 3; radius: 1.5; color: theme.foreground }
                                    }
                                }
                            }
                        }
                    }

                    RequestTree {
                        id: tree
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        onDeleteRequestAsked: deleteDialog.open()
                        onDeleteFolderAsked: deleteFolderDialog.open()
                    }

                    RowLayout {
                        visible: backend.mockRunning
                        Layout.fillWidth: true
                        Layout.leftMargin: 6
                        spacing: 8
                        Rectangle {
                            implicitWidth: 8
                            implicitHeight: 8
                            radius: 4
                            color: theme.colors.green
                        }
                        Label {
                            Layout.fillWidth: true
                            wrapMode: Text.WrapAnywhere
                            text: qsTr("Mocking at %1").arg(backend.mockUrl)
                            color: win.dim
                            font.pixelSize: Math.max(11, theme.textSize - 1)
                        }
                    }
                }
            }

            Rectangle {
                Layout.preferredWidth: 1
                Layout.fillHeight: true
                color: win.line
            }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 0

            StackLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                currentIndex: backend.requestCount === 0 ? 0 : 1

                Item {
                    ColumnLayout {
                        anchors.centerIn: parent
                        width: Math.min(420, parent.width - 64)
                        spacing: 12
                        Label {
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                            text: "Omapi"
                            font.bold: true
                            font.pixelSize: theme.textSize + 10
                        }
                        Label {
                            id: emptyHint
                            objectName: "emptyHint"
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.Wrap
                            text: qsTr("Press Ctrl+N to add a request")
                            color: win.dim
                            font.pixelSize: theme.textSize + 1
                        }
                        Label {
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.Wrap
                            text: qsTr("Ctrl+Shift+I imports a cURL command, and F1 lists every shortcut.")
                            color: win.dim
                        }
                        Label {
                            objectName: "emptyError"
                            Layout.fillWidth: true
                            visible: win.errorText !== ""
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.Wrap
                            text: win.errorText
                            color: theme.colors.red
                        }
                    }
                }

                Item {
                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 14
                        anchors.topMargin: 10
                        spacing: 10

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            Field {
                                id: nameField
                                objectName: "nameField"
                                plain: true
                                Layout.fillWidth: true
                                leftPadding: 6
                                placeholderText: qsTr("Name")
                                font.pixelSize: theme.textSize + 2
                                font.bold: true
                                onTextEdited: if (!win.applying) backend.setName(text)
                                onAccepted: urlField.forceActiveFocus()
                            }
                            Pick {
                                id: folderBox
                                objectName: "folderBox"
                                visible: backend.folderCount > 0
                                Layout.preferredWidth: 170
                                model: win.folderChoiceLabels
                                textColor: win.dim
                                Accessible.name: qsTr("Folder")
                                onActivated: {
                                    if (win.applying)
                                        return
                                    const id = win.folderChoiceIds[currentIndex] || ""
                                    if ((backend.currentRequestFolderId || "") !== id)
                                        backend.setRequestFolder(backend.currentRequestId, id)
                                }
                            }
                            Pick {
                                id: environmentBox
                                objectName: "environmentBox"
                                Layout.preferredWidth: 170
                                model: win.environmentChoices
                                textColor: backend.activeEnvironmentIndex > 0 ? theme.foreground : win.dim
                                Accessible.name: qsTr("Environment")
                                onActivated: if (!win.applying) backend.activeEnvironmentIndex = currentIndex
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            Pick {
                                id: methodBox
                                objectName: "methodBox"
                                model: win.methodChoices
                                onModelChanged: win.reloadCombos()
                                strong: true
                                textColor: win.methodColor(backend.method, theme.colors)
                                Layout.preferredWidth: Math.round(theme.textSize * 8.6)
                                onActivated: if (!win.applying) backend.setMethod(currentText)
                            }
                            Field {
                                id: urlField
                                objectName: "urlField"
                                Layout.fillWidth: true
                                placeholderText: qsTr("URL")
                                font.family: "monospace"
                                onTextEdited: if (!win.applying) backend.setUrl(text)
                                onAccepted: backend.sendOrCancel()
                            }
                            TextMetrics {
                                id: sendMetrics
                                text: qsTr("Send")
                                font.pixelSize: theme.textSize
                                font.bold: true
                            }
                            TextMetrics {
                                id: cancelMetrics
                                text: qsTr("Cancel")
                                font.pixelSize: theme.textSize
                                font.bold: true
                            }
                            Btn {
                                id: sendButton
                                objectName: "sendButton"
                                text: backend.busy ? qsTr("Cancel") : qsTr("Send")
                                primary: !backend.busy
                                font.bold: true
                                Layout.preferredWidth: Math.ceil(Math.max(sendMetrics.width, cancelMetrics.width)) + 44
                                onClicked: backend.sendOrCancel()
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
                        }

                        // The editor and the response share the height that is left.
                        // Drag the line between them to give either one more.
                        SplitView {
                            id: editorSplit
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            orientation: Qt.Vertical
                            handle: Item {
                                id: splitHandle
                                implicitWidth: editorSplit.width
                                implicitHeight: 13
                                readonly property bool lit: SplitHandle.hovered || SplitHandle.pressed
                                Rectangle {
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.verticalCenter: parent.verticalCenter
                                    height: 1
                                    color: splitHandle.lit ? theme.accent : win.line
                                }
                                Rectangle {
                                    anchors.centerIn: parent
                                    width: 36
                                    height: 3
                                    radius: 1.5
                                    color: splitHandle.lit ? theme.accent : Qt.alpha(theme.foreground, 0.35)
                                }
                            }

                        ColumnLayout {
                            SplitView.fillWidth: true
                            SplitView.minimumHeight: win.rowHeight * 3
                            SplitView.preferredHeight: Math.round(editorSplit.height * 0.42)
                            spacing: 8

                            Flickable {
                                Layout.fillWidth: true
                                Layout.preferredHeight: tabRow.implicitHeight
                                contentWidth: tabRow.implicitWidth
                                contentHeight: tabRow.implicitHeight
                                flickableDirection: Flickable.HorizontalFlick
                                boundsBehavior: Flickable.StopAtBounds
                                clip: true
                                Row {
                                    id: tabRow
                                    Repeater {
                                        model: win.editorTabs
                                        delegate: TabChip {
                                            required property int index
                                            required property string modelData
                                            text: modelData
                                            active: win.editorTab === index
                                            onClicked: win.editorTab = index
                                        }
                                    }
                                }
                            }

                        StackLayout {
                            id: editorPane
                            clip: true
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            Layout.bottomMargin: 4
                            currentIndex: win.editorTab

                            PairEditor {
                                id: paramsEditor
                                pairModel: backend.params
                            }
                            PairEditor {
                                id: headersEditor
                                pairModel: backend.headers
                            }
                            ColumnLayout {
                                spacing: 8
                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 8
                                    Pick {
                                        id: bodyModeBox
                                        model: win.bodyModeLabels
                                        Layout.preferredWidth: 150
                                        onActivated: if (!win.applying) backend.setBodyMode(win.bodyModes[currentIndex])
                                    }
                                    FormLabel {
                                        visible: backend.bodyMode === "raw"
                                        text: qsTr("Content type")
                                        Layout.leftMargin: 8
                                    }
                                    Pick {
                                        id: contentBox
                                        objectName: "contentBox"
                                        visible: backend.bodyMode === "raw"
                                        model: win.contentLabels
                                        Layout.preferredWidth: 150
                                        onActivated: if (!win.applying) backend.setContentType(win.contentTypes[currentIndex])
                                    }
                                    Item { Layout.fillWidth: true }
                                }
                                Area {
                                    id: bodyField
                                    objectName: "bodyField"
                                    visible: backend.bodyMode === "raw" || backend.bodyMode === "graphql"
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true
                                    placeholderText: backend.bodyMode === "graphql" ? qsTr("Query") : qsTr("Body")
                                    onTextEdited: if (!win.applying) backend.setBody(text)
                                }
                                Area {
                                    id: graphqlField
                                    visible: backend.bodyMode === "graphql"
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: Math.round(theme.textSize * 6.5)
                                    placeholderText: qsTr("Variables JSON")
                                    onTextEdited: if (!win.applying) backend.setGraphqlVariables(text)
                                }
                                PairEditor {
                                    visible: backend.bodyMode === "form" || backend.bodyMode === "multipart"
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true
                                    pairModel: backend.formFields
                                }
                            }
                            Flickable {
                                id: authFlick
                                clip: true
                                contentWidth: width
                                contentHeight: authGrid.implicitHeight
                                boundsBehavior: Flickable.StopAtBounds
                                flickableDirection: Flickable.VerticalFlick
                                T.ScrollBar.vertical: ThinBar {}

                                GridLayout {
                                    id: authGrid
                                    width: Math.min(authFlick.width - 10, 640)
                                    columns: 2
                                    columnSpacing: 12
                                    rowSpacing: 6

                                    FormLabel { text: qsTr("Auth") }
                                    Pick {
                                        id: authBox
                                        objectName: "authBox"
                                        model: win.authLabels
                                        Layout.preferredWidth: 200
                                        onActivated: if (!win.applying) backend.setAuth(win.authValues[currentIndex])
                                    }

                                    Item { visible: backend.auth === "none"; implicitWidth: 1; implicitHeight: 1 }
                                    Label {
                                        visible: backend.auth === "none"
                                        Layout.fillWidth: true
                                        wrapMode: Text.Wrap
                                        text: qsTr("Nothing is added to this request. A header you write yourself is still sent.")
                                        color: win.dim
                                    }

                                    FormLabel { visible: tokenField.visible; text: qsTr("Token") }
                                    Field {
                                        id: tokenField
                                        objectName: "tokenField"
                                        visible: backend.auth === "bearer"
                                        Layout.fillWidth: true
                                        echoMode: TextInput.Password
                                        onTextEdited: if (!win.applying) backend.setToken(text)
                                    }

                                    FormLabel { visible: userField.visible; text: qsTr("Username") }
                                    Field {
                                        id: userField
                                        visible: backend.auth === "basic"
                                        Layout.fillWidth: true
                                        onTextEdited: if (!win.applying) backend.setUsername(text)
                                    }
                                    FormLabel { visible: passField.visible; text: qsTr("Password") }
                                    Field {
                                        id: passField
                                        visible: backend.auth === "basic"
                                        Layout.fillWidth: true
                                        echoMode: TextInput.Password
                                        onTextEdited: if (!win.applying) backend.setPassword(text)
                                    }

                                    FormLabel { visible: keyNameField.visible; text: qsTr("Key name") }
                                    Field {
                                        id: keyNameField
                                        visible: backend.auth === "apikey"
                                        Layout.fillWidth: true
                                        onTextEdited: if (!win.applying) backend.setApiKeyName(text)
                                    }
                                    FormLabel { visible: keyValueField.visible; text: qsTr("Key value") }
                                    Field {
                                        id: keyValueField
                                        visible: backend.auth === "apikey"
                                        Layout.fillWidth: true
                                        echoMode: TextInput.Password
                                        onTextEdited: if (!win.applying) backend.setApiKeyValue(text)
                                    }
                                    FormLabel { visible: keyInBox.visible; text: qsTr("Sent in") }
                                    Pick {
                                        id: keyInBox
                                        visible: backend.auth === "apikey"
                                        model: [qsTr("Header"), qsTr("Query")]
                                        Layout.preferredWidth: 200
                                        onActivated: if (!win.applying) backend.setApiKeyIn(currentIndex === 1 ? "query" : "header")
                                    }

                                    FormLabel { visible: tokenUrlField.visible; text: qsTr("Token URL") }
                                    Field {
                                        id: tokenUrlField
                                        visible: backend.auth === "oauth"
                                        Layout.fillWidth: true
                                        font.family: "monospace"
                                        onTextEdited: if (!win.applying) backend.setOauthTokenUrl(text)
                                    }
                                    FormLabel { visible: clientIdField.visible; text: qsTr("Client ID") }
                                    Field {
                                        id: clientIdField
                                        visible: backend.auth === "oauth"
                                        Layout.fillWidth: true
                                        onTextEdited: if (!win.applying) backend.setOauthClientId(text)
                                    }
                                    FormLabel { visible: clientSecretField.visible; text: qsTr("Client secret") }
                                    Field {
                                        id: clientSecretField
                                        visible: backend.auth === "oauth"
                                        Layout.fillWidth: true
                                        echoMode: TextInput.Password
                                        onTextEdited: if (!win.applying) backend.setOauthClientSecret(text)
                                    }
                                    FormLabel { visible: scopeField.visible; text: qsTr("Scope") }
                                    Field {
                                        id: scopeField
                                        visible: backend.auth === "oauth"
                                        Layout.fillWidth: true
                                        onTextEdited: if (!win.applying) backend.setOauthScope(text)
                                    }
                                    Item { visible: fetchButton.visible; implicitWidth: 1; implicitHeight: 1 }
                                    Btn {
                                        id: fetchButton
                                        visible: backend.auth === "oauth"
                                        text: qsTr("Fetch token")
                                        onClicked: backend.fetchOAuthToken()
                                    }

                                    Label {
                                        visible: backend.auth !== "none"
                                        Layout.columnSpan: 2
                                        Layout.fillWidth: true
                                        Layout.topMargin: 4
                                        wrapMode: Text.Wrap
                                        text: backend.auth === "apikey"
                                              ? qsTr("Sent as a header or a query parameter, using the name you give.")
                                              : qsTr("Sent as an Authorization header, ahead of any Authorization header you added.")
                                        color: win.dim
                                    }
                                }
                            }
                            RowLayout {
                                spacing: 16
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true
                                    Layout.preferredWidth: 100
                                    spacing: 8
                                    Label {
                                        id: variablesNote
                                        Layout.fillWidth: true
                                        Layout.minimumHeight: win.rowHeight
                                        verticalAlignment: Text.AlignVCenter
                                        wrapMode: Text.Wrap
                                        text: qsTr("Shared by every request. Write {{name}} in the URL, headers, or body.")
                                        color: win.dim
                                    }
                                    PairEditor {
                                        id: variablesEditor
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true
                                        pairModel: backend.variables
                                    }
                                }
                                Rectangle {
                                    Layout.fillHeight: true
                                    Layout.preferredWidth: 1
                                    color: win.line
                                }
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true
                                    Layout.preferredWidth: 100
                                    spacing: 8
                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 6
                                        Field {
                                            id: environmentNameField
                                            objectName: "environmentNameField"
                                            visible: backend.activeEnvironmentIndex > 0
                                            Layout.fillWidth: true
                                            placeholderText: qsTr("Environment name")
                                            font.bold: true
                                            onTextEdited: if (!win.applying) backend.activeEnvironmentName = text
                                        }
                                        Label {
                                            visible: backend.activeEnvironmentIndex <= 0
                                            Layout.fillWidth: true
                                            wrapMode: Text.Wrap
                                            text: qsTr("An environment overrides these on the next send.")
                                            color: win.dim
                                        }
                                        Btn {
                                            visible: backend.activeEnvironmentIndex > 0
                                            quiet: true
                                            text: qsTr("Remove")
                                            onClicked: backend.removeActiveEnvironment()
                                        }
                                        Btn {
                                            objectName: "addEnvironmentButton"
                                            text: qsTr("New environment")
                                            onClicked: backend.addEnvironment()
                                        }
                                    }
                                    PairEditor {
                                        visible: backend.activeEnvironmentIndex > 0
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true
                                        pairModel: backend.environmentVariables
                                    }
                                    Item {
                                        visible: backend.activeEnvironmentIndex <= 0
                                        Layout.fillHeight: true
                                    }
                                }
                            }
                            ColumnLayout {
                                spacing: 8
                                Label {
                                    id: checksNote
                                    Layout.fillWidth: true
                                    wrapMode: Text.Wrap
                                    text: qsTr("Checked after each send.")
                                    color: win.dim
                                }
                                ListView {
                                    id: checksList
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true
                                    clip: true
                                    spacing: 6
                                    model: backend.checks
                                    boundsBehavior: Flickable.StopAtBounds
                                    T.ScrollBar.vertical: ThinBar {}
                                    delegate: RowLayout {
                                        id: checkRow
                                        required property int index
                                        required property var modelData
                                        // Its own copy: picking a kind does not reload the list, which would drop what is being typed.
                                        property string kind: modelData.kind
                                        width: ListView.view.width - 10
                                        spacing: 6
                                        Pick {
                                            model: win.checkKindLabels
                                            currentIndex: Math.max(0, win.checkKinds.indexOf(checkRow.kind))
                                            Layout.preferredWidth: 120
                                            onActivated: {
                                                checkRow.kind = win.checkKinds[currentIndex]
                                                backend.setCheck(checkRow.index, checkRow.kind, pathField.text, expectedField.text)
                                            }
                                        }
                                        Field {
                                            id: pathField
                                            visible: checkRow.kind !== "status"
                                            Layout.fillWidth: true
                                            Layout.preferredWidth: 100
                                            placeholderText: checkRow.kind === "header" ? qsTr("Name") : qsTr("Path")
                                            font.family: "monospace"
                                            Component.onCompleted: text = checkRow.modelData.path
                                            onTextEdited: backend.setCheck(checkRow.index, checkRow.kind, text, expectedField.text)
                                        }
                                        Field {
                                            id: expectedField
                                            Layout.fillWidth: true
                                            Layout.preferredWidth: 100
                                            placeholderText: qsTr("Expected")
                                            font.family: "monospace"
                                            Component.onCompleted: text = checkRow.modelData.expected
                                            onTextEdited: backend.setCheck(checkRow.index, checkRow.kind, pathField.text, text)
                                        }
                                        Btn {
                                            quiet: true
                                            text: "×"
                                            font.pixelSize: theme.textSize + 4
                                            leftPadding: 0
                                            rightPadding: 0
                                            tint: win.dim
                                            Accessible.name: qsTr("Remove")
                                            onClicked: backend.removeCheck(checkRow.index)
                                        }
                                    }
                                    footer: Item {
                                        width: ListView.view.width
                                        height: checksAdd.implicitHeight + (checksList.count > 0 ? checksList.spacing : 0)
                                        Btn {
                                            id: checksAdd
                                            anchors.bottom: parent.bottom
                                            quiet: checksList.count > 0
                                            text: qsTr("Add")
                                            onClicked: backend.addCheck()
                                        }
                                    }
                                }
                            }
                        }
                        }

                        ColumnLayout {
                            SplitView.fillWidth: true
                            SplitView.fillHeight: true
                            SplitView.minimumHeight: win.rowHeight * 4
                            spacing: 6

                            RowLayout {
                                Layout.fillWidth: true
                                Layout.topMargin: 2
                                spacing: 8
                                Rectangle {
                                    visible: backend.hasResponse
                                    implicitWidth: statusRow.implicitWidth + 16
                                    implicitHeight: win.rowHeight - 6
                                    radius: Math.min(6, theme.radius)
                                    color: Qt.alpha(win.statusColor(backend.status, theme.colors), 0.16)
                                    Row {
                                        id: statusRow
                                        anchors.centerIn: parent
                                        spacing: 6
                                        Label {
                                            objectName: "responseStatus"
                                            text: backend.status
                                            color: win.statusColor(backend.status, theme.colors)
                                            font.bold: true
                                        }
                                        Label {
                                            visible: backend.statusText !== ""
                                            text: backend.statusText
                                            color: win.statusColor(backend.status, theme.colors)
                                        }
                                    }
                                }
                                Label {
                                    visible: backend.hasResponse
                                    text: qsTr("%1 ms").arg(backend.elapsedMs.toLocaleString(Qt.locale(translator.language), "f", 0))
                                    color: win.dim
                                }
                                Label {
                                    visible: backend.hasResponse
                                    text: win.formatSize(backend.sizeBytes, translator.language)
                                    color: win.dim
                                }
                                Label {
                                    visible: !backend.hasResponse
                                    text: qsTr("Response")
                                    font.bold: true
                                    leftPadding: 2
                                }
                                Label {
                                    visible: backend.checksPassed + backend.checksFailed > 0
                                    text: backend.checksFailed === 0
                                          ? qsTr("%1 checks passed").arg(backend.checksPassed)
                                          : qsTr("Check failed: %1").arg(backend.checkDetail)
                                    color: backend.checksFailed === 0 ? theme.colors.green : theme.colors.red
                                    Layout.fillWidth: true
                                    elide: Text.ElideRight
                                }
                                Item { Layout.fillWidth: true }
                                Row {
                                    visible: backend.hasResponse
                                    TabChip {
                                        text: qsTr("Body")
                                        active: win.responseTab === 0
                                        onClicked: win.responseTab = 0
                                    }
                                    TabChip {
                                        text: qsTr("Headers")
                                        active: win.responseTab === 1
                                        onClicked: win.responseTab = 1
                                    }
                                }
                                Btn {
                                    visible: backend.json && win.responseTab === 0
                                    quiet: true
                                    text: backend.showPretty ? qsTr("Raw") : qsTr("Pretty")
                                    onClicked: backend.showPretty = !backend.showPretty
                                }
                                Btn {
                                    objectName: "copyButton"
                                    visible: backend.hasResponse
                                    text: backend.copied ? qsTr("Copied") : qsTr("Copy")
                                    // Wide enough for either word, so the row does not shift when it changes.
                                    Layout.minimumWidth: Math.ceil(copyMetrics.width) + leftPadding + rightPadding
                                    TextMetrics {
                                        id: copyMetrics
                                        font.pixelSize: theme.textSize
                                        text: qsTr("Copied").length > qsTr("Copy").length ? qsTr("Copied") : qsTr("Copy")
                                    }
                                    enabled: win.responseText !== ""
                                    onClicked: win.copyResponse()
                                }
                            }

                            Label {
                                visible: backend.hopsText !== ""
                                Layout.fillWidth: true
                                wrapMode: Text.Wrap
                                text: backend.hopsText
                                color: win.dim
                                font.family: "monospace"
                                font.pixelSize: Math.max(11, theme.textSize - 1)
                            }

                            Rectangle {
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                radius: Math.min(6, theme.radius)
                                color: Qt.alpha(theme.foreground, 0.03)
                                border.width: 1
                                border.color: win.line

                                ColumnLayout {
                                    anchors.centerIn: parent
                                    width: parent.width - 48
                                    spacing: 6
                                    visible: !responseFlick.visible
                                    BusyIndicator {
                                        visible: backend.busy
                                        running: backend.busy
                                        Layout.alignment: Qt.AlignHCenter
                                        Layout.preferredWidth: 32
                                        Layout.preferredHeight: 32
                                    }
                                    Label {
                                        visible: backend.binary && win.responseTab === 0 && !backend.busy
                                        Layout.fillWidth: true
                                        horizontalAlignment: Text.AlignHCenter
                                        wrapMode: Text.Wrap
                                        text: qsTr("Binary response (%1)").arg(win.formatSize(backend.sizeBytes, translator.language))
                                    }
                                    Label {
                                        objectName: "responseEmpty"
                                        visible: !backend.hasResponse && !backend.busy
                                        Layout.fillWidth: true
                                        horizontalAlignment: Text.AlignHCenter
                                        wrapMode: Text.Wrap
                                        text: qsTr("Send a request to see the response")
                                        color: win.dim
                                    }
                                    Label {
                                        visible: !backend.hasResponse && !backend.busy
                                        Layout.fillWidth: true
                                        horizontalAlignment: Text.AlignHCenter
                                        text: "Ctrl+Enter"
                                        color: Qt.alpha(theme.foreground, 0.4)
                                        font.family: "monospace"
                                    }
                                    Label {
                                        visible: backend.hasResponse && !(backend.binary && win.responseTab === 0) && win.responseText === "" && !backend.busy
                                        Layout.fillWidth: true
                                        horizontalAlignment: Text.AlignHCenter
                                        text: qsTr("Empty response")
                                        color: win.dim
                                    }
                                }

                                Flickable {
                                    id: responseFlick
                                    visible: backend.hasResponse && win.responseText !== ""
                                    anchors.fill: parent
                                    anchors.margins: 1
                                    clip: true
                                    contentWidth: Math.max(width, responseBody.implicitWidth)
                                    contentHeight: responseBody.implicitHeight
                                    boundsBehavior: Flickable.StopAtBounds
                                    flickableDirection: Flickable.HorizontalAndVerticalFlick
                                    T.ScrollBar.vertical: ThinBar {}
                                    T.ScrollBar.horizontal: ThinBar {}

                                    TextEdit {
                                        id: responseBody
                                        objectName: "responseBody"
                                        width: Math.max(responseFlick.width, implicitWidth)
                                        padding: 12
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

                Label {
                    id: saveBanner
                    objectName: "saveBanner"
                    visible: backend.saveFailed
                    Layout.fillWidth: true
                    padding: 10
                    wrapMode: Text.Wrap
                    text: qsTr("Requests could not be saved: %1").arg(backend.saveError)
                    color: theme.colors.red
                    background: Rectangle { color: Qt.alpha(theme.colors.red, 0.12) }
                }
            }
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
        background: Rectangle {
            color: theme.background
            border.width: 1
            border.color: Qt.alpha(theme.foreground, 0.2)
            radius: theme.radius
        }
        Overlay.modal: Rectangle {
            color: Qt.rgba(0, 0, 0, theme.light ? 0.3 : 0.55)
        }

        contentItem: Flickable {
            id: helpFlick
            clip: true
            contentWidth: width
            contentHeight: helpColumn.implicitHeight
            boundsBehavior: Flickable.StopAtBounds
            flickableDirection: Flickable.VerticalFlick
            T.ScrollBar.vertical: ThinBar {}

            ColumnLayout {
                id: helpColumn
                width: Math.max(0, helpFlick.width - 12)
                spacing: 7
                LayoutMirroring.enabled: win.rightToLeft
                LayoutMirroring.childrenInherit: true

                Label {
                    text: qsTr("Shortcuts")
                    font.bold: true
                    font.pixelSize: theme.textSize + 2
                    Layout.bottomMargin: 6
                }
                Repeater {
                    model: win.shortcuts
                    delegate: RowLayout {
                        required property var modelData
                        Layout.fillWidth: true
                        spacing: 16
                        Label {
                            Layout.preferredWidth: 190
                            text: modelData.keys
                            color: theme.accent
                            font.family: "monospace"
                            elide: Text.ElideRight
                        }
                        Label {
                            Layout.fillWidth: true
                            text: modelData.action
                            wrapMode: Text.Wrap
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
        leftPadding: 14
        rightPadding: 14
        implicitHeight: win.rowHeight
        contentItem: RowLayout {
            LayoutMirroring.enabled: win.rightToLeft
            spacing: 24
            Label {
                text: item.text
                font: item.font
                color: theme.foreground
                opacity: item.enabled ? 1 : 0.4
                Layout.fillWidth: true
                elide: Text.ElideRight
            }
            Label {
                text: item.keys
                font.pixelSize: Math.max(11, theme.textSize - 1)
                font.family: "monospace"
                color: win.dim
                visible: item.keys.length > 0
            }
        }
        background: Rectangle {
            implicitWidth: 300
            radius: Math.min(4, theme.radius)
            color: item.highlighted ? Qt.alpha(theme.foreground, 0.10) : "transparent"
        }
    }

    Menu {
        id: appMenu
        objectName: "appMenu"
        font.pixelSize: theme.textSize
        padding: 4
        Material.roundedScale: theme.radius
        Material.elevation: 6
        background: Rectangle {
            implicitWidth: 300
            color: theme.background
            border.width: 1
            border.color: Qt.alpha(theme.foreground, 0.2)
            radius: Math.min(8, theme.radius)
        }

        ShortcutMenuItem {
            text: qsTr("Import cURL")
            keys: "Ctrl+Shift+I"
            onTriggered: importDialog.open()
        }
        ShortcutMenuItem {
            text: qsTr("Import Postman")
            keys: "Ctrl+Shift+O"
            onTriggered: backend.chooseFile("import-postman")
        }
        MenuSeparator {}
        ShortcutMenuItem {
            text: qsTr("Export Postman")
            keys: "Ctrl+Shift+P"
            onTriggered: backend.chooseFile("export-postman")
        }
        ShortcutMenuItem {
            text: qsTr("Export Markdown")
            keys: "Ctrl+Shift+K"
            onTriggered: backend.chooseFile("export-docs")
        }
        ShortcutMenuItem {
            text: qsTr("Copy request as")
            keys: "Ctrl+Shift+E"
            enabled: backend.currentIndex >= 0
            onTriggered: exportDialog.open()
        }
        ShortcutMenuItem {
            text: qsTr("Duplicate request")
            keys: "Ctrl+D"
            enabled: backend.currentIndex >= 0
            onTriggered: backend.duplicateRequest()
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

    // The buttons along the bottom of a sheet: the one that loses nothing
    // first, the one that acts on the accent.
    component SheetButtons: RowLayout {
        id: buttons
        property string rejectText: qsTr("Cancel")
        property string acceptText: ""
        property bool danger: false
        property alias rejectButton: rejectButton
        signal accepted()
        signal rejected()
        Layout.fillWidth: true
        Layout.topMargin: 4
        spacing: 8
        Item { Layout.fillWidth: true }
        Btn {
            id: rejectButton
            text: buttons.rejectText
            onClicked: buttons.rejected()
            Keys.onReturnPressed: buttons.rejected()
            Keys.onEnterPressed: buttons.rejected()
        }
        Btn {
            visible: buttons.acceptText !== ""
            primary: true
            danger: buttons.danger
            text: buttons.acceptText
            onClicked: buttons.accepted()
        }
    }

    Sheet {
        id: deleteDialog
        objectName: "deleteDialog"
        title: qsTr("Delete request")
        onOpened: cancelDelete.rejectButton.forceActiveFocus()
        onAccepted: backend.deleteRequest()

        ColumnLayout {
            spacing: 16
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true
            Label {
                Layout.fillWidth: true
                Layout.preferredWidth: 400
                wrapMode: Text.Wrap
                text: qsTr("Delete %1? This cannot be undone.").arg(backend.name.length ? backend.name : qsTr("Untitled"))
            }
            SheetButtons {
                id: cancelDelete
                acceptText: qsTr("Delete")
                danger: true
                onAccepted: deleteDialog.accept()
                onRejected: deleteDialog.reject()
            }
        }
    }

    Sheet {
        id: quitDialog
        objectName: "quitDialog"
        title: qsTr("Couldn't save")
        onOpened: stayButtons.rejectButton.forceActiveFocus()
        onAccepted: {
            win.forceQuit = true
            backend.cancel()
            Qt.quit()
        }

        ColumnLayout {
            spacing: 16
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true
            Label {
                Layout.fillWidth: true
                Layout.preferredWidth: 420
                wrapMode: Text.Wrap
                text: qsTr("Requests could not be saved: %1").arg(backend.saveError)
            }
            SheetButtons {
                id: stayButtons
                rejectText: qsTr("Stay")
                acceptText: qsTr("Quit anyway")
                onAccepted: quitDialog.accept()
                onRejected: quitDialog.reject()
            }
        }
    }

    Sheet {
        id: importDialog
        objectName: "importDialog"
        title: qsTr("Import cURL")
        // A command that cannot be read stays in the box, with what was wrong under it.
        property string problem: ""
        onAboutToShow: problem = ""
        onOpened: importField.forceActiveFocus()
        function tryImport() {
            if (backend.importCurlCommand(importField.text)) {
                importField.text = ""
                accept()
            } else {
                problem = win.errorText
            }
        }

        ColumnLayout {
            spacing: 12
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true
            Area {
                id: importField
                Layout.fillWidth: true
                Layout.preferredWidth: 520
                implicitHeight: 160
                placeholderText: qsTr("cURL command")
            }
            Label {
                visible: importDialog.problem !== ""
                Layout.fillWidth: true
                text: importDialog.problem
                color: theme.colors.red
                wrapMode: Text.Wrap
            }
            SheetButtons {
                acceptText: qsTr("Import")
                onAccepted: importDialog.tryImport()
                onRejected: importDialog.reject()
            }
        }
    }

    Sheet {
        id: exportDialog
        objectName: "exportDialog"
        title: qsTr("Copy request as")

        ColumnLayout {
            spacing: 8
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true
            Repeater {
                model: [
                    { kind: "curl", label: qsTr("cURL") },
                    { kind: "python", label: qsTr("Python") },
                    { kind: "javascript", label: qsTr("JavaScript") }
                ]
                delegate: Btn {
                    required property var modelData
                    text: modelData.label
                    Layout.fillWidth: true
                    Layout.preferredWidth: 300
                    onClicked: {
                        backend.copyRequestAs(modelData.kind)
                        exportDialog.close()
                    }
                }
            }
        }
    }

    Sheet {
        id: runDialog
        objectName: "runDialog"
        title: qsTr("Run")
        onRejected: backend.stopRun()

        ColumnLayout {
            spacing: 12
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Label {
                Layout.fillWidth: true
                Layout.preferredWidth: 480
                text: backend.running
                      ? qsTr("Sending…")
                      : qsTr("%1 passed, %2 failed").arg(backend.runPassed).arg(backend.runFailed)
                color: backend.running ? win.dim : backend.runFailed > 0 ? theme.colors.red : theme.colors.green
                wrapMode: Text.Wrap
            }
            ListView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredHeight: 240
                clip: true
                spacing: 2
                model: backend.runRows
                boundsBehavior: Flickable.StopAtBounds
                T.ScrollBar.vertical: ThinBar {}
                delegate: RowLayout {
                    required property var modelData
                    width: ListView.view.width - 10
                    height: win.rowHeight - 6
                    spacing: 8
                    Rectangle {
                        implicitWidth: 8
                        implicitHeight: 8
                        radius: 4
                        color: modelData.passed ? theme.colors.green : theme.colors.red
                    }
                    Label {
                        text: modelData.method
                        font.bold: true
                        font.pixelSize: Math.max(10, theme.textSize - 2)
                        color: win.methodColor(modelData.method, theme.colors)
                        Layout.preferredWidth: 56
                    }
                    Label {
                        text: modelData.name.length ? modelData.name : qsTr("Untitled")
                        Layout.fillWidth: true
                        elide: Text.ElideRight
                    }
                    Label {
                        // A row has little room, and its red dot already says it failed.
                        text: modelData.passed ? qsTr("OK")
                              : modelData.code === "network" ? modelData.detail
                              : (win.errorMessage(modelData.code, modelData.detail, translator.language) || modelData.summary)
                        color: modelData.passed ? win.dim : theme.colors.red
                        Layout.maximumWidth: 260
                        elide: Text.ElideRight
                    }
                }
            }
            SheetButtons {
                rejectText: qsTr("Close")
                onRejected: runDialog.reject()
            }
        }
    }

    Sheet {
        id: folderDialog
        objectName: "folderDialog"
        title: qsTr("New folder")
        onOpened: {
            folderNameField.text = ""
            folderNameField.forceActiveFocus()
        }
        onAccepted: {
            backend.addFolder(folderNameField.text)
            folderNameField.text = ""
        }

        ColumnLayout {
            spacing: 12
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true
            Field {
                id: folderNameField
                objectName: "folderNameField"
                Layout.fillWidth: true
                Layout.preferredWidth: 360
                placeholderText: qsTr("Name")
                onAccepted: folderDialog.accept()
            }
            SheetButtons {
                acceptText: qsTr("Add")
                onAccepted: folderDialog.accept()
                onRejected: folderDialog.reject()
            }
        }
    }

    Sheet {
        id: deleteFolderDialog
        objectName: "deleteFolderDialog"
        title: qsTr("Delete folder")
        onOpened: cancelDeleteFolder.rejectButton.forceActiveFocus()
        onAccepted: backend.deleteFolder(backend.currentFolderId)

        ColumnLayout {
            spacing: 16
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true
            Label {
                Layout.fillWidth: true
                Layout.preferredWidth: 400
                wrapMode: Text.Wrap
                text: qsTr("Delete %1? Everything inside moves up a level.").arg(backend.currentFolderName.length ? backend.currentFolderName : qsTr("Untitled"))
            }
            SheetButtons {
                id: cancelDeleteFolder
                acceptText: qsTr("Delete")
                danger: true
                onAccepted: deleteFolderDialog.accept()
                onRejected: deleteFolderDialog.reject()
            }
        }
    }
}
