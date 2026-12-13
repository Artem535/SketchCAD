import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Dialogs as FileDialogs
import QtQuick.Layouts

// One-shot OpenSCAD-subset importer: paste code, build the compound model,
// inspect it in 3D and export STL. The result is not part of the document.
Dialog {
    id: dialog
    objectName: "scriptDialog"
    required property var controller
    required property var appTheme
    required property var appWindow

    modal: true
    parent: Overlay.overlay
    x: parent ? (parent.width - width) / 2 : 0
    y: parent ? (parent.height - height) / 2 : 0
    width: Math.min(parent ? parent.width - 32 : 960, 960)
    height: Math.min(parent ? parent.height - 32 : 660, 660)
    closePolicy: Popup.CloseOnEscape
    background: Rectangle {
        color: dialog.appTheme.surface
        radius: 16
        border.color: dialog.appTheme.line
    }
    Overlay.modal: Rectangle { color: "#33000000" }

    contentItem: ColumnLayout {
        spacing: 10
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 10
            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumWidth: 0
                spacing: 8
                Label {
                    text: qsTr("Вставьте скрипт: cube, cylinder, translate, rotate, difference, union, module.")
                    color: dialog.appTheme.muted
                    font.pixelSize: 12
                    wrapMode: Text.WordWrap
                    Layout.fillWidth: true
                }
                ScrollView {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    TextArea {
                        id: codeArea
                        objectName: "scriptCode"
                        font.family: "monospace"
                        font.pixelSize: 13
                        wrapMode: TextArea.NoWrap
                        selectByMouse: true
                        placeholderText: "module part() { ... }\npart();"
                    }
                }
                Label {
                    objectName: "scriptStatus"
                    text: dialog.controller.status
                    visible: text !== ""
                    color: dialog.appTheme.ok
                    font.pixelSize: 13
                    wrapMode: Text.WordWrap
                    Layout.fillWidth: true
                }
                Label {
                    objectName: "scriptError"
                    text: dialog.controller.error
                    visible: text !== ""
                    color: dialog.appTheme.err
                    font.pixelSize: 13
                    wrapMode: Text.WordWrap
                    Layout.fillWidth: true
                }
            }
            Rectangle {
                objectName: "scriptPreviewFrame"
                Layout.preferredWidth: 380
                Layout.fillHeight: true
                Layout.minimumWidth: 240
                radius: 10
                color: dialog.appTheme.canvas
                border.color: dialog.appTheme.line
                Loader {
                    id: previewLoader
                    anchors.fill: parent
                    anchors.margins: 2
                    source: "qrc:/ScriptPreview.qml"
                    onLoaded: item.appTheme = dialog.appTheme
                }
                Label {
                    anchors.centerIn: parent
                    width: parent.width - 24
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WordWrap
                    text: qsTr("Здесь появится 3D-модель")
                    visible: !dialog.controller.built
                    color: dialog.appTheme.muted
                    font.pixelSize: 13
                }
                Label {
                    anchors.centerIn: parent
                    width: parent.width - 24
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WordWrap
                    text: previewLoader.item && previewLoader.item.error
                          ? previewLoader.item.error : ""
                    visible: text !== ""
                    color: dialog.appTheme.err
                    font.pixelSize: 12
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Button {
                objectName: "buildScript"
                text: qsTr("Построить")
                onClicked: dialog.controller.build(codeArea.text)
            }
            Button {
                objectName: "exportScriptStl"
                text: qsTr("Экспорт STL…")
                enabled: dialog.controller.built
                onClicked: stlFile.open()
            }
            Item { Layout.fillWidth: true }
            Button {
                objectName: "closeScript"
                text: qsTr("Закрыть")
                onClicked: dialog.close()
            }
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Label {
                text: qsTr("Тело")
                color: dialog.appTheme.muted
                font.pixelSize: 13
            }
            ComboBox {
                id: solidChoice
                objectName: "scriptSolid"
                Layout.preferredWidth: 140
                enabled: dialog.controller.built
                model: {
                    var rows = []
                    for (var i = 0; i < dialog.controller.solids; ++i)
                        rows.push(qsTr("Тело %1").arg(i + 1))
                    return rows
                }
                currentIndex: 0
                onModelChanged: currentIndex = 0
            }
            Button {
                objectName: "importScriptAll"
                text: qsTr("Всё в рабочую область")
                enabled: dialog.controller.built && dialog.controller.solids > 1
                onClicked: {
                    if (part.import_script_all(codeArea.text, dialog.controller.solids)) {
                        dialog.close()
                        if (dialog.appWindow) dialog.appWindow.enterPartMode()
                    }
                }
            }
            Button {
                objectName: "importScriptBody"
                text: qsTr("В рабочую область")
                enabled: dialog.controller.built
                onClicked: {
                    if (part.import_script_body(codeArea.text, solidChoice.currentIndex)) {
                        dialog.close()
                        if (dialog.appWindow) dialog.appWindow.enterPartMode()
                    }
                }
            }
            Item { Layout.fillWidth: true }
        }
        Label {
            objectName: "importError"
            text: typeof part !== "undefined" ? part.error : ""
            visible: text !== ""
            color: dialog.appTheme.err
            font.pixelSize: 12
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
        }
    }

    FileDialogs.FileDialog {
        id: stlFile
        title: qsTr("Сохранить STL")
        fileMode: FileDialogs.FileDialog.SaveFile
        defaultSuffix: "stl"
        nameFilters: [qsTr("STL (*.stl)")]
        onAccepted: dialog.controller.export_stl(codeArea.text, selectedFile.toString())
    }
}
