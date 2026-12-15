import QtQuick
import QtQuick.Controls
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
    enabled: !part.assembly_loading
    Material.theme: dark ? Material.Dark : Material.Light

    property string selectedKey: ""
    property bool selectedVisible: true
    property string localMessage: ""
    property var referenceFirst: null
    property var referenceSecond: null
    property string referenceFirstComponent: ""
    property string referenceSecondComponent: ""
    property bool referencePicking: false
    property int referencePickMode: 0
    property string referencePickComponent: ""
    property int referencePickSlot: 0
    readonly property var constraintKindIds: ["fixed", "coincident", "coaxial",
                                              "parallel", "perpendicular",
                                              "distance", "angle"]
    readonly property var constraintKindLabels: [qsTr("Фиксация"),
                                                  qsTr("Совпадение центров"),
                                                  qsTr("Соосность"),
                                                  qsTr("Параллельность"),
                                                  qsTr("Перпендикулярность"),
                                                  qsTr("Расстояние"),
                                                  qsTr("Угол")]
    readonly property var axisIds: ["x", "y", "z"]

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
    function importModel(url) {
        pane.localMessage = ""
        if (part.import_assembly_model(url)) Qt.callLater(cad.fit_all)
    }
    function constraintKind() {
        return pane.constraintKindIds[kindCombo.currentIndex] || "fixed"
    }
    function constraintKey(combo) {
        const rows = part.assembly_components
        const index = combo.currentIndex
        return index >= 0 && index < rows.length ? rows[index].id : ""
    }
    function clearReferences() {
        pane.referenceFirst = null
        pane.referenceSecond = null
        pane.referenceFirstComponent = ""
        pane.referenceSecondComponent = ""
        pane.referencePicking = false
        pane.referencePickMode = 0
        pane.referencePickComponent = ""
        pane.referencePickSlot = 0
    }
    function referenceText(reference, componentKey) {
        if (!reference || reference.length !== 7) return qsTr("не выбрана")
        const row = pane.findComponent(componentKey)
        const name = row ? row.name : componentKey
        const kind = reference[0]
        return name + " · " + (kind === "plane" ? qsTr("грань")
                                                : kind === "axis" ? qsTr("ось")
                                                                  : qsTr("точка"))
    }
    function startReferencePick(slot) {
        const kind = pane.constraintKind()
        if (kind !== "coincident" && kind !== "coaxial") {
            pane.localMessage = qsTr("Ссылки доступны для совпадения и соосности.")
            return
        }
        const combo = slot === 1 ? firstComponent : secondComponent
        const key = pane.constraintKey(combo)
        const row = pane.findComponent(key)
        if (!row || row.source !== "body") {
            pane.localMessage = qsTr("Выберите тело для геометрической ссылки.")
            return
        }
        pane.referencePickComponent = key
        pane.referencePickSlot = slot
        pane.referencePickMode = kind === "coaxial" ? 1 : 3
        pane.referencePicking = true
        pane.localMessage = kind === "coaxial"
                ? qsTr("Укажите цилиндрическую грань или прямое ребро на выбранном теле.")
                : qsTr("Укажите плоскую грань или вершину на выбранном теле.")
        constraintsDialog.close()
    }
    function referencePicked(worldReference) {
        if (!pane.referencePicking) return
        const local = part.localize_assembly_reference(pane.referencePickComponent,
                                                        worldReference)
        pane.referencePicking = false
        if (!local || local.length !== 7) {
            pane.localMessage = qsTr("Не удалось взять ссылку с выбранного тела.")
            constraintsDialog.open()
            return
        }
        if (pane.referencePickSlot === 1) {
            pane.referenceFirst = local
            pane.referenceFirstComponent = pane.referencePickComponent
        } else {
            pane.referenceSecond = local
            pane.referenceSecondComponent = pane.referencePickComponent
        }
        pane.localMessage = ""
        constraintsDialog.open()
    }
    function referencePickFailed(message) {
        if (!pane.referencePicking) return
        pane.referencePicking = false
        pane.localMessage = message
        constraintsDialog.open()
    }
    function openConstraints() {
        const rows = part.assembly_components
        pane.clearReferences()
        pane.localMessage = ""
        kindCombo.currentIndex = 0
        firstComponent.currentIndex = 0
        secondComponent.currentIndex = rows.length > 1 ? 1 : 0
        firstAxisCombo.currentIndex = 2
        secondAxisCombo.currentIndex = 2
        constraintValue.text = "10"
        constraintsDialog.open()
    }
    function addConstraint() {
        const kind = constraintKind()
        if (kind === "coincident" || kind === "coaxial") {
            const hasFirst = pane.referenceFirst !== null
            const hasSecond = pane.referenceSecond !== null
            if (hasFirst || hasSecond) {
                if (!hasFirst || !hasSecond) {
                    pane.localMessage = qsTr("Укажите обе геометрические ссылки.")
                    return
                }
                pane.localMessage = ""
                if (part.add_assembly_reference_constraint(
                            kind, pane.referenceFirstComponent,
                            pane.referenceSecondComponent, pane.referenceFirst,
                            pane.referenceSecond))
                    pane.clearReferences()
                return
            }
        }
        const first = constraintKey(firstComponent)
        const second = kind === "fixed" ? "" : constraintKey(secondComponent)
        let value = 0
        if (kind === "distance" || kind === "angle") {
            value = parseFloat(constraintValue.text)
            if (!isFinite(value)) {
                pane.localMessage = qsTr("Введите число для расстояния или угла.")
                return
            }
        }
        pane.localMessage = ""
        part.add_assembly_constraint(kind, first, second,
                                     pane.axisIds[firstAxisCombo.currentIndex],
                                     pane.axisIds[secondAxisCombo.currentIndex],
                                     value)
    }

    FileDialog {
        id: stlDialog
        objectName: "assemblyStlDialog"
        title: qsTr("Импорт STL в сборку")
        fileMode: FileDialog.OpenFile
        nameFilters: [qsTr("STL (*.stl)")]
        onAccepted: pane.importStl(selectedFile.toString())
    }

    FileDialog {
        id: modelDialog
        objectName: "assemblyModelDialog"
        title: qsTr("Добавить модель в сборку")
        fileMode: FileDialog.OpenFile
        nameFilters: [qsTr("SketchCAD (*.sketchcad)")]
        onAccepted: pane.importModel(selectedFile.toString())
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
            property bool dragged: false
            onPressed: (mouse) => {
                previous = Qt.point(mouse.x, mouse.y)
                dragged = false
                cad.start_orbit(mouse.x, mouse.y)
            }
            onPositionChanged: (mouse) => {
                if (pressedButtons & Qt.LeftButton) {
                    if (Math.abs(mouse.x - previous.x) +
                            Math.abs(mouse.y - previous.y) > 4)
                        dragged = true
                    cad.orbit(mouse.x, mouse.y)
                } else if (pressedButtons) {
                    cad.pan(mouse.x - previous.x, mouse.y - previous.y)
                }
                previous = Qt.point(mouse.x, mouse.y)
            }
            onReleased: (mouse) => {
                if (dragged || mouse.button !== Qt.LeftButton ||
                    !pane.referencePicking)
                    return
                cad.pick_assembly_reference(mouse.x, mouse.y,
                                            pane.referencePickMode)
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
                objectName: "assemblyStatus"
                Layout.fillWidth: true
                text: part.assembly_status
                color: part.assembly_status.indexOf("Конфликт") >= 0
                       ? pane.errC : pane.mutedC
                font.pixelSize: 12
                elide: Text.ElideRight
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
            Button {
                objectName: "assemblyReferenceCancel"
                Layout.fillWidth: true
                visible: pane.referencePicking
                text: qsTr("Отменить выбор ссылки")
                onClicked: {
                    pane.referencePicking = false
                    pane.localMessage = ""
                    constraintsDialog.open()
                }
            }
            Label {
                objectName: "assemblyConflicts"
                Layout.fillWidth: true
                visible: part.assembly_conflicts.length > 0
                text: qsTr("Пересечения (B-Rep; для STL — AABB): ") + part.assembly_conflicts.join("; ")
                color: pane.errC
                font.pixelSize: 11
                wrapMode: Text.Wrap
            }
            Button {
                objectName: "assemblyConstraintsButton"
                Layout.fillWidth: true
                text: qsTr("Связи (%1)…").arg(part.assembly_constraints.length)
                onClicked: pane.openConstraints()
            }
            Button {
                objectName: "assemblyImport"
                Layout.fillWidth: true
                text: qsTr("Импорт STL…")
                onClicked: stlDialog.open()
            }
            Button {
                objectName: "assemblyImportModel"
                Layout.fillWidth: true
                text: qsTr("Добавить модель…")
                onClicked: modelDialog.open()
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
                                text: modelData.source === "mesh" ? qsTr("STL")
                                    : modelData.source === "model" ? qsTr("модель")
                                                                   : qsTr("тело")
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

    Dialog {
        id: constraintsDialog
        objectName: "assemblyConstraintsDialog"
        parent: Overlay.overlay
        modal: true
        x: parent ? (parent.width - width) / 2 : 0
        y: parent ? (parent.height - height) / 2 : 0
        width: Math.min(760, parent ? parent.width - 32 : 760)
        height: Math.min(760, parent ? parent.height - 48 : 760)
        closePolicy: Popup.CloseOnEscape
        title: qsTr("Связи сборки")
        background: Rectangle {
            color: pane.surfaceC
            radius: 16
            border.color: pane.lineC
        }
        Overlay.modal: Rectangle { color: "#33000000" }
        readonly property string selectedKind: pane.constraintKindIds[kindCombo.currentIndex] || "fixed"
        readonly property bool selectedKindUsesAxes: selectedKind === "coaxial" ||
                                                     selectedKind === "parallel" ||
                                                     selectedKind === "perpendicular" ||
                                                     selectedKind === "angle"
        readonly property bool selectedKindUsesValue: selectedKind === "distance" ||
                                                      selectedKind === "angle"

        contentItem: ColumnLayout {
            spacing: 8
            Label {
                objectName: "assemblyConstraintStatus"
                Layout.fillWidth: true
                text: part.assembly_status
                color: text.indexOf("Конфликт") >= 0 ? pane.errC : pane.mutedC
                font.pixelSize: 13
            }
            Label {
                objectName: "assemblyConstraintMessage"
                Layout.fillWidth: true
                visible: text.length > 0
                text: part.assembly_message.length > 0 ? part.assembly_message : pane.localMessage
                color: pane.errC
                font.pixelSize: 12
                wrapMode: Text.Wrap
            }
            Label {
                visible: part.assembly_constraints.length === 0
                text: qsTr("Связей пока нет. Добавьте первую ниже.")
                color: pane.mutedC
                font.pixelSize: 12
            }
            ListView {
                id: constraintList
                objectName: "assemblyConstraintList"
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: 70
                clip: true
                spacing: 2
                model: part.assembly_constraints
                ScrollBar.vertical: ScrollBar {}
                delegate: Rectangle {
                    required property var modelData
                    width: ListView.view.width
                    height: 44
                    radius: 6
                    color: modelData.conflicting ? (pane.dark ? "#4a1d1d" : "#fee2e2")
                                                 : "transparent"
                    RowLayout {
                        anchors.fill: parent
                        anchors.margins: 6
                        spacing: 6
                        Label {
                            Layout.fillWidth: true
                            text: modelData.text +
                                  (modelData.dependent ? qsTr(" · избыточно") : "")
                            color: modelData.conflicting ? pane.errC : pane.inkC
                            elide: Text.ElideRight
                            font.pixelSize: 12
                        }
                        Button {
                            text: qsTr("Удалить")
                            onClicked: part.remove_assembly_constraint(modelData.id)
                        }
                    }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 6
                Label { text: qsTr("Тип"); color: pane.mutedC; font.pixelSize: 12 }
                ComboBox {
                    id: kindCombo
                    objectName: "assemblyConstraintKind"
                    Layout.fillWidth: true
                    model: pane.constraintKindLabels
                    onActivated: pane.clearReferences()
                }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 6
                Label { text: qsTr("Первый"); color: pane.mutedC; font.pixelSize: 12 }
                ComboBox {
                    id: firstComponent
                    objectName: "assemblyConstraintFirst"
                    Layout.fillWidth: true
                    model: {
                        const rows = part.assembly_components
                        const names = []
                        for (let i = 0; i < rows.length; ++i) names.push(rows[i].name)
                        return names
                    }
                    onActivated: {
                        pane.referenceFirst = null
                        pane.referenceFirstComponent = ""
                    }
                }
                Label { text: qsTr("Второй"); color: pane.mutedC; font.pixelSize: 12 }
                ComboBox {
                    id: secondComponent
                    objectName: "assemblyConstraintSecond"
                    Layout.fillWidth: true
                    enabled: constraintsDialog.selectedKind !== "fixed"
                    model: {
                        const rows = part.assembly_components
                        const names = []
                        for (let i = 0; i < rows.length; ++i) names.push(rows[i].name)
                        return names
                    }
                    onActivated: {
                        pane.referenceSecond = null
                        pane.referenceSecondComponent = ""
                    }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 6
                visible: constraintsDialog.selectedKind === "coincident" ||
                         constraintsDialog.selectedKind === "coaxial"
                Button {
                    objectName: "assemblyReferenceFirstPick"
                    Layout.fillWidth: true
                    text: qsTr("Ссылка 1: %1").arg(
                              pane.referenceText(pane.referenceFirst,
                                                 pane.referenceFirstComponent))
                    onClicked: pane.startReferencePick(1)
                }
                Button {
                    objectName: "assemblyReferenceSecondPick"
                    Layout.fillWidth: true
                    text: qsTr("Ссылка 2: %1").arg(
                              pane.referenceText(pane.referenceSecond,
                                                 pane.referenceSecondComponent))
                    onClicked: pane.startReferencePick(2)
                }
            }
            Label {
                Layout.fillWidth: true
                visible: constraintsDialog.selectedKind === "coincident" ||
                         constraintsDialog.selectedKind === "coaxial"
                text: qsTr("Ссылки необязательны: без них связь работает по центрам и осям компонентов.")
                color: pane.mutedC
                font.pixelSize: 11
                wrapMode: Text.Wrap
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 6
                visible: constraintsDialog.selectedKindUsesAxes ||
                         constraintsDialog.selectedKindUsesValue
                Label {
                    text: qsTr("Ось A")
                    visible: constraintsDialog.selectedKindUsesAxes
                    color: pane.mutedC
                    font.pixelSize: 12
                }
                ComboBox {
                    id: firstAxisCombo
                    objectName: "assemblyConstraintFirstAxis"
                    enabled: constraintsDialog.selectedKindUsesAxes
                    visible: constraintsDialog.selectedKindUsesAxes
                    Layout.fillWidth: true
                    model: ["X", "Y", "Z"]
                }
                Label {
                    text: qsTr("Ось B")
                    visible: constraintsDialog.selectedKindUsesAxes
                    color: pane.mutedC
                    font.pixelSize: 12
                }
                ComboBox {
                    id: secondAxisCombo
                    objectName: "assemblyConstraintSecondAxis"
                    enabled: constraintsDialog.selectedKindUsesAxes
                    visible: constraintsDialog.selectedKindUsesAxes
                    Layout.fillWidth: true
                    model: ["X", "Y", "Z"]
                }
                Label {
                    text: constraintsDialog.selectedKind === "distance" ? qsTr("мм") : qsTr("°")
                    visible: constraintsDialog.selectedKindUsesValue
                    color: pane.mutedC
                    font.pixelSize: 12
                }
                TextField {
                    id: constraintValue
                    objectName: "assemblyConstraintValue"
                    Layout.preferredWidth: 80
                    text: "10"
                    visible: constraintsDialog.selectedKindUsesValue
                    selectByMouse: true
                    inputMethodHints: Qt.ImhFormattedNumbersOnly
                }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Button {
                    objectName: "assemblyConstraintAdd"
                    Layout.fillWidth: true
                    text: qsTr("Добавить связь")
                    onClicked: pane.addConstraint()
                }
                Button {
                    objectName: "assemblyConstraintsClose"
                    text: qsTr("Закрыть")
                    onClicked: constraintsDialog.close()
                }
            }
        }
    }

    Connections {
        target: cad
        function onAssembly_reference_picked(reference) {
            pane.referencePicked(reference)
        }
        function onAssembly_reference_pick_missed() {
            pane.referencePickFailed(qsTr("Геометрия не найдена под нажатием."))
        }
        function onAssembly_reference_pick_unsupported() {
            pane.referencePickFailed(qsTr("Выбранная геометрия не подходит для этой связи."))
        }
    }
    Connections {
        target: part
        function onChanged() { pane.reloadSelected() }
    }
    Component.onCompleted: pane.reloadSelected()
}
