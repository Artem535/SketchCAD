import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// AI connection settings. The stored API key is never read back into QML:
// the password field only submits a new key to the secret store.
Dialog {
    id: dialog
    objectName: "settingsDialog"
    required property var controller
    required property var appTheme
    required property var appWindow

    modal: true
    parent: Overlay.overlay
    x: parent ? (parent.width - width) / 2 : 0
    y: parent ? (parent.height - height) / 2 : 0
    width: Math.min(parent ? parent.width - 32 : 560, 560)
    height: Math.min(parent ? parent.height - 32 : 560, 560)
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    title: qsTr("Настройки AI")
    background: Rectangle {
        color: dialog.appTheme.surface
        radius: 16
        border.color: dialog.appTheme.line
    }
    Overlay.modal: Rectangle { color: "#33000000" }

    contentItem: ColumnLayout {
        spacing: 10
        Label {
            text: qsTr("Подключение OpenAI-compatible API")
            color: dialog.appTheme.ink
            font.pixelSize: 16
            font.weight: Font.Medium
        }
        Label {
            text: qsTr("Ключ хранится в системном хранилище (Qt Keychain), а не в файле настроек.")
            color: dialog.appTheme.muted
            font.pixelSize: 12
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
        }
        Label {
            text: qsTr("Base URL")
            color: dialog.appTheme.muted
            font.pixelSize: 12
        }
        TextField {
            id: baseUrlField
            objectName: "settingsBaseUrl"
            Layout.fillWidth: true
            placeholderText: "https://api.deepseek.com"
            inputMethodHints: Qt.ImhUrlCharactersOnly | Qt.ImhNoPredictiveText
            selectByMouse: true
        }
        Label {
            text: qsTr("Модель")
            color: dialog.appTheme.muted
            font.pixelSize: 12
        }
        TextField {
            id: modelField
            objectName: "settingsModel"
            Layout.fillWidth: true
            placeholderText: "deepseek-chat"
            inputMethodHints: Qt.ImhNoPredictiveText
            selectByMouse: true
        }
        Label {
            text: qsTr("Рассуждение провайдера для дома")
            color: dialog.appTheme.muted
            font.pixelSize: 12
        }
        ComboBox {
            id: reasoningBox
            objectName: "settingsReasoning"
            Layout.fillWidth: true
            model: ["off", "low", "high", "max"]
        }
        Label {
            text: qsTr("Раунды дома (1..10)")
            color: dialog.appTheme.muted
            font.pixelSize: 12
        }
        SpinBox {
            id: roundsBox
            objectName: "settingsHouseRounds"
            Layout.fillWidth: true
            from: 1
            to: 10
            value: 3
        }
        Label {
            text: qsTr("Сэмплы судьи (1..5)")
            color: dialog.appTheme.muted
            font.pixelSize: 12
        }
        SpinBox {
            id: samplesBox
            objectName: "settingsJudgeSamples"
            Layout.fillWidth: true
            from: 1
            to: 5
            value: 1
        }
        Label {
            text: qsTr("Ключ API")
            color: dialog.appTheme.muted
            font.pixelSize: 12
        }
        TextField {
            id: keyField
            objectName: "settingsApiKey"
            Layout.fillWidth: true
            echoMode: TextInput.Password
            placeholderText: dialog.controller.hasKey
                             ? qsTr("Новый ключ (оставьте пустым, чтобы не менять)")
                             : qsTr("Вставьте ключ")
            inputMethodHints: Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase
            selectByMouse: true
            onAccepted: saveButton.clicked()
        }
        Label {
            objectName: "settingsKeyStatus"
            text: dialog.controller.hasKey
                  ? qsTr("Ключ сохранён в системном хранилище.")
                  : qsTr("Ключ не сохранён.")
            color: dialog.controller.hasKey ? dialog.appTheme.ok
                                            : dialog.appTheme.muted
            font.pixelSize: 12
        }
        Label {
            objectName: "settingsKeychainUnavailable"
            visible: !dialog.controller.keychainAvailable
            text: qsTr("Системное хранилище ключей недоступно — ключ сохранить нельзя.")
            color: dialog.appTheme.warn
            font.pixelSize: 12
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
        }
        Label {
            objectName: "settingsStatus"
            visible: text !== ""
            text: dialog.controller.status
            color: dialog.appTheme.muted
            font.pixelSize: 12
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
        }
        Label {
            objectName: "settingsError"
            visible: text !== ""
            text: dialog.controller.error
            color: dialog.appTheme.err
            font.pixelSize: 12
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
        }
        Item { Layout.fillHeight: true }
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Button {
                id: saveButton
                objectName: "settingsSave"
                text: qsTr("Сохранить")
                onClicked: {
                    if (dialog.controller.save(baseUrlField.text,
                                               modelField.text,
                                               keyField.text)) {
                        dialog.controller.save_reasoning_effort(
                            reasoningBox.currentText)
                        dialog.controller.save_house_loop(roundsBox.value,
                                                          samplesBox.value)
                        keyField.text = ""
                    }
                }
            }
            Button {
                objectName: "settingsRemoveKey"
                text: qsTr("Удалить ключ")
                enabled: dialog.controller.hasKey
                onClicked: dialog.controller.remove_key()
            }
            Item { Layout.fillWidth: true }
            Button {
                objectName: "settingsClose"
                text: qsTr("Закрыть")
                onClicked: dialog.close()
            }
        }
    }

    onOpened: {
        baseUrlField.text = dialog.controller.baseUrl
        modelField.text = dialog.controller.model
        const reason = dialog.controller.reasoningEffort
        reasoningBox.currentIndex = reasoningBox.find(reason)
        roundsBox.value = dialog.controller.houseRounds
        samplesBox.value = dialog.controller.judgeSamples
        keyField.text = ""
    }
}
