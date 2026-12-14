import QtQuick
import QtQuick.Controls.Material
import QtQuick.Layouts
import QtQuick.Dialogs
import SketchCAD.Spike 1.0

// Assembly workspace: place bodies of the current part and imported STL shells
// (assembly.adoc, #160). Mates and DOF diagnostics are the next increment.
Rectangle {
    id: pane
    property var theme: null
    readonly property bool dark: theme ? theme.dark : false
    readonly property color inkC: theme ? theme.ink : "#1c2b3a"
    readonly property color mutedC: theme ? theme.muted : "#5d7083"
    readonly property color surfaceC: theme ? theme.surface : "#ffffff"
    readonly property color lineC: theme ? theme.line : "#d6dfe8"
    readonly property color errC: theme ? theme.err : "#b3261e"
    readonly property color primaryC: theme ? theme.primary : "#1668c0"
    readonly property color primaryContainerC: theme ? theme.primaryContainer : "#dbeafe"
    anchors.fill: parent
    color: dark ? "#0e131a" : "#dfe7ee"
    Material.theme: dark ? Material.Dark : Material.Light

    property string selectedKey: ""
    property bool selectedVisible: true
    property string localMessage: ""

    function findComponent(key) {
        const rows = part.assembly_components
        for (let i = 0; i < rows.length; ++i)
            if (rows[i].id === key) return rows[i]
        return null
    }
    function selectComponent(key) {
        pane.selectedKey = key
        const row = findComponent(key)
        if (row) {
            tx.text = String(row.translation[0])
            ty.text = String(row.translation[1])
            tz.text = String(row.translation[2])
            rx.text = String(row.rotation[0])
            ry.text = String(row.rotation[1])
            rz.text = String(row.rotation[2])
            pane.selectedVisible = row.visible
        }
    }
    function reloadSelected() {
        const rows = part.assembly_components
        let row = findComponent(pane.selectedKey)
        if (!row && rows.length > 0) {
            pane.selectedKey = rows[0].id
            row = rows[0]
        }
        if (!row) {
            pane.selectedKey = ""
            tx.text = ""; ty.text = ""; tz.text = ""
            rx.text = ""; ry.text = ""; rz.text = ""
            pane.selectedVisible = true
            return
        }
        if (!tx.activeFocus) tx.text = String(row.translation[0])
        if (!ty.activeFocus) ty.text = String(row.translation[1])
        if (!tz.activeFocus) tz.text = String(row.translation[2])
        if (!rx.activeFocus) rx.text = String(row.rotation[0])
        if (!ry.activeFocus) ry.text = String(row.rotation[1])
        if (!rz.activeFocus) rz.text = String(row.rotation[2])
        pane.selectedVisible = row.visible
    }
    function applyFields() {
        if (pane.selectedKey === "") return
        const values = [parseFloat(tx.text), parseFloat(ty.text),
                        parseFloat(tz.text), parseFloat(rx.text),
                        parseFloat(ry.text), parseFloat(rz.text)]
        for (let i = 0; i < values.length; ++i)
            if (!isFinite(values[i])) {
                pane.localMessage = qsTr("Введите числа в поля положения и поворота.")
                return
            }
        pane.localMessage = ""
        if (!part.set_assembly_placement(pane.selectedKey, values[0], values[1],
                                         values[2], values[3], values[4],
                                         values[5], pane.selectedVisible))
            return
        pane.reloadSelected()
    }
    function toggleVisibility() {
        if (pane.selectedKey === "") return
        if (part.set_assembly_visibility(pane.selectedKey, !pane.selectedVisible))
            pane.reloadSelected()
    }
    function resetPlacement() {
        if (pane.selectedKey === "") return
        if (part.reset_assembly_placement(pane.selectedKey))
            pane.reloadSelected()
    }
    function importStl(url) {
        pane.localMessage = ""
        if (part.import_assembly_stl(url)) Qt.callLater(cad.fit_all)
    }

    FileDialog {
        id: stlDialog
        objectName: "assemblyStlDialog"
        title: qsTr("Импорт STL в сборку")
        fileMode: FileDialog.OpenFile
        nameFilters: [qsTr("STL (*.stl)")]
        onAccepted: pane.importStl(selectedFile.toString())
    }

    CadView {
        id: cad
        objectName: "assemblyCadView"
        anchors { left: parent.left; top: parent.top; bottom: parent.bottom; right: panel.left }
        darkTheme: pane.dark
        gridStep: sketch.grid_step
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.LeftButton | Qt.MiddleButton | Qt.RightButton
            property point previous
            onPressed: (mouse) => {
                previous = Qt.point(mouse.x, mouse.y)
                cad.start_orbit(mouse.x, mouse.y)
            }
            onPositionChanged: (mouse) => {
                if (pressedButtons & Qt.LeftButton) cad.orbit(mouse.x, mouse.y)
                else if (pressedButtons) cad.pan(mouse.x - previous.x, mouse.y - previous.y)
                previous = Qt.point(mouse.x, mouse.y)
            }
            onWheel: (wheel) => {
                cad.zoom(Math.max(.1, Math.min(10, Math.pow(1.0015, wheel.angleDelta.y))))
                wheel.accepted = true
            }
        }
        Component.onCompleted: {
            part.attach_view(cad)
            Qt.callLater(cad.fit_all)
        }
        Component.onDestruction: part.attach_view(null)
    }

    Button {
        text: qsTr("Вписать")
        anchors { left: cad.left; top: cad.top; margins: 12 }
        onClicked: cad.fit_all()
    }

    Rectangle {
        id: panel
        objectName: "assemblyPanel"
        width: Math.min(390, Math.max(300, pane.width * 0.32))
        anchors { top: parent.top; bottom: parent.bottom; right: parent.right }
        color: pane.surfaceC
        border.color: pane.lineC
        border.width: 1

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 12
            spacing: 8

            Label {
                text: qsTr("Сборка")
                color: pane.inkC
                font.pixelSize: 18
                font.weight: Font.Medium
            }
            Label {
                objectName: "assemblyMessage"
                Layout.fillWidth: true
                visible: text.length > 0
                text: part.assembly_message
                color: pane.errC
                font.pixelSize: 12
                wrapMode: Text.Wrap
            }
            Label {
                objectName: "assemblyLocalMessage"
                Layout.fillWidth: true
                visible: text.length > 0
                text: pane.localMessage
                color: pane.errC
                font.pixelSize: 12
                wrapMode: Text.Wrap
            }
            Label {
                objectName: "assemblyConflicts"
                Layout.fillWidth: true
                visible: part.assembly_conflicts.length > 0
                text: qsTr("Габариты пересекаются: ") + part.assembly_conflicts.join("; ")
                color: pane.errC
                font.pixelSize: 11
                wrapMode: Text.Wrap
            }
            Button {
                objectName: "assemblyImport"
                Layout.fillWidth: true
                text: qsTr("Импорт STL…")
                onClicked: stlDialog.open()
            }
            Label {
                text: qsTr("Компоненты")
                color: pane.mutedC
                font.pixelSize: 12
            }
            ListView {
                id: componentList
                objectName: "assemblyComponents"
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: 80
                Layout.preferredHeight: 190
                clip: true
                spacing: 2
                model: part.assembly_components
                ScrollBar.vertical: ScrollBar {}
                delegate: Rectangle {
                    required property var modelData
                    width: ListView.view.width
                    height: modelData.present ? 44 : 58
                    radius: 6
                    color: pane.selectedKey === modelData.id
                           ? pane.primaryContainerC : "transparent"
                    MouseArea {
                        anchors.fill: parent
                        onClicked: pane.selectComponent(modelData.id)
                    }
                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 6
                        spacing: 0
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 6
                            Label {
                                Layout.fillWidth: true
                                text: modelData.name
                                color: pane.selectedKey === modelData.id
                                       ? pane.primaryC : pane.inkC
                                elide: Text.ElideRight
                                font.pixelSize: 13
                            }
                            Label {
                                text: modelData.source === "mesh" ? qsTr("STL") : qsTr("тело")
                                color: pane.mutedC
                                font.pixelSize: 11
                            }
                        }
                        Label {
                            Layout.fillWidth: true
                            visible: !modelData.present
                            text: modelData.message
                            color: pane.errC
                            font.pixelSize: 11
                            elide: Text.ElideRight
                        }
                    }
                }
            }
            Label {
                objectName: "assemblySelected"
                Layout.fillWidth: true
                text: {
                    const row = pane.findComponent(pane.selectedKey)
                    return row ? row.name : qsTr("Компонент не выбран")
                }
                color: pane.inkC
                font.pixelSize: 13
                elide: Text.ElideRight
            }
            GridLayout {
                columns: 6
                columnSpacing: 6
                rowSpacing: 4
                Layout.fillWidth: true
                Label { text: "ΔX"; color: pane.mutedC; font.pixelSize: 11 }
                TextField { id: tx; objectName: "assemblyTx"; Layout.fillWidth: true; Layout.minimumWidth: 42; selectByMouse: true; inputMethodHints: Qt.ImhFormattedNumbersOnly; onAccepted: pane.applyFields() }
                Label { text: "ΔY"; color: pane.mutedC; font.pixelSize: 11 }
                TextField { id: ty; objectName: "assemblyTy"; Layout.fillWidth: true; Layout.minimumWidth: 42; selectByMouse: true; inputMethodHints: Qt.ImhFormattedNumbersOnly; onAccepted: pane.applyFields() }
                Label { text: "ΔZ"; color: pane.mutedC; font.pixelSize: 11 }
                TextField { id: tz; objectName: "assemblyTz"; Layout.fillWidth: true; Layout.minimumWidth: 42; selectByMouse: true; inputMethodHints: Qt.ImhFormattedNumbersOnly; onAccepted: pane.applyFields() }
                Label { text: "Rx"; color: pane.mutedC; font.pixelSize: 11 }
                TextField { id: rx; objectName: "assemblyRx"; Layout.fillWidth: true; Layout.minimumWidth: 42; selectByMouse: true; inputMethodHints: Qt.ImhFormattedNumbersOnly; onAccepted: pane.applyFields() }
                Label { text: "Ry"; color: pane.mutedC; font.pixelSize: 11 }
                TextField { id: ry; objectName: "assemblyRy"; Layout.fillWidth: true; Layout.minimumWidth: 42; selectByMouse: true; inputMethodHints: Qt.ImhFormattedNumbersOnly; onAccepted: pane.applyFields() }
                Label { text: "Rz"; color: pane.mutedC; font.pixelSize: 11 }
                TextField { id: rz; objectName: "assemblyRz"; Layout.fillWidth: true; Layout.minimumWidth: 42; selectByMouse: true; inputMethodHints: Qt.ImhFormattedNumbersOnly; onAccepted: pane.applyFields() }
            }
            Label {
                Layout.fillWidth: true
                text: qsTr("Δ — мм от исходного положения; поворот — градусы вокруг центра детали (X, затем Y, затем Z).")
                color: pane.mutedC
                font.pixelSize: 11
                wrapMode: Text.Wrap
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 6
                Button {
                    objectName: "assemblyApply"
                    Layout.fillWidth: true
                    text: qsTr("Применить")
                    enabled: pane.selectedKey !== ""
                    onClicked: pane.applyFields()
                }
                Button {
                    objectName: "assemblyReset"
                    Layout.fillWidth: true
                    text: qsTr("Сброс")
                    enabled: pane.selectedKey !== ""
                    onClicked: pane.resetPlacement()
                }
            }
            Button {
                objectName: "assemblyVisibility"
                Layout.fillWidth: true
                enabled: pane.selectedKey !== ""
                text: pane.selectedVisible ? qsTr("Скрыть компонент") : qsTr("Показать компонент")
                onClicked: pane.toggleVisibility()
            }
        }
    }

    Connections {
        target: part
        function onChanged() { pane.reloadSelected() }
    }
    Component.onCompleted: pane.reloadSelected()
}
