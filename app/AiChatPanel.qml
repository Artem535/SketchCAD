import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Dialogs
import QtQuick.Layouts
import SketchCAD.Plugins 1.0

// One AI chat for the whole application (ai-chat.adoc, ai-coordinator.adoc).
// When the common coordinator is available, every request goes to it and it
// switches workspace / delegates to the house or part agent. The old
// workspace-based fallback remains for builds without the coordinator. The
// history is a single ListModel and survives workspace switches.
Rectangle {
    id: pane
    objectName: "aiPanel"
    property var theme: null
    property bool open: false
    property bool partSync: false
    property bool housePending: false
    property string imagePath: ""
    property string imageHint: ""
    property string lastPartConversation: ""
    signal closeRequested()

    readonly property bool dark: theme ? theme.dark : false
    readonly property color inkC: theme ? theme.ink : "#1c2b3a"
    readonly property color mutedC: theme ? theme.muted : "#5d7083"
    readonly property color surfaceC: theme ? theme.surface : "#ffffff"
    readonly property color lineC: theme ? theme.line : "#d6dfe8"
    readonly property color errC: theme ? theme.err : "#b3261e"
    readonly property color primaryC: theme ? theme.primary : "#1668c0"
    readonly property color onPrimaryC: theme ? theme.onPrimary : "#ffffff"
    readonly property bool partAvailable: typeof ai !== "undefined"
    readonly property bool houseAvailable: typeof house !== "undefined"
    readonly property bool coordinatorAvailable: typeof coordinator !== "undefined"
    readonly property string contextId: PluginRegistry.active_workspace
    readonly property bool houseContext: contextId === "house" ||
                                         contextId === "render"
    readonly property string contextLabel: coordinatorAvailable
                                           ? qsTr("Агент")
                                           : (houseContext ? qsTr("Дом")
                                                           : qsTr("Деталь"))
    readonly property bool busy: coordinatorAvailable
                                 ? coordinator.running
                                 : ((partAvailable && ai.running) ||
                                    (houseAvailable && house.ai_running))

    visible: open
    z: 20
    width: Math.min(420, Math.max(300, parent.width - 360))
    anchors {
        right: parent.right
        top: parent.top
        bottom: parent.bottom
        margins: 8
    }
    radius: 12
    color: surfaceC
    border.color: lineC

    function messagesArray() {
        const result = []
        for (let i = 0; i < chatMessages.count; ++i) {
            const row = chatMessages.get(i)
            result.push({"role": row.who, "text": row.body})
        }
        return result
    }

    function appendMessage(role, text) {
        if (text.length === 0) return
        chatMessages.append({"who": role, "body": text})
        aiConversation.positionViewAtEnd()
    }

    function syncPartConversation() {
        if (!partAvailable) return
        const source = ai.conversation
        const json = JSON.stringify(source)
        if (json === lastPartConversation) return
        lastPartConversation = json
        chatMessages.clear()
        for (const row of source)
            chatMessages.append({"who": row.role, "body": row.text})
        aiConversation.positionViewAtEnd()
    }

    function handleCoordinatorFinished(generation, ok, error, text) {
        if (!pane.coordinatorAvailable) return
        let reply = text
        if (!ok && error.length > 0) reply = error
        if (reply.length > 0) appendMessage("assistant", reply)
    }

    function handlePartChanged() {
        if (pane.coordinatorAvailable) return
        if (!partSync) return
        syncPartConversation()
        if (!ai.running) partSync = false
    }

    function handleHouseChanged() {
        if (pane.coordinatorAvailable) return
        if (!housePending || !houseAvailable || house.ai_running) return
        housePending = false
        let reply = house.ai_error
        if (reply.length === 0) reply = house.ai_text
        if (reply.length === 0) reply = house.ai_status
        appendMessage("assistant", reply)
    }

    function clearChat() {
        if (busy) return
        chatMessages.clear()
        lastPartConversation = ""
        partSync = false
        housePending = false
        if (pane.coordinatorAvailable) {
            coordinator.clear()
        } else {
            if (partAvailable) ai.clear_conversation()
            if (houseAvailable && house.ai_running) house.cancel_ai()
        }
        aiGoal.text = ""
        imagePath = ""
        imageHint = ""
    }

    function sendMessage() {
        if (busy) return
        const text = aiGoal.text.trim()
        if (text.length === 0) return
        const image = imagePath
        if (pane.coordinatorAvailable) {
            const history = messagesArray()
            coordinator.set_conversation(history)
            coordinator.set_workspace(PluginRegistry.active_workspace)
            appendMessage("user", text)
            coordinator.run(text, image)
        } else if (houseContext) {
            if (!houseAvailable) return
            appendMessage("user", text)
            housePending = true
            house.plan_ai(text, image)
        } else {
            if (!partAvailable) return
            const history = messagesArray()
            partSync = true
            ai.set_conversation(history)
            appendMessage("user", text)
            ai.run(text, image)
            if (!ai.running) partSync = false
        }
        aiGoal.text = ""
        imagePath = ""
        imageHint = ""
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 16
        spacing: 8

        RowLayout {
            Layout.fillWidth: true
            Label {
                objectName: "aiContext"
                text: qsTr("AI-чат · ") + pane.contextLabel
                color: pane.inkC
                font.pixelSize: 20
                font.weight: Font.Medium
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                elide: Text.ElideRight
            }
            Button {
                objectName: "aiNewChat"
                text: qsTr("Новый")
                Layout.minimumWidth: 0
                enabled: !pane.busy
                onClicked: pane.clearChat()
            }
            Button {
                objectName: "aiClose"
                text: qsTr("Закрыть")
                Layout.minimumWidth: 0
                onClicked: pane.closeRequested()
            }
        }

        Label {
            text: pane.coordinatorAvailable
                  ? qsTr("Опишите задачу: дом, деталь, сцена или переключение вкладки.")
                  : (pane.houseContext
                     ? qsTr("Опишите фасад или приложите фото. Параметры применятся сразу.")
                     : qsTr("Опишите деталь или изменение. Модель покажет предпросмотр до применения."))
            color: pane.mutedC
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
            Layout.minimumWidth: 0
        }

        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 120
            Connections {
                target: typeof ai !== "undefined" ? ai : null
                function onStreamingTextChanged() {
                    aiConversation.positionViewAtEnd()
                }
            }
            Connections {
                target: typeof house !== "undefined" ? house : null
                function onChanged() {
                    if (pane.houseContext && pane.houseAvailable &&
                            house.ai_running)
                        Qt.callLater(aiConversation.positionViewAtEnd)
                }
            }
            Connections {
                target: pane.coordinatorAvailable ? coordinator : null
                function onWorkspaceRequested(workspace) {
                    PluginRegistry.active_workspace = workspace
                }
                function onFinished(generation, ok, error, text) {
                    pane.handleCoordinatorFinished(generation, ok, error, text)
                }
                function onChanged() {
                    if (coordinator.running)
                        Qt.callLater(aiConversation.positionViewAtEnd)
                }
            }
            ListView {
                id: aiConversation
                objectName: "aiConversation"
                anchors.fill: parent
                clip: true
                spacing: 8
                model: chatMessages
                onCountChanged: positionViewAtEnd()
                footer: Label {
                    objectName: "aiStreaming"
                    width: ListView.view.width
                    visible: pane.coordinatorAvailable
                             ? (coordinator.running &&
                                coordinator.streaming_text.length > 0)
                             : ((!pane.houseContext && pane.partAvailable &&
                                 ai.streamingText.length > 0) ||
                                (pane.houseContext && pane.houseAvailable &&
                                 house.ai_running && house.ai_text.length > 0))
                    text: pane.coordinatorAvailable
                          ? (coordinator.running
                             ? coordinator.streaming_text : "")
                          : (pane.houseContext
                             ? (pane.houseAvailable && house.ai_running
                                ? house.ai_text : "")
                             : (pane.partAvailable && !pane.houseContext
                                ? ai.streamingText : ""))
                    color: pane.mutedC
                    font.pixelSize: 12
                    wrapMode: Text.WordWrap
                }
                delegate: Rectangle {
                    width: Math.min(ListView.view.width * 0.88,
                                    Math.max(80, messageText.implicitWidth + 24))
                    height: messageText.implicitHeight + 16
                    x: model.who === "user" ? ListView.view.width - width : 0
                    radius: 12
                    color: model.who === "user" ? pane.primaryC
                                                : pane.surfaceC
                    border.color: model.who === "user" ? pane.primaryC
                                                       : pane.lineC
                    Label {
                        id: messageText
                        anchors.centerIn: parent
                        width: parent.width - 20
                        text: model.body
                        color: model.who === "user" ? pane.onPrimaryC
                                                    : pane.inkC
                        wrapMode: Text.WordWrap
                        font.pixelSize: 13
                    }
                }
            }
            Label {
                visible: aiConversation.count === 0
                anchors.centerIn: parent
                width: parent.width - 24
                horizontalAlignment: Text.AlignHCenter
                text: pane.coordinatorAvailable
                      ? qsTr("Начните диалог: дом, деталь, сцена или новая вкладка.")
                      : (pane.houseContext
                         ? qsTr("Начните диалог: опишите фасад или приложите фото.")
                         : qsTr("Начните диалог: опишите деталь или попросите изменить текущую."))
                color: pane.mutedC
                wrapMode: Text.WordWrap
            }
        }

        Label {
            objectName: "aiStatus"
            visible: text.length > 0
            text: pane.coordinatorAvailable
                  ? coordinator.status
                  : (pane.houseContext
                     ? (pane.houseAvailable ? house.ai_status : "")
                     : (pane.partAvailable ? ai.status : ""))
            color: pane.mutedC
            font.pixelSize: 12
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
            Layout.minimumWidth: 0
        }
        Label {
            objectName: "aiError"
            visible: text.length > 0
            text: pane.coordinatorAvailable
                  ? coordinator.error
                  : (pane.houseContext
                     ? (pane.houseAvailable ? house.ai_error : "")
                     : (pane.partAvailable ? ai.error : ""))
            color: pane.errC
            font.pixelSize: 12
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
            Layout.minimumWidth: 0
        }
        Image {
            objectName: "coordinatorPhoto"
            visible: pane.coordinatorAvailable
                     ? coordinator.photo_url.length > 0
                     : false
            source: pane.coordinatorAvailable ? coordinator.photo_url : ""
            Layout.fillWidth: true
            Layout.preferredHeight: visible ? 190 : 0
            fillMode: Image.PreserveAspectFit
            cache: false
        }

        Label {
            objectName: "aiImageHint"
            visible: pane.imageHint.length > 0
            text: pane.imageHint
            color: pane.mutedC
            font.pixelSize: 12
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
            Layout.minimumWidth: 0
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Button {
                objectName: "aiPickImage"
                text: qsTr("Изображение")
                enabled: !pane.busy
                onClicked: aiImageDialog.open()
            }
            Button {
                objectName: "aiPasteImage"
                text: qsTr("Вставить")
                enabled: !pane.busy && pane.partAvailable
                onClicked: {
                    const path = ai.clipboard_image_path()
                    if (path.length > 0) {
                        pane.imagePath = path
                        pane.imageHint = ""
                    } else {
                        pane.imageHint = qsTr("В буфере нет изображения")
                    }
                }
            }
            Label {
                objectName: "aiImageName"
                visible: pane.imagePath.length > 0
                text: pane.imagePath.substring(pane.imagePath.lastIndexOf("/") + 1)
                color: pane.mutedC
                elide: Text.ElideMiddle
                Layout.fillWidth: true
                Layout.minimumWidth: 0
            }
            Button {
                objectName: "aiClearImage"
                visible: pane.imagePath.length > 0
                text: qsTr("Убрать")
                onClicked: {
                    pane.imagePath = ""
                    pane.imageHint = ""
                }
            }
        }

        ScrollView {
            id: aiGoalScroll
            objectName: "aiGoalScroll"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.preferredHeight: 84
            Layout.maximumHeight: 140
            clip: true
            ScrollBar.vertical.policy: ScrollBar.AsNeeded
            TextArea {
                id: aiGoal
                objectName: "aiGoal"
                width: aiGoalScroll.availableWidth
                wrapMode: TextEdit.Wrap
                text: ""
                placeholderText: qsTr("Сообщение: что построить или что изменить")
                Keys.onPressed: (event) => {
                    if ((event.modifiers & Qt.ControlModifier) &&
                        event.key === Qt.Key_V && pane.partAvailable) {
                        const path = ai.clipboard_image_path()
                        if (path.length > 0) {
                            pane.imagePath = path
                            pane.imageHint = ""
                            event.accepted = true
                        }
                    }
                    if ((event.modifiers & Qt.ControlModifier) &&
                        (event.key === Qt.Key_Return || event.key === Qt.Key_Enter)) {
                        pane.sendMessage()
                        event.accepted = true
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Button {
                objectName: "aiRun"
                text: qsTr("Отправить")
                enabled: !pane.busy
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                background: Rectangle {
                    radius: 12
                    color: parent.enabled ? pane.primaryC : pane.surfaceC
                }
                contentItem: Text {
                    text: parent.text
                    color: pane.onPrimaryC
                    font.pixelSize: 15
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    elide: Text.ElideRight
                }
                onClicked: pane.sendMessage()
            }
            Button {
                objectName: "aiCancel"
                text: qsTr("Отменить")
                visible: pane.coordinatorAvailable
                         ? (coordinator.running || coordinator.previewing)
                         : (pane.busy ||
                            (!pane.houseContext && pane.partAvailable && ai.previewing))
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                onClicked: {
                    if (pane.coordinatorAvailable) {
                        if (coordinator.running) coordinator.cancel()
                    } else {
                        if (pane.partAvailable && (ai.running || ai.previewing))
                            ai.cancel()
                        if (pane.houseAvailable && house.ai_running)
                            house.cancel_ai()
                    }
                }
            }
        }

        Button {
            objectName: "aiApply"
            text: qsTr("Применить")
            visible: pane.coordinatorAvailable
                     ? coordinator.previewing
                     : (!pane.houseContext && pane.partAvailable &&
                        ai.previewing && !ai.running)
            enabled: pane.coordinatorAvailable ? coordinator.can_apply
                                               : (pane.partAvailable && ai.can_apply)
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            onClicked: pane.coordinatorAvailable ? coordinator.apply_part() : ai.apply()
        }
    }

    FileDialog {
        id: aiImageDialog
        objectName: "aiImageDialog"
        title: qsTr("Изображение для AI")
        nameFilters: [qsTr("Изображения (*.png *.jpg *.jpeg *.webp *.bmp)")]
        onAccepted: pane.imagePath = selectedFile.toLocalFile()
    }

    ListModel { id: chatMessages }

    Connections {
        target: typeof ai !== "undefined" ? ai : null
        function onChanged() { pane.handlePartChanged() }
    }
    Connections {
        target: typeof house !== "undefined" ? house : null
        function onChanged() { pane.handleHouseChanged() }
    }
}
