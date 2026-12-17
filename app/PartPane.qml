import QtQuick
import QtQuick.Controls.Material
import QtQuick.Layouts
import QtQuick.Window
import QtQuick.Dialogs
import SketchCAD.Spike 1.0

// Part mode: the real OCCT body with a numeric height preview (part-workflow.adoc).
// Main.qml loads this pane only when the `part` controller and the SketchCAD.Spike
// module are registered, so plain 2D builds never parse this file.
Rectangle {
    id: pane
    property string selectedId: part.active_sketch
    readonly property var selectedFeature: {
        const rows = part.features
        for (let i = 0; i < rows.length; ++i)
            if (rows[i].id === selectedId) return rows[i]
        return rows.length ? rows[0] : null
    }
    readonly property int selectedFeatureIndex: {
        const rows = part.features
        for (let i = 0; i < rows.length; ++i)
            if (rows[i].id === selectedId) return i
        return -1
    }
    readonly property string selectedConstruction: selectedFeature
                                                      ? ((selectedFeature.kind === "pattern" ||
                                                          selectedFeature.kind === "mirror")
                                                         ? "sketch" : selectedFeature.kind)
                                                      : "sketch"
    property bool wasPreviewing: false
    property bool aiOpen: false
    property string aiImagePath: ""
    property string aiImageHint: ""
    property string edgeHint: ""
    property string layerColorName: ""
    // Arbitrary-plane pick mode: the next tap resolves a planar face. The
    // picked face stays highlighted until the user creates or cancels the
    // sketch; the tap does not create a feature by itself.
    property bool pickingPlane: false
    property var selectedPlane: null
    property var holePlane: null
    property var midPlaneFirst: null
    property string planeHint: ""
    signal scriptRequested()
    property var theme: null
    Timer {
        id: edgeHintTimer
        interval: 2600
        onTriggered: pane.edgeHint = ""
    }
    FileDialog {
        id: aiImageDialog
        title: qsTr("Изображение для AI")
        nameFilters: [qsTr("Изображения (*.png *.jpg *.jpeg *.webp *.bmp)")]
        onAccepted: pane.aiImagePath = selectedFile.toLocalFile()
    }
    ColorDialog {
        id: layerColorDialog
        objectName: "layerColorDialog"
        title: qsTr("Цвет слоя")
        selectedColor: "#1B1F24"
        onAccepted: part.set_layer_color(pane.layerColorName, selectedColor)
    }
    // Guards: the pane is created before Main.qml assigns `theme` in onLoaded,
    // so raw `theme.x` bindings would throw once and be cancelled.
    readonly property bool dark: theme ? theme.dark : false
    readonly property color inkC: theme ? theme.ink : "#1c2b3a"
    readonly property color mutedC: theme ? theme.muted : "#5d7083"
    readonly property color surfaceC: theme ? theme.surface : "#ffffff"
    readonly property color lineC: theme ? theme.line : "#d6dfe8"
    readonly property color errC: theme ? theme.err : "#b3261e"
    readonly property color primaryC: theme ? theme.primary : "#1668c0"
    readonly property color onPrimaryC: theme ? theme.onPrimary : "#ffffff"
    anchors.fill: parent
    color: !part.has_extrusion && !part.previewing ? "transparent"
                                                  : dark ? "#0e131a" : "#dfe7ee"
    Material.theme: dark ? Material.Dark : Material.Light

    CadView {
        id: cad
        objectName: "cadView"
        anchors {
            left: partToolRail.right
            top: parent.top
            bottom: parent.bottom
            right: pane.aiOpen ? aiPanel.left : constructionManager.left
        }
        visible: part.has_extrusion || part.previewing
        darkTheme: pane.dark
        // Same reference grid as the sketch canvas (2 mm at default zoom).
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
                    // A short tap picks an edge; moving beyond the threshold is
                    // camera orbit, so a stray finger slide never changes the
                    // parametric selection.
                    if (Math.abs(mouse.x - previous.x) + Math.abs(mouse.y - previous.y) > 4)
                        dragged = true
                    cad.orbit(mouse.x, mouse.y)
                } else if (pressedButtons) {
                    cad.pan(mouse.x - previous.x, mouse.y - previous.y)
                }
                previous = Qt.point(mouse.x, mouse.y)
            }
            onReleased: (mouse) => {
                if (dragged || mouse.button !== Qt.LeftButton || part.previewing)
                    return
                // A fresh tap ends a previous face-selection preview. The tap
                // still falls through to the normal edge pick.
                if (pane.selectedPlane !== null) {
                    pane.selectedPlane = null
                    pane.planeHint = ""
                    cad.clear_face_highlight()
                }
                if (pane.pickingPlane)
                    cad.pick_face(mouse.x, mouse.y)
                else cad.pick_edge(mouse.x, mouse.y)
            }
            onWheel: (wheel) => {
                cad.zoom(Math.max(.1, Math.min(10, Math.pow(1.0015, wheel.angleDelta.y))))
                wheel.accepted = true
            }
        }
    }

    // A renderer/platform failure must not leave an unexplained empty pane.
    Rectangle {
        objectName: "cadErrorBox"
        visible: cad.visible && cad.error.length > 0
        z: 2
        anchors.centerIn: cad
        width: Math.max(160, Math.min(cad.width - 32, 440))
        height: cadError.implicitHeight + 24
        radius: 8
        color: pane.surfaceC
        border.color: pane.errC
        Label {
            id: cadError
            objectName: "cadError"
            anchors.fill: parent
            anchors.margins: 12
            text: cad.error
            color: pane.errC
            font.pixelSize: 13
            wrapMode: Text.WordWrap
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
    }

    component PartToolButton: ToolButton {
        id: tool
        property string iconName
        Layout.preferredWidth: 64
        Layout.preferredHeight: 56
        Layout.alignment: Qt.AlignHCenter
        display: AbstractButton.TextUnderIcon
        icon.source: "qrc:/icons/" + iconName + ".svg"
        icon.width: 26
        icon.height: 26
        icon.color: pane.mutedC
        font.pixelSize: 11
        padding: 2
        enabled: !part.previewing
        background: Rectangle {
            radius: 16
            color: tool.down ? (pane.dark ? "#244d70" : "#dcecff") : "transparent"
        }
    }
    Rectangle {
        id: partToolRail
        objectName: "partToolRail"
        anchors { left: parent.left; top: parent.top; bottom: parent.bottom; margins: 8 }
        width: 72
        radius: 20
        color: pane.surfaceC
        border.color: pane.dark ? "transparent" : pane.lineC
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.NoButton
            onWheel: (wheel) => wheel.accepted = true
        }
        Flickable {
            id: partToolFlick
            objectName: "partToolFlick"
            anchors { fill: parent; margins: 4 }
            contentHeight: partToolColumn.implicitHeight
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            ScrollIndicator.vertical: ScrollIndicator { active: partToolFlick.contentHeight > partToolFlick.height }
            ColumnLayout {
                id: partToolColumn
                width: partToolFlick.width
                spacing: 2
            PartToolButton {
                objectName: "backToSketch"
                iconName: "select"
                text: qsTr("Эскиз")
                Layout.preferredWidth: 64
                onClicked: {
                    if (part.edit_sketch(pane.selectedConstruction === "sketch" ? pane.selectedId : part.active_sketch))
                        pane.exitToSketch(true)
                }
            }
            PartToolButton {
                objectName: "openAi"
                iconName: "help"
                visible: typeof ai !== "undefined"
                text: qsTr("AI")
                Layout.preferredWidth: 64
                onClicked: pane.aiOpen = !pane.aiOpen
            }
            PartToolButton {
                objectName: "openScriptPart"
                iconName: "script"
                visible: true
                text: qsTr("Скрипт")
                Layout.preferredWidth: 64
                onClicked: pane.scriptRequested()
            }
            PartToolButton {
                objectName: "startExtrusion"
                iconName: "extend"
                visible: !part.has_extrusion
                enabled: !part.previewing && sketch.profile_ready
                text: qsTr("Выдавить")
                Layout.preferredWidth: 64
                onClicked: part.begin_preview()
            }
            PartToolButton {
                objectName: "gearGenerator"
                iconName: "gear"
                visible: part.can_add_gear
                text: qsTr("Шестерня")
                Layout.preferredWidth: 64
                onClicked: gearDialog.open()
            }

            PartToolButton {
                objectName: "beginFillet"
                iconName: "fillet"
                visible: part.has_extrusion
                Layout.preferredWidth: 64
                text: qsTr("Все рёбра")
                onClicked: {
                    filletRadius.text = "1"
                    part.begin_fillet(1, pane.selectedBodyId())
                }
            }
            PartToolButton {
                objectName: "beginChamfer"
                iconName: "chamfer"
                visible: part.has_extrusion
                Layout.preferredWidth: 64
                text: qsTr("Фаска")
                onClicked: {
                    chamferDistance.text = "1"
                    part.begin_chamfer(1, pane.selectedBodyId())
                }
            }
            PartToolButton {
                objectName: "beginShell"
                iconName: "shell"
                visible: part.has_extrusion
                Layout.preferredWidth: 64
                text: qsTr("Оболочка")
                onClicked: {
                    shellThickness.text = "2"
                    shellOpening.currentIndex = 0
                    shellDialog.open()
                }
            }
            PartToolButton {
                objectName: "addTopSketch"
                iconName: "rectangle"
                visible: part.has_extrusion
                text: qsTr("Эск. верх")
                Layout.preferredWidth: 64
                onClicked: if (part.add_top_sketch()) pane.exitToSketch(false)
            }
            PartToolButton {
                objectName: "createSupportSketch"
                iconName: "check"
                enabled: !part.previewing && supportSelection.currentIndex >= 0
                text: qsTr("На опоре")
                Layout.preferredWidth: 64
                onClicked: {
                    const value =
                        supportSelection.model[supportSelection.currentIndex].value
                    if (pane.createSupportSketch(value))
                        pane.exitToSketch(false)
                }
            }
            PartToolButton {
                objectName: "startCut"
                iconName: "trim"
                visible: pane.selectedConstruction === "sketch"
                         && pane.selectedFeature && pane.selectedFeature.supported
                         && !pane.selectedFeature.consumed
                text: qsTr("Насквозь")
                Layout.preferredWidth: 64
                onClicked: part.begin_cut(pane.selectedId)
            }

                PartToolButton {
                    objectName: "startBoundedCut"
                    iconName: "dimension"
                    visible: pane.selectedConstruction === "sketch"
                             && pane.selectedFeature && pane.selectedFeature.supported
                             && !pane.selectedFeature.consumed
                    text: qsTr("Внутрь")
                    Layout.preferredWidth: 64
                    onClicked: part.begin_cut_depth(pane.selectedId, 1)
                }
            PartToolButton {
                objectName: "removeFeature"
                iconName: "delete"
                visible: part.features.length > 2
                         && pane.selectedId === part.features[part.features.length - 1].id
                text: qsTr("Удалить")
                Layout.preferredWidth: 64
                onClicked: part.remove_feature(pane.selectedId)
            }
            PartToolButton {
                    id: changeHeight
                    objectName: "changeHeight"
                iconName: "dimension"
                    visible: part.has_extrusion && pane.selectedConstruction === "extrusion"
                    Layout.preferredWidth: 64
                    Layout.minimumWidth: 0
                    text: qsTr("Высота")
                    onClicked: part.begin_preview()
                }
            PartToolButton {
                    objectName: "removeExtrusion"
                iconName: "delete"
                    visible: part.has_extrusion && pane.selectedConstruction === "extrusion"
                    Layout.preferredWidth: 64
                    Layout.minimumWidth: 0
                    text: qsTr("Удалить")
                    onClicked: part.remove()
                }
            PartToolButton {
                objectName: "patternSketch"
                iconName: "select"
                visible: pane.selectedConstruction === "sketch"
                text: qsTr("Массив")
                Layout.preferredWidth: 64
                onClicked: patternDialog.open()
            }
            PartToolButton {
                objectName: "layersOpen"
                iconName: "select"
                text: qsTr("Слои")
                Layout.preferredWidth: 64
                onClicked: layersDialog.open()
            }
            PartToolButton {
                objectName: "booleanBodies"
                iconName: "select"
                visible: part.bodyCount > 1
                text: qsTr("Булева")
                Layout.preferredWidth: 64
                onClicked: booleanDialog.open()
            }
            PartToolButton {
                objectName: "addText"
                iconName: "script"
                visible: part.volume > 0
                text: qsTr("Текст")
                Layout.preferredWidth: 64
                onClicked: textDialog.open()
            }
            PartToolButton {
                objectName: "importContour"
                iconName: "script"
                visible: pane.selectedConstruction === "sketch"
                text: qsTr("Импорт")
                Layout.preferredWidth: 64
                onClicked: contourOpen.open()
            }
            PartToolButton {
                objectName: "importArtwork"
                iconName: "script"
                visible: pane.selectedConstruction === "sketch"
                text: qsTr("Цвета")
                Layout.preferredWidth: 64
                onClicked: artworkOpen.open()
            }
            PartToolButton {
                objectName: "imageTrace"
                iconName: "script"
                visible: pane.selectedConstruction === "sketch"
                text: qsTr("Трасса")
                Layout.preferredWidth: 64
                onClicked: imageTraceDialog.open()
            }
            PartToolButton {
                objectName: "offsetSketch"
                iconName: "script"
                visible: pane.selectedConstruction === "sketch"
                text: qsTr("Смещение")
                Layout.preferredWidth: 64
                onClicked: offsetDialog.open()
            }
            PartToolButton {
                objectName: "addHelix"
                iconName: "select"
                text: qsTr("Спираль")
                Layout.preferredWidth: 64
                onClicked: helixDialog.open()
            }
        }
    }
    }

    Rectangle {
        id: constructionManager
        objectName: "constructionManager"
        anchors { right: parent.right; top: parent.top; bottom: parent.bottom; margins: 8 }
        visible: !pane.aiOpen
        width: 270
        radius: 12
        color: pane.surfaceC
        border.color: pane.lineC
        ScrollView {
            anchors.fill: parent
            anchors.margins: 12
            clip: true
            contentWidth: availableWidth
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            ColumnLayout {
                width: constructionManager.width - 24
                spacing: 12
    ColumnLayout {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        spacing: 6
        Label {
            text: part.previewing ? (part.preview_kind === "cut_depth" ? qsTr("Вырез на глубину — предпросмотр")
                                      : part.preview_kind === "cut" ? qsTr("Вырез — предпросмотр")
                                      : part.preview_kind === "fillet" ? qsTr("Скругление — предпросмотр")
                                      : part.preview_kind === "chamfer" ? qsTr("Фаска — предпросмотр")
                                      : qsTr("Выдавливание — предпросмотр"))
                                  : qsTr("Построение детали")
            color: pane.inkC
            font.pixelSize: 18
            font.weight: Font.Medium
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            wrapMode: Text.WordWrap
        }
        Label {
            text: part.has_extrusion || part.volume > 0
                      ? qsTr("Высота: %1 мм · Объём: %2 мм³")
                            .arg(Number(part.height.toFixed(3))).arg(Number(part.volume.toFixed(3)))
                      : qsTr("Один эскиз · плоскость XY")
            color: pane.mutedC
            font.pixelSize: 13
        }
        Label {
            objectName: "modelError"
            visible: part.error.length > 0
            text: part.error
            color: pane.errC
            wrapMode: Text.WordWrap
            Layout.maximumWidth: 420
        }
        GridLayout {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            visible: !part.previewing && part.volume > 0
            columns: 2
            columnSpacing: 6
            rowSpacing: 6
            Button {
                objectName: "exportStl"
                text: qsTr("STL…")
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                onClicked: stlSave.open()
            }
            Button {
                objectName: "exportStep"
                text: qsTr("STEP…")
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                onClicked: stepSave.open()
            }
            Button {
                objectName: "export3mf"
                text: qsTr("3MF…")
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Layout.columnSpan: part.bodyCount > 1 ? 1 : 2
                onClicked: mfSave.open()
            }
            Button {
                objectName: "exportStlSet"
                visible: part.bodyCount > 1
                text: qsTr("STL набор…")
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                onClicked: stlSetSave.open()
            }
        }
        Label {
            objectName: "edgeSelectedHint"
            visible: !part.previewing && part.has_extrusion && part.selected_edge_count === 0
            text: qsTr("Коснитесь ребра в окне, чтобы выбрать его. Перетаскивание вращает камеру.")
            color: pane.mutedC
            font.pixelSize: 12
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            wrapMode: Text.WordWrap
        }
        Label {
            objectName: "selectedEdgeCount"
            visible: part.selected_edge_count > 0
            text: qsTr("Выбрано рёбер: %1").arg(part.selected_edge_count)
            color: pane.inkC
            font.pixelSize: 14
            font.weight: Font.Medium
            Layout.fillWidth: true
        }
        Button {
            objectName: "filletSelected"
            visible: !part.previewing && part.selected_edge_count > 0
            text: qsTr("Скруглить выбранные")
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            onClicked: part.begin_selected_fillet()
        }
        Button {
            objectName: "chamferSelected"
            visible: !part.previewing && part.selected_edge_count > 0
            text: qsTr("Снять фаску с выбранных")
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            onClicked: part.begin_selected_chamfer()
        }
        Button {
            objectName: "clearEdgeSelection"
            visible: !part.previewing && part.selected_edge_count > 0
            text: qsTr("Снять выделение")
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            onClicked: part.clear_edges()
        }
        Label {
            objectName: "edgeHint"
            visible: pane.edgeHint.length > 0
            text: pane.edgeHint
            color: pane.errC
            font.pixelSize: 12
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            wrapMode: Text.WordWrap
        }
        Repeater {
            model: part.features
            delegate: Button {
                required property var modelData
                readonly property bool constructionSelected: pane.selectedId === modelData.id
                objectName: modelData.kind === "sketch"
                    ? (modelData.id === "1" ? "constructionSketch" : "constructionSketch_" + modelData.id)
                    : modelData.kind === "extrusion" ? "constructionExtrusion" : "constructionCut_" + modelData.id
                text: modelData.title
                Layout.fillWidth: true
                implicitHeight: 44
                leftPadding: 12
                contentItem: Label {
                    text: "▱  " + parent.text
                    color: pane.inkC
                    elide: Text.ElideRight
                    verticalAlignment: Text.AlignVCenter
                }
                background: Rectangle {
                    radius: 6
                    color: parent.constructionSelected ? (pane.dark ? "#244d70" : "#dcecff")
                          : parent.down ? (pane.dark ? "#293b49" : "#e7eef5") : "transparent"
                }
                enabled: !part.previewing
                onClicked: {
                    pane.selectedId = modelData.id
                    if (modelData.kind !== "sketch") part.select_body(modelData.id)
                }
            }
        }
    }

        Rectangle {
            objectName: "parametersPanel"
            visible: !part.previewing
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            implicitHeight: parametersColumn.implicitHeight + 24
            radius: 8
            color: pane.dark ? "#1e2d38" : "#f3f7fa"
            border.color: pane.lineC
            ColumnLayout {
                id: parametersColumn
                anchors { left: parent.left; right: parent.right; top: parent.top; margins: 12 }
                spacing: 8
                Label {
                    text: qsTr("Параметры")
                    color: pane.inkC
                    font.pixelSize: 16
                    font.weight: Font.Medium
                }
                Label {
                    visible: parameterRows.count === 0
                    text: qsTr("Именованные значения в мм. Пример: h = 8, высота = h*2.")
                    color: pane.mutedC
                    font.pixelSize: 12
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    wrapMode: Text.WordWrap
                }
                Repeater {
                    id: parameterRows
                    model: part.parameters
                    delegate: RowLayout {
                        required property var modelData
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        Label {
                            text: modelData.name + " ="
                            color: pane.inkC
                            Layout.preferredWidth: 56
                            elide: Text.ElideRight
                        }
                        TextField {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            text: modelData.expression
                            inputMethodHints: Qt.ImhNoPredictiveText
                            selectByMouse: true
                            onEditingFinished: part.set_parameter(modelData.name, text)
                        }
                        Button {
                            implicitWidth: 40
                            implicitHeight: 36
                            text: "✕"
                            onClicked: part.remove_parameter(modelData.name)
                        }
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    TextField {
                        id: newParameterName
                        objectName: "newParameterName"
                        Layout.preferredWidth: 72
                        placeholderText: qsTr("имя")
                        inputMethodHints: Qt.ImhNoPredictiveText
                    }
                    TextField {
                        id: newParameterExpression
                        objectName: "newParameterExpression"
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        placeholderText: qsTr("выражение, мм")
                        inputMethodHints: Qt.ImhNoPredictiveText
                    }
                    Button {
                        objectName: "addParameter"
                        implicitWidth: 40
                        implicitHeight: 36
                        text: "+"
                        onClicked: {
                            if (part.set_parameter(newParameterName.text, newParameterExpression.text)) {
                                newParameterName.text = ""
                                newParameterExpression.text = ""
                            }
                        }
                    }
                }
            }
        }

        Rectangle {
            objectName: "constructionActions"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            implicitHeight: partControls.implicitHeight + 24
            radius: 8
            color: pane.dark ? "#1e2d38" : "#f3f7fa"
            border.color: pane.lineC
        ColumnLayout {
            id: partControls
            anchors { left: parent.left; right: parent.right; top: parent.top; margins: 12 }
            spacing: 10
            Label {
                visible: !part.previewing
                text: pane.selectedFeature ? qsTr("Выбрано: %1").arg(pane.selectedFeature.title) : qsTr("Построение")
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                color: pane.inkC
                font.pixelSize: 18
            }
            RowLayout {
                visible: pane.selectedFeature && !part.previewing
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                spacing: 6
                Button {
                    objectName: "featureMoveUp"
                    text: qsTr("Выше")
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    enabled: pane.selectedFeatureIndex > 0
                    onClicked: part.move_feature(pane.selectedId, -1)
                }
                Button {
                    objectName: "featureMoveDown"
                    text: qsTr("Ниже")
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    enabled: pane.selectedFeatureIndex >= 0
                             && pane.selectedFeatureIndex < part.features.length - 1
                    onClicked: part.move_feature(pane.selectedId, 1)
                }
            }

            Label {
                visible: !part.previewing && !part.has_extrusion
                text: sketch.profile_ready ? qsTr("Замкнутый контур готов к выдавливанию.")
                                          : qsTr("Для выдавливания нужен замкнутый контур без пересечений.")
                color: pane.mutedC
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
            }

            RowLayout {
                visible: !part.previewing && part.has_extrusion
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                spacing: 6
                Button {
                    objectName: "beginBodyPattern"
                    text: qsTr("Массив тела")
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    onClicked: {
                        bodyPatternCountX.text = "2"
                        bodyPatternCountY.text = "2"
                        bodyPatternStepX.text = "20"
                        bodyPatternStepY.text = "20"
                        bodyPatternDialog.open()
                    }
                }
                Button {
                    objectName: "beginBodyMirror"
                    text: qsTr("Зеркало тела")
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    onClicked: {
                        bodyMirrorAxis.currentIndex = 0
                        bodyMirrorDialog.open()
                    }
                }
            }
            Label {
                visible: part.previewing && part.preview_kind === "fillet"
                text: qsTr("Радиус скругления, мм")
                color: pane.mutedC
                Layout.fillWidth: true
            }
            TextField {
                id: filletRadius
                objectName: "filletRadius"
                visible: part.previewing && part.preview_kind === "fillet"
                Layout.fillWidth: true
                inputMethodHints: Qt.ImhFormattedNumbersOnly
                selectByMouse: true
                onTextEdited: {
                    const value = Number(text.replace(",", "."))
                    part.preview_fillet(value)
                }
            }
            Button {
                objectName: "confirmFillet"
                visible: part.previewing && part.preview_kind === "fillet"
                enabled: part.can_confirm
                text: qsTr("Применить")
                Layout.fillWidth: true
                onClicked: part.confirm()
            }

            Label {
                visible: part.previewing && part.preview_kind === "chamfer"
                text: qsTr("Размер фаски, мм")
                color: pane.mutedC
                Layout.fillWidth: true
            }
            TextField {
                id: chamferDistance
                objectName: "chamferDistance"
                visible: part.previewing && part.preview_kind === "chamfer"
                Layout.fillWidth: true
                inputMethodHints: Qt.ImhFormattedNumbersOnly
                selectByMouse: true
                onTextEdited: {
                    const value = Number(text.replace(",", "."))
                    part.preview_chamfer(value)
                }
            }
            Button {
                objectName: "confirmChamfer"
                visible: part.previewing && part.preview_kind === "chamfer"
                enabled: part.can_confirm
                text: qsTr("Применить")
                Layout.fillWidth: true
                onClicked: part.confirm()
            }

            Label {
                visible: !part.previewing
                text: qsTr("Где создать новый эскиз?")
                color: pane.mutedC
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
            }
            Button {
                objectName: "pickAnyFace"
                visible: part.has_extrusion && !part.previewing
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: qsTr("Выбрать грань в 3D")
                onClicked: pane.startFacePick()
            }
            Label {
                objectName: "planeHint"
                visible: pane.planeHint.length > 0
                text: pane.planeHint
                color: pane.mutedC
                font.pixelSize: 12
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                wrapMode: Text.WordWrap
            }
            Label {
                visible: pane.selectedPlane !== null
                text: qsTr("Смещение плоскости, мм")
                color: pane.mutedC
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                wrapMode: Text.WordWrap
            }
            TextField {
                id: offsetPlaneDistance
                objectName: "offsetPlaneDistance"
                visible: pane.selectedPlane !== null
                text: "0"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                inputMethodHints: Qt.ImhFormattedNumbersOnly
                selectByMouse: true
            }
            Button {
                objectName: "startMidPlanePick"
                visible: pane.selectedPlane !== null
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: qsTr("Средняя плоскость")
                onClicked: {
                    pane.midPlaneFirst = pane.selectedPlane
                    pane.selectedPlane = null
                    pane.holePlane = null
                    cad.clear_face_highlight()
                    pane.pickingPlane = true
                    pane.planeHint = qsTr("Выберите вторую плоскую грань: между ней и первой будет построена средняя плоскость.")
                }
            }
            Button {
                objectName: "pickedPlaneHole"
                visible: pane.selectedPlane !== null
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: qsTr("Отверстие")
                onClicked: {
                    pane.holePlane = pane.selectedPlane
                    holeDiameter.text = "6"
                    holeOffsetX.text = "0"
                    holeOffsetY.text = "0"
                    holeError.text = ""
                    holeDialog.open()
                }
            }
            RowLayout {
                visible: pane.selectedPlane !== null
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                spacing: 6
                Button {
                    objectName: "createPickedPlaneSketch"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: qsTr("Создать")
                    onClicked: {
                        const plane = pane.selectedPlane
                        pane.selectedPlane = null
                        pane.holePlane = null
                        pane.planeHint = ""
                        cad.clear_face_highlight()
                        const offset = Number(offsetPlaneDistance.text.replace(",", "."))
                        if (part.add_face_plane_sketch(plane, offset,
                                                       pane.selectedBodyId()))
                            pane.exitToSketch(false)
                    }
                }
                Button {
                    objectName: "cancelPickedPlane"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: qsTr("Отмена")
                    flat: true
                    onClicked: {
                        pane.selectedPlane = null
                        pane.holePlane = null
                        cad.clear_face_highlight()
                        pane.planeHint = qsTr("Выбор грани отменён.")
                    }
                }
            }
            Label {
                visible: !part.previewing
                text: qsTr("Быстрый выбор стороны")
                color: pane.mutedC
                font.pixelSize: 12
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                wrapMode: Text.WordWrap
            }
            ComboBox {
                id: supportSelection
                objectName: "supportSelection"
                visible: !part.previewing
                Layout.fillWidth: true
                textRole: "label"
                model: part.has_extrusion ? [
                    { label: qsTr("Сверху (+Z)"), value: "top" },
                    { label: qsTr("Снизу (−Z)"), value: "bottom" },
                    { label: qsTr("Спереди (−Y)"), value: "front" },
                    { label: qsTr("Сзади (+Y)"), value: "back" },
                    { label: qsTr("Справа (+X)"), value: "right" },
                    { label: qsTr("Слева (−X)"), value: "left" }
                ] : [
                    { label: "XY", value: "xy" },
                    { label: "XZ", value: "xz" },
                    { label: "YZ", value: "yz" }
                ]
                currentIndex: -1
                displayText: currentIndex < 0 ? (part.has_extrusion ? qsTr("Выберите сторону") : qsTr("Выберите плоскость")) : currentText
                onCurrentIndexChanged: {
                    if (currentIndex >= 0 && pane.selectedPlane !== null) {
                        pane.selectedPlane = null
                        pane.planeHint = ""
                        cad.clear_face_highlight()
                    }
                }
                onModelChanged: currentIndex = -1
                Component.onCompleted: currentIndex = -1
            }
            Label {
                objectName: "supportHint"
                visible: !part.previewing
                text: supportSelection.currentIndex < 0
                      ? qsTr("Быстрый вариант: выберите сторону и нажмите «На опоре» на панели слева.")
                      : qsTr("Нажмите «На опоре» на панели слева, чтобы начать эскиз.")
                color: pane.mutedC
                font.pixelSize: 12
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                wrapMode: Text.WordWrap
            }
            Button {
                objectName: "topFaceSketch"
                visible: part.has_extrusion && !part.previewing
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: qsTr("Эскиз на верхней грани")
                onClicked: if (part.add_top_sketch()) pane.exitToSketch(false)
            }
            Label {
                visible: !part.previewing && part.has_extrusion
                text: qsTr("Для списка сторон: плоскость проходит по крайней точке детали, даже если там нет грани.")
                color: pane.mutedC
                font.pixelSize: 12
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                wrapMode: Text.WordWrap
            }



            Label {
                visible: part.previewing && part.preview_kind === "cut"
                text: qsTr("Глубина: через всё тело")
                color: pane.mutedC
            }
            Label {
                visible: part.previewing && part.preview_kind === "cut_depth"
                text: qsTr("Глубина, мм")
                color: pane.mutedC
                Layout.fillWidth: true
            }
            TextField {
                id: cutDepth
                objectName: "cutDepth"
                visible: part.previewing && part.preview_kind === "cut_depth"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                inputMethodHints: Qt.ImhNoPredictiveText
                selectByMouse: true
                text: "1"
                onTextEdited: part.preview_cut_depth(text)
                onAccepted: confirmCutDepth.clicked()
            }
            RowLayout {
                visible: part.volume > 0 && !part.previewing
                Layout.fillWidth: true
                Label {
                    text: qsTr("Зазор, мм")
                    color: pane.mutedC
                    Layout.fillWidth: true
                }
                TextField {
                    id: clearanceInput
                    objectName: "clearanceInput"
                    Layout.preferredWidth: 96
                    inputMethodHints: Qt.ImhFormattedNumbersOnly
                    selectByMouse: true
                    text: String(part.clearance)
                    onEditingFinished: part.set_clearance(Number(text))
                }
            }
            RowLayout {
                visible: pane.selectedFeature && pane.selectedFeature.kind === "pattern"
                Layout.fillWidth: true
                Label { text: qsTr("Шаблон"); color: pane.mutedC }
                TextField {
                    id: patternCount
                    objectName: "patternCount"
                    Layout.preferredWidth: 64
                    text: pane.selectedFeature ? String(pane.selectedFeature.count) : "2"
                }
                Label { text: qsTr("Шаг, °"); color: pane.mutedC }
                TextField {
                    id: patternStep
                    objectName: "patternStep"
                    Layout.preferredWidth: 80
                    text: pane.selectedFeature ? String(pane.selectedFeature.step) : "90"
                }
                Button {
                    objectName: "patternApply"
                    text: qsTr("Применить")
                    onClicked: part.set_pattern_parameters(
                        pane.selectedId, Number(patternCount.text),
                        Number(patternStep.text))
                }
            }
            RowLayout {
                visible: pane.selectedFeature && pane.selectedFeature.kind === "mirror"
                Layout.fillWidth: true
                Label { text: qsTr("Зеркало"); color: pane.mutedC }
                Button {
                    objectName: "mirrorX"
                    text: qsTr("X")
                    onClicked: part.set_mirror_axis(pane.selectedId, true)
                }
                Button {
                    objectName: "mirrorY"
                    text: qsTr("Y")
                    onClicked: part.set_mirror_axis(pane.selectedId, false)
                }
            }
            RowLayout {
                visible: pane.selectedFeature && pane.selectedFeature.kind === "text"
                Layout.fillWidth: true
                Label { text: qsTr("Текст"); color: pane.mutedC }
                TextField {
                    id: textPatternValue
                    objectName: "textPatternValue"
                    Layout.preferredWidth: 110
                    text: pane.selectedFeature ? String(pane.selectedFeature.text) : "PASTA"
                }
                TextField {
                    id: textPatternHeight
                    objectName: "textPatternHeight"
                    Layout.preferredWidth: 64
                    text: pane.selectedFeature ? String(pane.selectedFeature.height) : "12"
                }
                Button {
                    objectName: "textPatternApply"
                    text: qsTr("Применить")
                    onClicked: part.set_text_parameters(
                        pane.selectedId, textPatternValue.text,
                        Number(textPatternHeight.text))
                }
            }
            RowLayout {
                visible: pane.selectedFeature
                         && pane.selectedFeature.kind === "fillet"
                         && !part.previewing
                Layout.fillWidth: true
                Label {
                    text: qsTr("Радиус, мм")
                    color: pane.mutedC
                    Layout.fillWidth: true
                }
                TextField {
                    id: featureRadius
                    objectName: "featureRadius"
                    Layout.preferredWidth: 80
                    inputMethodHints: Qt.ImhFormattedNumbersOnly
                    selectByMouse: true
                    text: pane.selectedFeature ? String(pane.selectedFeature.radius) : ""
                }
                Button {
                    objectName: "featureRadiusApply"
                    text: qsTr("Применить")
                    onClicked: part.set_fillet_radius(
                        pane.selectedId,
                        Number(featureRadius.text.replace(",", ".")))
                }
            }
            RowLayout {
                visible: pane.selectedFeature
                         && pane.selectedFeature.kind === "chamfer"
                         && !part.previewing
                Layout.fillWidth: true
                Label {
                    text: qsTr("Размер фаски, мм")
                    color: pane.mutedC
                    Layout.fillWidth: true
                }
                TextField {
                    id: featureDistance
                    objectName: "featureDistance"
                    Layout.preferredWidth: 80
                    inputMethodHints: Qt.ImhFormattedNumbersOnly
                    selectByMouse: true
                    text: pane.selectedFeature ? String(pane.selectedFeature.distance) : ""
                }
                Button {
                    objectName: "featureDistanceApply"
                    text: qsTr("Применить")
                    onClicked: part.set_chamfer_distance(
                        pane.selectedId,
                        Number(featureDistance.text.replace(",", ".")))
                }
            }
            ColumnLayout {
                visible: pane.selectedFeature
                         && pane.selectedFeature.kind === "shell"
                         && !part.previewing
                Layout.fillWidth: true
                spacing: 6
                RowLayout {
                    Layout.fillWidth: true
                    Label {
                        text: qsTr("Толщина, мм")
                        color: pane.mutedC
                        Layout.fillWidth: true
                    }
                    TextField {
                        id: shellFeatureThickness
                        objectName: "shellFeatureThickness"
                        Layout.preferredWidth: 80
                        inputMethodHints: Qt.ImhFormattedNumbersOnly
                        selectByMouse: true
                        text: pane.selectedFeature ? String(pane.selectedFeature.thickness) : ""
                    }
                    Button {
                        objectName: "shellFeatureApply"
                        text: qsTr("Применить")
                        onClicked: part.set_shell_parameters(
                            pane.selectedId,
                            Number(shellFeatureThickness.text.replace(",", ".")),
                            shellFeatureOpening.currentIndex)
                    }
                }
                ComboBox {
                    id: shellFeatureOpening
                    objectName: "shellFeatureOpening"
                    Layout.fillWidth: true
                    currentIndex: pane.selectedFeature
                                  && pane.selectedFeature.kind === "shell"
                                  ? pane.selectedFeature.opening : 0
                    model: [qsTr("Сверху"), qsTr("Снизу"), qsTr("Спереди"),
                            qsTr("Сзади"), qsTr("Справа"), qsTr("Слева")]
                }
            }

            Label {
                visible: part.previewing && part.preview_kind === "extrusion"
                text: qsTr("Высота, мм")
                color: pane.mutedC
                font.pixelSize: 12
            }
            ColumnLayout {
                spacing: 8
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                TextField {
                    id: heightInput
                    objectName: "heightInput"
                    visible: part.previewing && part.preview_kind === "extrusion"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: "10"
                    inputMethodHints: Qt.ImhNoPredictiveText
                    selectByMouse: true
                    color: pane.inkC
                    onTextEdited: part.preview_height(text)
                    onAccepted: part.previewing && part.can_confirm ? confirmExtrusion.clicked()
                                                                    : changeHeight.clicked()
                }
                Button {
                    objectName: "extrusionDirection"
                    visible: part.previewing && part.preview_kind === "extrusion"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: part.extrusion_reversed ? qsTr("Направление: внутрь")
                                                  : qsTr("Направление: наружу")
                    onClicked: part.set_extrusion_direction(!part.extrusion_reversed)
                }
                Button {
                    id: confirmExtrusion
                    objectName: "confirmExtrusion"
                    visible: part.previewing && part.preview_kind === "extrusion"
                    enabled: part.can_confirm
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: qsTr("Выдавить")
                    onClicked: part.confirm()
                }
                Button {
                    objectName: "confirmCut"
                    visible: part.previewing && part.preview_kind === "cut"
                    enabled: part.can_confirm
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: qsTr("Применить")
                    onClicked: part.confirm()
                }
                Button {
                    id: confirmCutDepth
                    objectName: "confirmCutDepth"
                    visible: part.previewing && part.preview_kind === "cut_depth"
                    enabled: part.can_confirm
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: qsTr("Применить")
                    onClicked: part.confirm()
                }

                Button {
                    objectName: "cancelExtrusion"
                    visible: part.previewing
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: qsTr("Отмена")
                    onClicked: part.cancel()
                }

            }
        }
        }
            }
        }
    }

    RowLayout {
        anchors { left: partToolRail.right; bottom: parent.bottom; margins: 16 }
        spacing: 8
        // Standard orientations (part-workflow.adoc): camera-only, refit body.
        RowLayout {
            visible: pane.width >= 1000
            spacing: 0
            Repeater {
                model: [
                    { name: "top", label: qsTr("Сверху") },
                    { name: "front", label: qsTr("Спереди") },
                    { name: "right", label: qsTr("Справа") },
                    { name: "iso", label: qsTr("Изометрия") }
                ]
                delegate: AbstractButton {
                    required property var modelData
                    objectName: "view_" + modelData.name
                    text: modelData.label
                    implicitHeight: 40
                    leftPadding: 12
                    rightPadding: 12
                    onClicked: cad.set_standard_view(modelData.name)
                    contentItem: Label {
                        text: parent.text
                        color: pane.dark ? "#cfe3f7" : "#1d3b5a"
                        font.pixelSize: 13
                        font.weight: Font.Medium
                        verticalAlignment: Text.AlignVCenter
                    }
                    background: Rectangle {
                        radius: 4
                        color: parent.pressed ? (pane.dark ? "#26323d" : "#e1e8ef")
                                              : (pane.dark ? "#1c262f" : "#f4f6f9")
                        border.color: pane.lineC
                    }
                }
            }
        }
        Button {
            objectName: "fitAll"
            text: qsTr("Вписать")
            onClicked: cad.fit_all()
        }
    }

    Label {
        visible: pane.width >= 1100
        anchors { horizontalCenter: parent.horizontalCenter; top: parent.top; topMargin: 18 }
        text: part.has_extrusion
              ? qsTr("Короткое касание ребра — выбрать · Перетаскивание — вращение · Колесо — масштаб")
              : qsTr("Левая кнопка — вращение · Правая / средняя — сдвиг · Колесо — масштаб")
        color: pane.mutedC
        font.pixelSize: 12
    }

    // Docked on the right instead of covering the model: the viewport shrinks
    // to the panel edge, so the live 3D preview stays visible while AI builds.
    Rectangle {
        id: aiPanel
        objectName: "aiPanel"
        visible: pane.aiOpen
        width: Math.min(420, Math.max(300, pane.width - 360))
        anchors {
            right: parent.right
            top: parent.top
            bottom: parent.bottom
            margins: 8
        }
        radius: 12
        color: pane.surfaceC
        border.color: pane.lineC
        z: 4

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 16
            spacing: 8

            RowLayout {
                Layout.fillWidth: true
                Label {
                    text: qsTr("AI-построение детали")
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
                    visible: typeof ai !== "undefined"
                    onClicked: {
                        ai.clear_conversation()
                        aiGoal.text = ""
                    }
                }
                Button {
                    objectName: "aiClose"
                    text: qsTr("Закрыть")
                    Layout.minimumWidth: 0
                    onClicked: pane.aiOpen = false
                }
            }

            Label {
                text: qsTr("Опишите деталь или изменение. Модель покажет предпросмотр до применения.")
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
                ListView {
                    id: aiConversation
                    objectName: "aiConversation"
                    anchors.fill: parent
                    clip: true
                    spacing: 8
                    model: typeof ai !== "undefined" ? ai.conversation : []
                    onCountChanged: positionViewAtEnd()
                    footer: Label {
                        width: ListView.view.width
                        visible: typeof ai !== "undefined" && ai.streamingText.length > 0
                        text: typeof ai !== "undefined" ? ai.streamingText : ""
                        color: pane.mutedC
                        font.pixelSize: 12
                        wrapMode: Text.WordWrap
                    }
                    delegate: Rectangle {
                        width: Math.min(ListView.view.width * 0.88,
                                        Math.max(80, messageText.implicitWidth + 24))
                        height: messageText.implicitHeight + 16
                        x: modelData.role === "user" ? ListView.view.width - width : 0
                        radius: 12
                        color: modelData.role === "user" ? pane.primaryC
                                                            : pane.surfaceC
                        border.color: modelData.role === "user" ? pane.primaryC
                                                                : pane.lineC
                        Label {
                            id: messageText
                            anchors.centerIn: parent
                            width: parent.width - 20
                            text: modelData.text
                            color: modelData.role === "user" ? pane.onPrimaryC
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
                    text: qsTr("Начните диалог: опишите деталь или попросите изменить текущую.")
                    color: pane.mutedC
                    wrapMode: Text.WordWrap
                }
            }

            Label {
                objectName: "aiStatus"
                visible: typeof ai !== "undefined" && ai.status.length > 0
                text: typeof ai !== "undefined" ? ai.status : ""
                color: pane.mutedC
                font.pixelSize: 12
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
                Layout.minimumWidth: 0
            }
            Label {
                objectName: "aiError"
                visible: typeof ai !== "undefined" && ai.error.length > 0
                text: typeof ai !== "undefined" ? ai.error : ""
                color: pane.errC
                font.pixelSize: 12
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
                Layout.minimumWidth: 0
            }
            Label {
                objectName: "aiImageHint"
                visible: pane.aiImageHint.length > 0
                text: pane.aiImageHint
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
                    enabled: typeof ai !== "undefined" && !ai.running
                    onClicked: aiImageDialog.open()
                }
                Button {
                    objectName: "aiPasteImage"
                    text: qsTr("Вставить")
                    enabled: typeof ai !== "undefined" && !ai.running
                    onClicked: {
                        const path = ai.clipboard_image_path()
                        if (path.length > 0) {
                            pane.aiImagePath = path
                            pane.aiImageHint = ""
                        } else {
                            pane.aiImageHint = qsTr("В буфере нет изображения")
                        }
                    }
                }
                Label {
                    objectName: "aiImageName"
                    visible: pane.aiImagePath.length > 0
                    text: pane.aiImagePath.substring(pane.aiImagePath.lastIndexOf("/") + 1)
                    color: pane.mutedC
                    elide: Text.ElideMiddle
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                }
                Button {
                    objectName: "aiClearImage"
                    visible: pane.aiImagePath.length > 0
                    text: qsTr("Убрать")
                    onClicked: {
                        pane.aiImagePath = ""
                        pane.aiImageHint = ""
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
                        if ((event.modifiers & Qt.ControlModifier) && event.key === Qt.Key_V) {
                            const path = ai.clipboard_image_path()
                            if (path.length > 0) {
                                pane.aiImagePath = path
                                pane.aiImageHint = ""
                                event.accepted = true
                            }
                        }
                        if ((event.modifiers & Qt.ControlModifier) &&
                            (event.key === Qt.Key_Return || event.key === Qt.Key_Enter)) {
                            pane.sendAiMessage()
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
                    enabled: typeof ai !== "undefined" && !ai.running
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
                    onClicked: pane.sendAiMessage()
                }
                Button {
                    objectName: "aiClearPreview"
                    text: qsTr("Отменить")
                    visible: typeof ai !== "undefined" && (ai.running || ai.previewing)
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    onClicked: {
                        ai.cancel()
                        pane.aiOpen = false
                    }
                }
            }

            Button {
                objectName: "aiApply"
                text: qsTr("Применить")
                visible: typeof ai !== "undefined" && ai.previewing && !ai.running
                enabled: typeof ai !== "undefined" && ai.can_apply
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                onClicked: {
                    ai.apply()
                    pane.aiOpen = false
                }
            }
        }
    }



    Dialog {
        id: layersDialog
        objectName: "layersDialog"
        title: qsTr("Слои и материалы")
        modal: false
        width: 320
        standardButtons: Dialog.NoButton
        contentItem: ColumnLayout {
            id: layersColumn
            spacing: 6
            Label { text: qsTr("Слои и материалы · видимость и вложенность"); color: pane.mutedC }
            Label {
                Layout.fillWidth: true
                text: qsTr("Цвет и имя слоя задают материал тела в 3MF. Цвет тела берётся со слоя его последней фичи.")
                color: pane.mutedC
                font.pixelSize: 11
                wrapMode: Text.WordWrap
            }
            ColumnLayout {
                id: layersList
                Layout.fillWidth: true
                spacing: 2
                Repeater {
                    model: part.layers
                    delegate: Item {
                        required property var modelData
                        width: layersList.width
                        height: 30
                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: modelData.depth * 16
                            spacing: 4
                            ToolButton {
                                objectName: "layerEye_" + modelData.name
                                text: modelData.effectiveVisible ? "◉" : "○"
                                onClicked: part.set_layer_visible(modelData.name,
                                                                 !modelData.visible)
                            }
                            Rectangle {
                                objectName: "layerColor_" + modelData.name
                                width: 16
                                height: 16
                                radius: 3
                                color: modelData.color
                                border.color: pane.lineC
                                MouseArea {
                                    anchors.fill: parent
                                    onClicked: {
                                        pane.layerColorName = modelData.name
                                        layerColorDialog.selectedColor = modelData.color
                                        layerColorDialog.open()
                                    }
                                }
                            }
                            Label {
                                text: modelData.name
                                Layout.fillWidth: true
                                elide: Text.ElideRight
                            }
                        }
                    }
                }
            }
            RowLayout {
                TextField {
                    id: newLayerName
                    objectName: "newLayerName"
                    placeholderText: qsTr("Новый слой")
                    Layout.fillWidth: true
                }
                ComboBox {
                    id: layerParent
                    objectName: "layerParent"
                    Layout.preferredWidth: 110
                    model: part.layers
                    textRole: "name"
                }
                Button {
                    objectName: "addLayer"
                    text: qsTr("+")
                    onClicked: {
                        const parent = layerParent.currentIndex >= 0
                            ? layerParent.model[layerParent.currentIndex].name : ""
                        if (part.add_layer(newLayerName.text, "#22C55EFF", parent))
                            newLayerName.text = ""
                    }
                }
            }
            Label { text: qsTr("Слой выбранной фичи"); color: pane.mutedC }
            RowLayout {
                ComboBox {
                    id: featureLayer
                    objectName: "featureLayer"
                    Layout.fillWidth: true
                    model: part.layers
                    textRole: "name"
                }
                Button {
                    objectName: "assignLayer"
                    text: qsTr("Назначить")
                    onClicked: {
                        if (featureLayer.currentIndex >= 0)
                            part.set_feature_layer(pane.selectedId,
                                featureLayer.model[featureLayer.currentIndex].name)
                    }
                }
            }
            Button { text: qsTr("Закрыть"); Layout.fillWidth: true; onClicked: layersDialog.close() }
        }
    }
    Dialog {
        id: booleanDialog
        objectName: "booleanDialog"
        title: qsTr("Булева операция")
        modal: true
        width: 340
        standardButtons: Dialog.NoButton
        contentItem: ColumnLayout {
            spacing: 8
            Label { text: qsTr("Первое тело"); color: pane.mutedC }
            ComboBox {
                id: booleanA
                objectName: "booleanA"
                Layout.fillWidth: true
                model: part.features
                textRole: "title"
            }
            Label { text: qsTr("Второе тело"); color: pane.mutedC }
            ComboBox {
                id: booleanB
                objectName: "booleanB"
                Layout.fillWidth: true
                model: part.features
                textRole: "title"
            }
            RowLayout {
                Layout.fillWidth: true
                Button {
                    objectName: "booleanUnion"
                    text: qsTr("Объединить")
                    Layout.fillWidth: true
                    onClicked: {
                        const a = part.features[booleanA.currentIndex]
                        const b = part.features[booleanB.currentIndex]
                        if (a && b && part.boolean_bodies(a.id, b.id, false))
                            booleanDialog.close()
                    }
                }
                Button {
                    objectName: "booleanCut"
                    text: qsTr("Вычесть")
                    Layout.fillWidth: true
                    onClicked: {
                        const a = part.features[booleanA.currentIndex]
                        const b = part.features[booleanB.currentIndex]
                        if (a && b && part.boolean_bodies(a.id, b.id, true))
                            booleanDialog.close()
                    }
                }
                Button { text: qsTr("Отмена"); onClicked: booleanDialog.close() }
            }
        }
    }

    Dialog {
        id: textDialog
        objectName: "textDialog"
        title: qsTr("Текст на детали")
        modal: true
        width: 340
        standardButtons: Dialog.NoButton
        contentItem: ColumnLayout {
            spacing: 8
            Label { text: qsTr("Блочный deboss на верхней грани"); color: pane.mutedC }
            TextField { id: textValue; objectName: "textValue"; text: "PASTA" }
            GridLayout {
                columns: 2
                Layout.fillWidth: true
                Label { text: qsTr("Высота") }
                TextField { id: textHeight; objectName: "textHeight"; text: "12" }
                Label { text: qsTr("Глубина") }
                TextField { id: textDepth; objectName: "textDepth"; text: "1" }
            }
            CheckBox {
                id: textRaised
                objectName: "textRaised"
                text: qsTr("Выступающая (emboss)")
            }
            ComboBox {
                id: textFace
                objectName: "textFace"
                Layout.fillWidth: true
                model: ["top", "front", "back", "left", "right", "bottom"]
            }
            RowLayout {
                Layout.fillWidth: true
                Button {
                    objectName: "textAdd"
                    text: qsTr("Вырезать")
                    Layout.fillWidth: true
                    onClicked: {
                        const height = Number(textHeight.text)
                        const depth = Number(textDepth.text)
                        if (!Number.isFinite(height) || !Number.isFinite(depth)) return
                        if (part.add_parametric_text(textValue.text, height,
                                                     depth, textRaised.checked,
                                                     textFace.currentText))
                            textDialog.close()
                    }
                }
                Button { text: qsTr("Отмена"); onClicked: textDialog.close() }
            }
        }
    }

    FileDialog {
        id: contourOpen
        title: qsTr("Импорт SVG/DXF")
        fileMode: FileDialog.OpenFile
        nameFilters: [qsTr("Контуры (*.svg *.dxf)")]
        onAccepted: part.import_contour(pane.selectedId,
                                        selectedFile.toString())
    }
    FileDialog {
        id: artworkOpen
        objectName: "artworkOpen"
        title: qsTr("Импорт SVG по цветам")
        fileMode: FileDialog.OpenFile
        nameFilters: [qsTr("SVG (*.svg)")]
        onAccepted: part.import_artwork_regions(pane.selectedId,
                                                selectedFile.toString())
    }
    FileDialog {
        id: imageTraceOpen
        objectName: "imageTraceOpen"
        title: qsTr("Изображение для трассировки")
        fileMode: FileDialog.OpenFile
        nameFilters: [qsTr("Изображения (*.png *.jpg *.jpeg *.webp *.bmp)")]
        onAccepted: imageTraceFile.text = selectedFile.toString()
    }

    Dialog {
        id: imageTraceDialog
        objectName: "imageTraceDialog"
        title: qsTr("Трассировка изображения")
        modal: true
        width: 430
        standardButtons: Dialog.NoButton
        contentItem: ColumnLayout {
            spacing: 8
            Label {
                text: qsTr("Каждая связная область выбранной полярности станет отдельным эскизом на опоре выбранного эскиза.")
                color: pane.mutedC
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }
            RowLayout {
                Layout.fillWidth: true
                TextField {
                    id: imageTraceFile
                    objectName: "imageTraceFile"
                    Layout.fillWidth: true
                    placeholderText: qsTr("PNG, JPEG, WebP или BMP")
                }
                Button {
                    objectName: "imageTraceBrowse"
                    text: qsTr("…")
                    onClicked: imageTraceOpen.open()
                }
            }
            GridLayout {
                columns: 2
                Layout.fillWidth: true
                Label { text: qsTr("Ширина, мм") }
                TextField {
                    id: imageTraceWidth
                    objectName: "imageTraceWidth"
                    text: "50"
                }
            }
            CheckBox {
                id: imageTraceAll
                objectName: "imageTraceAll"
                text: qsTr("Все области (иначе только крупнейшая)")
                checked: true
            }
            CheckBox {
                id: imageTraceInvert
                objectName: "imageTraceInvert"
                text: qsTr("Инвертировать (светлый объект)")
                checked: false
            }
            CheckBox {
                id: imageTraceExcludeBorder
                objectName: "imageTraceExcludeBorder"
                text: qsTr("Исключать касающиеся края")
                checked: true
            }
            Label {
                id: imageTraceError
                objectName: "imageTraceError"
                visible: text.length > 0
                color: "#c62828"
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }
            RowLayout {
                Layout.fillWidth: true
                Button {
                    objectName: "imageTraceApply"
                    text: qsTr("Трассировать")
                    Layout.fillWidth: true
                    onClicked: {
                        const width = Number(imageTraceWidth.text)
                        if (!Number.isFinite(width) || width <= 0) {
                            imageTraceError.text = qsTr("Ширина должна быть положительной")
                            return
                        }
                        if (part.add_image_trace_sketches(
                                pane.selectedId, imageTraceFile.text, width,
                                imageTraceAll.checked, imageTraceInvert.checked,
                                imageTraceExcludeBorder.checked))
                            imageTraceDialog.close()
                        else
                            imageTraceError.text = part.error
                    }
                }
                Button {
                    text: qsTr("Отмена")
                    onClicked: imageTraceDialog.close()
                }
            }
        }
        onOpened: imageTraceError.text = ""
    }

    Dialog {
        id: offsetDialog
        objectName: "offsetDialog"
        title: qsTr("Смещение контура")
        modal: true
        width: 380
        standardButtons: Dialog.NoButton
        contentItem: ColumnLayout {
            spacing: 8
            Label {
                text: qsTr("Положительное расстояние расширяет материал (внешние контуры наружу, отверстия внутрь), отрицательное — сжимает.")
                color: pane.mutedC
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }
            GridLayout {
                columns: 2
                Layout.fillWidth: true
                Label { text: qsTr("Расстояние, мм") }
                TextField {
                    id: offsetDistance
                    objectName: "offsetDistance"
                    text: "0.2"
                }
            }
            CheckBox {
                id: offsetRound
                objectName: "offsetRound"
                text: qsTr("Скруглённые углы")
                checked: true
            }
            Label {
                id: offsetError
                objectName: "offsetError"
                visible: text.length > 0
                color: "#c62828"
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }
            RowLayout {
                Layout.fillWidth: true
                Button {
                    objectName: "offsetApply"
                    text: qsTr("Сместить")
                    Layout.fillWidth: true
                    onClicked: {
                        if (part.offset_sketch(pane.selectedId,
                                               Number(offsetDistance.text),
                                               offsetRound.checked))
                            offsetDialog.close()
                        else
                            offsetError.text = part.error
                    }
                }
                Button {
                    text: qsTr("Отмена")
                    onClicked: offsetDialog.close()
                }
            }
        }
        onOpened: offsetError.text = ""
    }

    Dialog {
        id: gearDialog
        objectName: "gearDialog"
        title: qsTr("Шестерня")
        modal: true
        width: 400
        standardButtons: Dialog.NoButton
        onOpened: gearError.text = ""
        contentItem: ColumnLayout {
            spacing: 8
            Label {
                text: qsTr("Прямозубая шестерня с эвольвентным приближением (20°). Создаётся обычными эскизом, выдавливанием и вырезами.")
                color: pane.mutedC
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
            }
            GridLayout {
                Layout.fillWidth: true
                columns: 2
                columnSpacing: 8
                rowSpacing: 6
                Label { text: qsTr("Число зубьев") }
                TextField {
                    id: gearTeeth
                    objectName: "gearTeeth"
                    text: "18"
                    Layout.fillWidth: true
                    inputMethodHints: Qt.ImhDigitsOnly
                    selectByMouse: true
                }
                Label { text: qsTr("Модуль, мм") }
                TextField {
                    id: gearModule
                    objectName: "gearModule"
                    text: "1.5"
                    Layout.fillWidth: true
                    inputMethodHints: Qt.ImhFormattedNumbersOnly
                    selectByMouse: true
                }
                Label { text: qsTr("Ширина венца, мм") }
                TextField {
                    id: gearFaceWidth
                    objectName: "gearFaceWidth"
                    text: "14"
                    Layout.fillWidth: true
                    inputMethodHints: Qt.ImhFormattedNumbersOnly
                    selectByMouse: true
                }
                Label { text: qsTr("Отверстие, Ø мм") }
                TextField {
                    id: gearBore
                    objectName: "gearBore"
                    text: "12.4"
                    Layout.fillWidth: true
                    inputMethodHints: Qt.ImhFormattedNumbersOnly
                    selectByMouse: true
                }
                Label { text: qsTr("Ступица, Ø мм") }
                TextField {
                    id: gearHubDiameter
                    objectName: "gearHubDiameter"
                    text: "22"
                    Layout.fillWidth: true
                    inputMethodHints: Qt.ImhFormattedNumbersOnly
                    selectByMouse: true
                }
                Label { text: qsTr("Выступ ступицы, мм") }
                TextField {
                    id: gearHubProtrusion
                    objectName: "gearHubProtrusion"
                    text: "2"
                    Layout.fillWidth: true
                    inputMethodHints: Qt.ImhFormattedNumbersOnly
                    selectByMouse: true
                }
            }
            Label {
                objectName: "gearSizeHint"
                color: pane.mutedC
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: {
                    const z = Number(gearTeeth.text.replace(",", "."))
                    const m = Number(gearModule.text.replace(",", "."))
                    if (!Number.isFinite(z) || !Number.isFinite(m) || z <= 0 || m <= 0)
                        return qsTr("Диаметры рассчитываются по числу зубьев и модулю.")
                    return qsTr("Делительный Ø %1 мм · наружный Ø %2 мм")
                        .arg(Number((z * m).toFixed(3)))
                        .arg(Number((m * (z + 2)).toFixed(3)))
                }
            }
            Label {
                id: gearError
                objectName: "gearError"
                visible: text.length > 0
                color: pane.errC
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
            }
            RowLayout {
                Layout.fillWidth: true
                Button {
                    objectName: "gearApply"
                    text: qsTr("Создать")
                    Layout.fillWidth: true
                    onClicked: {
                        const teeth = Number(gearTeeth.text.replace(",", "."))
                        const module = Number(gearModule.text.replace(",", "."))
                        const faceWidth = Number(gearFaceWidth.text.replace(",", "."))
                        const bore = Number(gearBore.text.replace(",", "."))
                        const hubDiameter = Number(gearHubDiameter.text.replace(",", "."))
                        const hubProtrusion = Number(gearHubProtrusion.text.replace(",", "."))
                        if (![teeth, module, faceWidth, bore, hubDiameter, hubProtrusion].every(Number.isFinite)
                                || !Number.isInteger(teeth)) {
                            gearError.text = qsTr("Введите корректные числа; число зубьев должно быть целым.")
                            return
                        }
                        if (part.add_gear(teeth, module, faceWidth, bore,
                                          hubDiameter, hubProtrusion)) {
                            gearError.text = ""
                            gearDialog.close()
                        } else {
                            gearError.text = part.error.length
                                    ? part.error : qsTr("Не удалось создать шестерню.")
                        }
                    }
                }
                Button {
                    objectName: "gearCancel"
                    text: qsTr("Отмена")
                    Layout.fillWidth: true
                    onClicked: gearDialog.close()
                }
            }
        }
    }

    Dialog {
        id: shellDialog
        objectName: "shellDialog"
        title: qsTr("Оболочка тела")
        modal: true
        width: 340
        standardButtons: Dialog.NoButton
        contentItem: ColumnLayout {
            spacing: 8
            Label {
                text: qsTr("Полость внутрь; наружные габариты сохраняются.")
                color: pane.mutedC
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
            }
            Label { text: qsTr("Толщина стенки, мм") }
            TextField {
                id: shellThickness
                objectName: "shellThickness"
                text: "2"
                Layout.fillWidth: true
                inputMethodHints: Qt.ImhFormattedNumbersOnly
                selectByMouse: true
            }
            Label { text: qsTr("Открытая сторона") }
            ComboBox {
                id: shellOpening
                objectName: "shellOpening"
                Layout.fillWidth: true
                currentIndex: 0
                model: [qsTr("Сверху"), qsTr("Снизу"), qsTr("Спереди"),
                        qsTr("Сзади"), qsTr("Справа"), qsTr("Слева")]
            }
            RowLayout {
                Layout.fillWidth: true
                Button {
                    objectName: "shellApply"
                    text: qsTr("Применить")
                    Layout.fillWidth: true
                    onClicked: {
                        const thickness = Number(shellThickness.text.replace(",", "."))
                        if (!Number.isFinite(thickness)) return
                        if (part.add_shell(thickness, shellOpening.currentIndex,
                                           pane.selectedBodyId()))
                            shellDialog.close()
                    }
                }
                Button {
                    objectName: "shellCancel"
                    text: qsTr("Отмена")
                    Layout.fillWidth: true
                    onClicked: shellDialog.close()
                }
            }
        }
    }

    Dialog {
        id: holeDialog
        objectName: "holeDialog"
        title: qsTr("Сквозное отверстие")
        modal: true
        width: 340
        standardButtons: Dialog.NoButton
        contentItem: ColumnLayout {
            spacing: 8
            Label {
                text: qsTr("Отверстие идёт насквозь по нормали выбранной грани.")
                color: pane.mutedC
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
            }
            Label { text: qsTr("Диаметр, мм") }
            TextField {
                id: holeDiameter
                objectName: "holeDiameter"
                text: "6"
                Layout.fillWidth: true
                inputMethodHints: Qt.ImhFormattedNumbersOnly
                selectByMouse: true
            }
            RowLayout {
                Layout.fillWidth: true
                Label { text: qsTr("Смещение X, мм") }
                TextField {
                    id: holeOffsetX
                    objectName: "holeOffsetX"
                    text: "0"
                    Layout.preferredWidth: 80
                    inputMethodHints: Qt.ImhFormattedNumbersOnly
                    selectByMouse: true
                }
                Label { text: qsTr("Y, мм") }
                TextField {
                    id: holeOffsetY
                    objectName: "holeOffsetY"
                    text: "0"
                    Layout.preferredWidth: 80
                    inputMethodHints: Qt.ImhFormattedNumbersOnly
                    selectByMouse: true
                }
            }
            Label {
                id: holeError
                objectName: "holeError"
                visible: text.length > 0
                color: "#c62828"
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
            }
            RowLayout {
                Layout.fillWidth: true
                Button {
                    objectName: "holeApply"
                    text: qsTr("Создать")
                    Layout.fillWidth: true
                    onClicked: {
                        const diameter = Number(holeDiameter.text.replace(",", "."))
                        const offsetX = Number(holeOffsetX.text.replace(",", "."))
                        const offsetY = Number(holeOffsetY.text.replace(",", "."))
                        if (![diameter, offsetX, offsetY].every(Number.isFinite)) {
                            holeError.text = qsTr("Введите корректные числа.")
                            return
                        }
                        if (part.add_through_hole(pane.holePlane, diameter,
                                                   offsetX, offsetY,
                                                   pane.selectedBodyId())) {
                            holeDialog.close()
                            pane.holePlane = null
                            pane.selectedPlane = null
                            pane.planeHint = ""
                            cad.clear_face_highlight()
                        } else {
                            holeError.text = part.error
                        }
                    }
                }
                Button {
                    objectName: "holeCancel"
                    text: qsTr("Отмена")
                    Layout.fillWidth: true
                    onClicked: {
                        holeDialog.close()
                        pane.holePlane = null
                        holeError.text = ""
                    }
                }
            }
        }
    }

    Dialog {
        id: bodyMirrorDialog
        objectName: "bodyMirrorDialog"
        title: qsTr("Зеркало тела")
        modal: true
        width: 340
        standardButtons: Dialog.NoButton
        contentItem: ColumnLayout {
            spacing: 8
            Label {
                text: qsTr("Плоскость проходит через начало координат.")
                color: pane.mutedC
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
            }
            Label { text: qsTr("Ось плоскости") }
            ComboBox {
                id: bodyMirrorAxis
                objectName: "bodyMirrorAxis"
                Layout.fillWidth: true
                currentIndex: 0
                model: ["X", "Y", "Z"]
            }
            RowLayout {
                Layout.fillWidth: true
                Button {
                    objectName: "bodyMirrorApply"
                    text: qsTr("Применить")
                    Layout.fillWidth: true
                    onClicked: {
                        if (part.add_body_mirror(bodyMirrorAxis.currentIndex,
                                                 pane.selectedBodyId()))
                            bodyMirrorDialog.close()
                    }
                }
                Button {
                    objectName: "bodyMirrorCancel"
                    text: qsTr("Отмена")
                    Layout.fillWidth: true
                    onClicked: bodyMirrorDialog.close()
                }
            }
        }
    }

    Dialog {
        id: bodyPatternDialog
        objectName: "bodyPatternDialog"
        title: qsTr("Массив тела")
        modal: true
        width: 340
        standardButtons: Dialog.NoButton
        contentItem: ColumnLayout {
            spacing: 8
            Label {
                text: qsTr("Копии тела по сетке X/Y; оригинал остаётся в (0,0).")
                color: pane.mutedC
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
            }
            GridLayout {
                columns: 2
                Layout.fillWidth: true
                Label { text: qsTr("Копий по X") }
                TextField { id: bodyPatternCountX; objectName: "bodyPatternCountX"; text: "2" }
                Label { text: qsTr("Шаг по X") }
                TextField { id: bodyPatternStepX; objectName: "bodyPatternStepX"; text: "20" }
                Label { text: qsTr("Копий по Y") }
                TextField { id: bodyPatternCountY; objectName: "bodyPatternCountY"; text: "2" }
                Label { text: qsTr("Шаг по Y") }
                TextField { id: bodyPatternStepY; objectName: "bodyPatternStepY"; text: "20" }
            }
            RowLayout {
                Layout.fillWidth: true
                Button {
                    objectName: "bodyPatternApply"
                    text: qsTr("Применить")
                    Layout.fillWidth: true
                    onClicked: {
                        const cx = Number(bodyPatternCountX.text)
                        const sx = Number(bodyPatternStepX.text)
                        const cy = Number(bodyPatternCountY.text)
                        const sy = Number(bodyPatternStepY.text)
                        if (![cx, sx, cy, sy].every(Number.isFinite)) return
                        if (part.add_body_pattern(cx, cy, sx, sy,
                                                  pane.selectedBodyId()))
                            bodyPatternDialog.close()
                    }
                }
                Button {
                    objectName: "bodyPatternCancel"
                    text: qsTr("Отмена")
                    Layout.fillWidth: true
                    onClicked: bodyPatternDialog.close()
                }
            }
        }
    }

    Dialog {
        id: patternDialog
        objectName: "patternDialog"
        title: qsTr("Массив эскиза")
        modal: true
        width: 340
        standardButtons: Dialog.NoButton
        contentItem: ColumnLayout {
            spacing: 8
            Label { text: qsTr("Прямоугольная сетка копий профиля"); color: pane.mutedC }
            GridLayout {
                columns: 2
                Layout.fillWidth: true
                Label { text: qsTr("Копий по X") }
                TextField { id: patternCountX; objectName: "patternCountX"; text: "2" }
                Label { text: qsTr("Шаг по X") }
                TextField { id: patternStepX; objectName: "patternStepX"; text: "25" }
                Label { text: qsTr("Копий по Y") }
                TextField { id: patternCountY; objectName: "patternCountY"; text: "2" }
                Label { text: qsTr("Шаг по Y") }
                TextField { id: patternStepY; objectName: "patternStepY"; text: "25" }
            }
            RowLayout {
                Layout.fillWidth: true
                Button {
                    objectName: "patternAdd"
                    text: qsTr("Размножить")
                    Layout.fillWidth: true
                    onClicked: {
                        const cx = Number(patternCountX.text)
                        const sx = Number(patternStepX.text)
                        const cy = Number(patternCountY.text)
                        const sy = Number(patternStepY.text)
                        if (![cx, sx, cy, sy].every(Number.isFinite)) return
                        if (part.pattern_sketch(pane.selectedId, cx, sx, cy, sy))
                            patternDialog.close()
                    }
                }
                Button {
                    text: qsTr("Отмена")
                    onClicked: patternDialog.close()
                }
            }
        }
    }

    Dialog {
        id: helixDialog
        objectName: "helixDialog"
        title: qsTr("Витая спираль")
        modal: true
        width: 340
        standardButtons: Dialog.NoButton
        contentItem: ColumnLayout {
            spacing: 8
            Label { text: qsTr("Радиус, шаг, высота, ширина, толщина"); color: pane.mutedC }
            Label { text: qsTr("Профиль"); color: pane.mutedC }
            ComboBox {
                id: helixProfile
                objectName: "helixProfile"
                Layout.fillWidth: true
                textRole: "title"
                model: [{id: "", title: qsTr("Прямоугольник")},
                        {id: "current", title: qsTr("Текущий эскиз")}].concat(
                    part.features.filter(feature => feature.kind === "sketch"))
            }
            GridLayout {
                columns: 2
                Layout.fillWidth: true
                Label { text: qsTr("Радиус") }
                TextField { id: helixRadius; objectName: "helixRadius"; text: "10" }
                Label { text: qsTr("Шаг") }
                TextField { id: helixPitch; objectName: "helixPitch"; text: "12" }
                Label { text: qsTr("Высота") }
                TextField { id: helixHeight; objectName: "helixHeight"; text: "60" }
                Label { text: qsTr("Ширина") }
                TextField { id: helixWidth; objectName: "helixWidth"; text: "8" }
                Label { text: qsTr("Толщина") }
                TextField { id: helixThickness; objectName: "helixThickness"; text: "3" }
            }
            RowLayout {
                Layout.fillWidth: true
                Button {
                    objectName: "helixAdd"
                    text: qsTr("Добавить")
                    Layout.fillWidth: true
                    onClicked: {
                        const values = [helixRadius, helixPitch, helixHeight,
                                        helixWidth, helixThickness].map(
                            field => Number(field.text))
                        if (values.some(value => !Number.isFinite(value) || value <= 0))
                            return
                        const profileModel = helixProfile.model
                        const profile = helixProfile.currentIndex >= 0
                            ? profileModel[helixProfile.currentIndex].id : ""
                        if (part.add_helix(values[0], values[1], values[2],
                                           values[3], values[4], true, profile))
                            helixDialog.close()
                    }
                }
                Button {
                    text: qsTr("Отмена")
                    onClicked: helixDialog.close()
                }
            }
        }
    }

    FileDialog {
        id: stlSave
        title: qsTr("Сохранить STL")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "stl"
        nameFilters: [qsTr("STL (*.stl)")]
        onAccepted: part.export_stl(selectedFile.toString())
    }
    FileDialog {
        id: stlSetSave
        title: qsTr("Сохранить STL-набор")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "stl"
        nameFilters: [qsTr("STL (*.stl)")]
        onAccepted: part.export_stl_set(selectedFile.toString())
    }
    FileDialog {
        id: stepSave
        title: qsTr("Сохранить STEP")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "step"
        nameFilters: [qsTr("STEP (*.step *.stp)")]
        onAccepted: part.export_step(selectedFile.toString())
    }
    FileDialog {
        id: mfSave
        title: qsTr("Сохранить 3MF")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "3mf"
        nameFilters: [qsTr("3MF (*.3mf)")]
        onAccepted: part.export_3mf(selectedFile.toString())
    }

    function sendAiMessage() {
        if (typeof ai === "undefined" || ai.running) return
        const text = aiGoal.text.trim()
        if (text.length === 0) return
        ai.run(text, pane.aiImagePath)
        if (ai.running) {
            aiGoal.text = ""
            pane.aiImagePath = ""
            pane.aiImageHint = ""
        }
    }

    function selectedBodyId() {
        return pane.selectedFeature
               && pane.selectedFeature.id === pane.selectedId
               && pane.selectedFeature.kind !== "sketch"
               ? pane.selectedId : ""
    }

    function startFacePick() {
        pane.selectedPlane = null
        pane.holePlane = null
        pane.midPlaneFirst = null
        offsetPlaneDistance.text = "0"
        cad.clear_face_highlight()
        if (supportSelection.currentIndex >= 0)
            supportSelection.currentIndex = -1
        pane.pickingPlane = true
        pane.planeHint = qsTr("Коснитесь любой плоской грани в 3D. Наклонные, внутренние грани и грани с отверстиями тоже подходят.")
    }

    function createSupportSketch(value) {
        if (!value || value.length === 0) return false
        return part.has_extrusion
               ? part.add_body_sketch(value, pane.selectedBodyId())
               : part.add_base_sketch(value)
    }

    function exitToSketch(cancelPreview) {
        if (cancelPreview && part.previewing) part.cancel()
        Window.window.leavePartMode()
    }
    Connections {
        target: cad
        function onEdge_picked(reference) {
            if (part.previewing || reference.length !== 6) return
            part.toggle_edge(reference)
        }
        function onEdge_pick_unsupported() {
            pane.edgeHint = qsTr("Это ребро пока не поддерживается: нужны прямые рёбра вдоль осей.")
            edgeHintTimer.restart()
        }
        function onEdge_pick_missed() {
            pane.edgeHint = ""
        }
        function onFace_picked(plane) {
            if (!pane.pickingPlane) return
            pane.pickingPlane = false
            if (pane.midPlaneFirst !== null) {
                const first = pane.midPlaneFirst
                pane.midPlaneFirst = null
                pane.selectedPlane = null
                pane.holePlane = null
                pane.planeHint = ""
                cad.clear_face_highlight()
                if (part.add_mid_plane_sketch(first, plane))
                    pane.exitToSketch(false)
                else
                    pane.planeHint = part.error
                return
            }
            pane.holePlane = null
            pane.selectedPlane = plane
            pane.planeHint = qsTr("Грань выбрана и подсвечена. Создайте эскиз, отверстие или отмените выбор.")
        }
        function onFace_pick_unsupported() {
            pane.selectedPlane = null
            pane.holePlane = null
            pane.midPlaneFirst = null
            pane.pickingPlane = false
            pane.planeHint = qsTr("Нужна плоская грань: выберите плоскость, а не скругление.")
        }
        function onFace_pick_missed() {
            pane.selectedPlane = null
            pane.holePlane = null
            pane.midPlaneFirst = null
            pane.pickingPlane = false
            pane.planeHint = qsTr("Грань не выбрана. Коснитесь плоской грани.")
        }
    }
    Connections {
        target: part
        function onChanged() {
            if (pane.selectedPlane !== null && !part.previewing) {
                pane.selectedPlane = null
                pane.holePlane = null
                pane.planeHint = ""
                cad.clear_face_highlight()
            }
            if (pane.pickingPlane) {
                pane.pickingPlane = false
                pane.planeHint = ""
            }
            const rows = part.features
            let found = false
            for (let i = 0; i < rows.length; ++i) found = found || rows[i].id === pane.selectedId
            if (!found) pane.selectedId = part.active_sketch
            // Do not rebind on each keystroke (it would destroy decimal input).
            if (!heightInput.activeFocus || part.previewing !== pane.wasPreviewing)
                heightInput.text = String(part.height)
            if (!cutDepth.activeFocus || !part.previewing)
                cutDepth.text = String(part.cut_depth)
            pane.wasPreviewing = part.previewing
        }
    }
    Component.onCompleted: {
        part.attach_view(cad)
        heightInput.text = String(part.height)
    }
}
