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
    property bool applying: false
    property bool forceQuit: false

    readonly property var methods: ["GET", "POST", "PUT", "PATCH", "DELETE", "HEAD", "OPTIONS"]
    readonly property var authValues: ["none", "bearer", "basic"]
    readonly property var contentTypes: ["", "application/json", "text/plain", "application/xml", "application/x-www-form-urlencoded"]
    readonly property var editorTabs: [qsTr("Params"), qsTr("Headers"), qsTr("Body"), qsTr("Auth"), qsTr("Variables")]
    readonly property var authLabels: [qsTr("None"), qsTr("Bearer token"), qsTr("Basic")]
    readonly property var contentLabels: [qsTr("None"), qsTr("JSON"), qsTr("Text"), qsTr("XML"), qsTr("Form")]
    readonly property var shortcuts: [
            { keys: "Ctrl+Enter", action: qsTr("Send or cancel") },
            { keys: "Ctrl+N", action: qsTr("New request") },
            { keys: "Ctrl+D", action: qsTr("Duplicate request") },
            { keys: "Ctrl+Shift+Backspace", action: qsTr("Delete this request") },
            { keys: "Ctrl+S", action: qsTr("Save requests") },
            { keys: "Ctrl+Up / Ctrl+Down", action: qsTr("Previous or next request") },
            { keys: "Ctrl+1 … 5", action: qsTr("Params, headers, body, auth, or variables") },
            { keys: "Ctrl+Shift+C", action: qsTr("Copy the response") },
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
        tokenField.text = backend.token
        userField.text = backend.username
        passField.text = backend.password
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
        applying = false
    }

    function addRequest() {
        backend.addRequest()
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

    Shortcut { sequence: "Ctrl+Return"; onActivated: backend.sendOrCancel() }
    Shortcut { sequence: "Ctrl+Enter"; onActivated: backend.sendOrCancel() }
    Shortcut { sequence: "Ctrl+N"; onActivated: win.addRequest() }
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
    Shortcut { sequence: "Ctrl+Shift+C"; onActivated: win.copyResponse() }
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
        function onChanged() { Qt.callLater(win.reloadCombos) }
    }

    Component.onCompleted: reloadFields()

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

                    Label {
                        text: qsTr("Requests")
                        font.pixelSize: theme.textSize + 2
                        font.bold: true
                        elide: Text.ElideRight
                        Layout.fillWidth: true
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
                            text: qsTr("Delete")
                            enabled: backend.currentIndex >= 0
                            font.pixelSize: theme.textSize
                            Material.roundedScale: theme.radius
                            onClicked: deleteDialog.open()
                        }
                        Item { Layout.fillWidth: true }
                    }

                    ListView {
                        id: requestList
                        objectName: "requestList"
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        spacing: 2
                        model: backend
                        currentIndex: backend.currentIndex
                        boundsBehavior: Flickable.StopAtBounds

                        delegate: Item {
                            id: requestRow
                            required property int index
                            required property string name
                            required property string method
                            width: ListView.view.width
                            height: 40

                            Rectangle {
                                anchors.fill: parent
                                radius: Math.min(4, theme.radius)
                                color: requestRow.index === backend.currentIndex ? theme.colors.selection : "transparent"

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 8
                                    anchors.rightMargin: 8
                                    spacing: 8
                                    Label {
                                        text: requestRow.method
                                        color: win.methodColor(requestRow.method, theme.colors)
                                        font.bold: true
                                        font.pixelSize: Math.max(11, theme.textSize - 1)
                                        Layout.preferredWidth: 68
                                    }
                                    Label {
                                        text: requestRow.name.length ? requestRow.name : qsTr("Untitled")
                                        elide: Text.ElideRight
                                        Layout.fillWidth: true
                                        font.pixelSize: theme.textSize
                                    }
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    preventStealing: true
                                    onClicked: backend.currentIndex = requestRow.index
                                }
                            }
                        }
                    }

                    Label {
                        visible: backend.requestCount === 0
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                        text: qsTr("Press Ctrl+N to add a request")
                        color: theme.colors.muted
                        font.pixelSize: theme.textSize
                    }
                }
            }

            Rectangle {
                Layout.preferredWidth: 1
                Layout.fillHeight: true
                color: theme.colors.selection
            }

            StackLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                currentIndex: backend.requestCount === 0 ? 0 : 1

                Item {
                    Label {
                        objectName: "emptyHint"
                        anchors.centerIn: parent
                        width: Math.min(420, parent.width - 64)
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                        text: qsTr("Press Ctrl+N to add a request")
                        color: theme.colors.muted
                        font.pixelSize: theme.textSize + 2
                    }
                }

                Item {
                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 16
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

                        StackLayout {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 200
                            Layout.maximumHeight: 240
                            currentIndex: win.editorTab

                            Item {
                                PairEditor {
                                    anchors.fill: parent
                                    pairModel: backend.params
                                    keyPlaceholder: qsTr("Name")
                                    valuePlaceholder: qsTr("Value")
                                }
                            }
                            Item {
                                PairEditor {
                                    anchors.fill: parent
                                    pairModel: backend.headers
                                }
                            }
                            Item {
                                ColumnLayout {
                                    anchors.fill: parent
                                    spacing: 8
                                    RowLayout {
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
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true
                                        placeholderText: qsTr("Body")
                                        wrapMode: TextEdit.Wrap
                                        font.family: "monospace"
                                        font.pixelSize: theme.textSize
                                        Material.roundedScale: theme.radius
                                        selectByMouse: true
                                        onTextEdited: if (!win.applying) backend.setBody(text)
                                    }
                                }
                            }
                            Item {
                                ColumnLayout {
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
                                    Label {
                                        visible: backend.auth !== "none"
                                        Layout.fillWidth: true
                                        wrapMode: Text.Wrap
                                        text: qsTr("Sent as an Authorization header, ahead of any Authorization header you added.")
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
                                        Layout.fillWidth: true
                                        wrapMode: Text.Wrap
                                        text: qsTr("Shared by every request. Write {{name}} in the URL, headers, or body.")
                                        color: theme.colors.muted
                                        font.pixelSize: theme.textSize
                                    }
                                    PairEditor {
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true
                                        pairModel: backend.variables
                                    }
                                }
                            }
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            Layout.preferredHeight: 240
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

        Label {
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

    Popup {
        id: help
        objectName: "help"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 24
        width: Math.min(560, win.width - 64)
        Material.roundedScale: theme.radius
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }

        ColumnLayout {
            id: helpColumn
            implicitWidth: Math.min(512, win.width - 112)
            spacing: 10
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
}
