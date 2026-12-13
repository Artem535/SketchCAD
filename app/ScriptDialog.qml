import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Dialogs as FileDialogs
import QtQuick.Layouts

// One-shot OpenSCAD-subset importer: paste code, build the compound model,
// export STL. The result is not part of the document history.
Dialog {
    id: dialog
    objectName: "scriptDialog"
    required property var controller
    required property var appTheme

    modal: true
    parent: Overlay.overlay
    x: parent ? (parent.width - width) / 2 : 0
    y: parent ? (parent.height - height) / 2 : 0
    width: Math.min(parent ? parent.width - 32 : 900, 900)
    height: Math.min(parent ? parent.height - 32 : 640, 640)
    closePolicy: Popup.CloseOnEscape
    background: Rectangle {
        color: dialog.appTheme.surface
        radius: 16
        border.color: dialog.appTheme.line
    }
    Overlay.modal: Rectangle { color: "#33000000" }

    contentItem: ColumnLayout {
        spacing: 10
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

    FileDialogs.FileDialog {
        id: stlFile
        title: qsTr("Сохранить STL")
        fileMode: FileDialogs.FileDialog.SaveFile
        defaultSuffix: "stl"
        nameFilters: [qsTr("STL (*.stl)")]
        onAccepted: dialog.controller.export_stl(codeArea.text, selectedFile.toString())
    }
}
