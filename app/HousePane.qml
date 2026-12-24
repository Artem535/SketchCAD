import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import QtQuick.Dialogs
import SketchCAD.Plugins 1.0
import SketchCAD.Spike 1.0

// Дом: генератор навесного фасада ЯФАСАД (house-facade.adoc). Loaded only in
// the 3D build where the `house` controller and CadView are registered.
Rectangle {
    id: pane
    objectName: "housePane"
    property var theme: null
    readonly property bool dark: theme ? theme.dark : false
    readonly property color inkC: theme ? theme.ink : "#1c2b3a"
    readonly property color mutedC: theme ? theme.muted : "#5d7083"
    readonly property color surfaceC: theme ? theme.surface : "#ffffff"
    readonly property color lineC: theme ? theme.line : "#d6dfe8"
    readonly property color errC: theme ? theme.err : "#b3261e"
    readonly property color primaryC: theme ? theme.primary : "#1668c0"
    readonly property color onPrimaryC: theme ? theme.onPrimary : "#ffffff"
    property string selectedComponentAlias: ""
    readonly property var selectedComponent: {
        const list = house.component_instances
        for (var index = 0; index < list.length; ++index)
            if (list[index].path === selectedComponentAlias) return list[index]
        return null
    }
    readonly property var selectedComponentDefinition: {
        const instance = selectedComponent
        if (!instance) return null
        const library = house.component_library
        for (var index = 0; index < library.length; ++index)
            if (library[index].id === instance.component_id &&
                library[index].version === instance.version) return library[index]
        return null
    }
    color: dark ? "#0e131a" : "#dfe7ee"
    Material.theme: dark ? Material.Dark : Material.Light

    function numberText(field) {
        return Number(String(field.text).replace(",", "."))
    }

    // Every field is applied atomically; a rule violation keeps the previous
    // valid facade visible and shows the error key.
    function applyFields() {
        house.set_parameters({
            "wall_width": numberText(wallWidth),
            "wall_height": numberText(wallHeight),
            "wall_thickness": numberText(wallThickness),
            "batten_width": numberText(battenWidth),
            "batten_depth": numberText(battenDepth),
            "max_batten_step": numberText(maxStep),
            "bottom_gap": numberText(bottomGap),
            "vent_gap": numberText(ventGap),
            "panel_length": numberText(panelLength),
            "panel_height": numberText(panelHeight),
            "panel_thickness": numberText(panelThickness),
            "row_offset": numberText(rowOffset),
            "corner_width": numberText(cornerWidth),
            "corner_thickness": numberText(cornerThickness),
            "expansion_gap": numberText(expansionGap),
            "j_profile_size": numberText(jProfileSize),
            "j_profile_thickness": numberText(jProfileThickness),
            "drip_cap_depth": numberText(dripDepth),
            "drip_cap_height": numberText(dripHeight),
            "framing_width": numberText(framingWidth),
            "house_width": numberText(houseWidth),
            "house_depth": numberText(houseDepth)
        })
    }

    function applyPlanFields() {
        house.set_plan_roof_height(numberText(housePlanRoofHeight))
        house.set_plan_roof_overhang(numberText(housePlanRoofOverhang))
        house.set_plan_slab_thickness(numberText(housePlanSlabThickness))
        house.set_plan_chimney(housePlanChimney.checked,
                               numberText(housePlanChimneyX),
                               numberText(housePlanChimneyY),
                               numberText(housePlanChimneyWidth),
                               numberText(housePlanChimneyDepth),
                               numberText(housePlanChimneyHeight))
        const side = housePlanTerraceSide.currentIndex === 0 ? "front" :
                     housePlanTerraceSide.currentIndex === 1 ? "right" :
                     housePlanTerraceSide.currentIndex === 2 ? "back" : "left"
        house.set_plan_terrace(housePlanTerrace.checked, side,
                               numberText(housePlanTerraceOffset),
                               numberText(housePlanTerraceWidth),
                               numberText(housePlanTerraceDepth),
                               numberText(housePlanTerraceHeight),
                               Number(housePlanTerraceColumns.text))
        house.set_plan_terrace_railing(housePlanTerraceRailing.checked)
        house.set_plan_terrace_steps(Number(housePlanTerraceSteps.text))
        house.set_plan_terrace_under_roof(housePlanTerraceUnderRoof.checked)
        house.set_plan_colors(housePlanWallColor.text,
                              housePlanRoofColor.text,
                              housePlanPanelColor.text)
        house.set_plan_trim_color(housePlanTrimColor.text)
        house.set_plan_assumptions(housePlanAssumptions.text)
        house.set_plan_plinth(housePlanPlinth.checked,
                              numberText(housePlanPlinthHeight),
                              numberText(housePlanPlinthThickness),
                              housePlanPlinthColor.text)
        house.set_plan_gutter(housePlanGutter.checked)
        const accentSide = housePlanAccentSide.currentIndex === 0 ? "none" :
                           housePlanAccentSide.currentIndex === 1 ? "front" :
                           housePlanAccentSide.currentIndex === 2 ? "right" :
                           housePlanAccentSide.currentIndex === 3 ? "back" : "left"
        const accentFinish = housePlanAccentFinish.currentIndex === 0 ? "panels" :
                             housePlanAccentFinish.currentIndex === 1 ? "plaster" :
                             housePlanAccentFinish.currentIndex === 2 ? "brick" :
                             housePlanAccentFinish.currentIndex === 3 ? "stone" :
                             housePlanAccentFinish.currentIndex === 4 ? "wood" : "siding"
        house.set_plan_accent(accentSide, accentFinish, housePlanAccentColor.text)
    }

    function loadFields() {
        const p = house.parameters
        wallWidth.text = String(p.wall_width)
        wallHeight.text = String(p.wall_height)
        wallThickness.text = String(p.wall_thickness)
        battenWidth.text = String(p.batten_width)
        battenDepth.text = String(p.batten_depth)
        maxStep.text = String(p.max_batten_step)
        bottomGap.text = String(p.bottom_gap)
        ventGap.text = String(p.vent_gap)
        panelLength.text = String(p.panel_length)
        panelHeight.text = String(p.panel_height)
        panelThickness.text = String(p.panel_thickness)
        rowOffset.text = String(p.row_offset)
        cornerWidth.text = String(p.corner_width)
        cornerThickness.text = String(p.corner_thickness)
        expansionGap.text = String(p.expansion_gap)
        jProfileSize.text = String(p.j_profile_size)
        jProfileThickness.text = String(p.j_profile_thickness)
        dripDepth.text = String(p.drip_cap_depth)
        dripHeight.text = String(p.drip_cap_height)
        framingWidth.text = String(p.framing_width)
        houseWidth.text = String(p.house_width)
        houseDepth.text = String(p.house_depth)
        housePlanRoofHeight.text = String(house.plan_roof_height)
        housePlanRoofOverhang.text = String(house.plan_roof_overhang)
        housePlanSlabThickness.text = String(house.plan_slab_thickness)
        housePlanChimneyX.text = String(house.plan_chimney_x)
        housePlanChimneyY.text = String(house.plan_chimney_y)
        housePlanChimneyWidth.text = String(house.plan_chimney_width)
        housePlanChimneyDepth.text = String(house.plan_chimney_depth)
        housePlanChimneyHeight.text = String(house.plan_chimney_height)
        housePlanTerraceSide.currentIndex =
            house.plan_terrace_side === "front" ? 0 :
            house.plan_terrace_side === "right" ? 1 :
            house.plan_terrace_side === "back" ? 2 : 3
        housePlanTerraceOffset.text = String(house.plan_terrace_offset)
        housePlanTerraceWidth.text = String(house.plan_terrace_width)
        housePlanTerraceDepth.text = String(house.plan_terrace_depth)
        housePlanTerraceHeight.text = String(house.plan_terrace_height)
        housePlanTerraceColumns.text = String(house.plan_terrace_columns)
        housePlanTerraceSteps.text = String(house.plan_terrace_steps)
        housePlanWallColor.text = house.plan_wall_color
        housePlanRoofColor.text = house.plan_roof_color
        housePlanPanelColor.text = house.plan_panel_color
        housePlanTrimColor.text = house.plan_trim_color
        housePlanAssumptions.text = house.plan_assumptions
        housePlanPlinthHeight.text = String(house.plan_plinth_height)
        housePlanPlinthThickness.text = String(house.plan_plinth_thickness)
        housePlanPlinthColor.text = house.plan_plinth_color
        housePlanAccentSide.currentIndex =
            house.plan_accent_side === "front" ? 1 :
            house.plan_accent_side === "right" ? 2 :
            house.plan_accent_side === "back" ? 3 :
            house.plan_accent_side === "left" ? 4 : 0
        housePlanAccentFinish.currentIndex =
            house.plan_accent_finish === "plaster" ? 1 :
            house.plan_accent_finish === "brick" ? 2 :
            house.plan_accent_finish === "stone" ? 3 :
            house.plan_accent_finish === "wood" ? 4 :
            house.plan_accent_finish === "siding" ? 5 : 0
        housePlanAccentColor.text = house.plan_accent_color
    }

    Component.onCompleted: loadFields()

    FileDialog {
        id: renderSaveDialog
        objectName: "houseRenderSaveDialog"
        title: qsTr("Сохранить рендер")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "png"
        nameFilters: [qsTr("PNG (*.png)")]
        onAccepted: {
            if (house.save_preview(selectedFile.toLocalFile()))
                renderPreviewDialog.close()
        }
    }
    Dialog {
        id: renderPreviewDialog
        objectName: "houseRenderPreviewDialog"
        parent: Overlay.overlay
        modal: true
        x: parent ? (parent.width - width) / 2 : 0
        y: parent ? (parent.height - height) / 2 : 0
        width: Math.min(1000, parent ? parent.width - 32 : 1000)
        height: Math.min(800, parent ? parent.height - 48 : 800)
        closePolicy: Popup.CloseOnEscape
        title: qsTr("Предпросмотр рендера")
        background: Rectangle {
            color: pane.surfaceC
            radius: 16
            border.color: pane.lineC
        }
        Overlay.modal: Rectangle { color: "#33000000" }
        onClosed: house.clear_preview()
        contentItem: ColumnLayout {
            spacing: 8
            Label {
                objectName: "houseRenderPreviewError"
                Layout.fillWidth: true
                visible: text.length > 0
                text: house.preview_error
                wrapMode: Text.WordWrap
                font.pixelSize: 12
                color: pane.errC
            }
            Image {
                objectName: "houseRenderPreview"
                Layout.fillWidth: true
                Layout.fillHeight: true
                fillMode: Image.PreserveAspectFit
                cache: false
                source: house.preview_url
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                FormButton {
                    objectName: "houseRenderPreviewSave"
                    text: qsTr("Сохранить…")
                    highlighted: true
                    enabled: house.preview_url.length > 0
                    Layout.fillWidth: true
                    onClicked: renderSaveDialog.open()
                }
                FormButton {
                    objectName: "houseRenderPreviewClose"
                    text: qsTr("Закрыть")
                    Layout.fillWidth: true
                    onClicked: renderPreviewDialog.close()
                }
            }
        }
    }
    Dialog {
        id: componentContourDialog
        objectName: "houseComponentContourDialog"
        parent: Overlay.overlay
        modal: true
        x: parent ? (parent.width - width) / 2 : 0
        y: parent ? (parent.height - height) / 2 : 0
        width: Math.min(520, parent ? parent.width - 32 : 520)
        closePolicy: Popup.CloseOnEscape
        title: qsTr("Контур эскиза → компоненты")
        background: Rectangle {
            color: pane.surfaceC
            radius: 16
            border.color: pane.lineC
        }
        Overlay.modal: Rectangle { color: "#33000000" }
        contentItem: ColumnLayout {
            spacing: 10
            Label {
                Layout.fillWidth: true
                text: qsTr("Замкнутый контур текущего эскиза станет component-only корпусом. Вершины и топология будут зафиксированы; AI не сможет заменить контур прямоугольником. Крыша и окна добавляются компонентами.")
                wrapMode: Text.WordWrap
                font.pixelSize: 12
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                FormButton {
                    objectName: "houseComponentContourConfirm"
                    text: qsTr("Применить контур")
                    highlighted: true
                    Layout.fillWidth: true
                    onClicked: {
                        componentContourDialog.close()
                        house.use_current_sketch_as_component_footprint()
                    }
                }
                FormButton {
                    objectName: "houseComponentContourCancel"
                    text: qsTr("Отмена")
                    Layout.fillWidth: true
                    onClicked: componentContourDialog.close()
                }
            }
        }
    }
    Connections {
        target: house
        function onAi_applied() { pane.loadFields() }
    }

    component ParamLabel: Label {
        Layout.preferredWidth: 120
        Layout.maximumWidth: 120
        font.pixelSize: 12
        color: pane.mutedC
        wrapMode: Text.WordWrap
    }
    component ParamField: TextField {
        Layout.fillWidth: true
        Layout.minimumWidth: 60
        Layout.preferredWidth: 160
        implicitHeight: 34
        font.pixelSize: 12
        inputMethodHints: Qt.ImhFormattedNumbersOnly
        onAccepted: pane.applyFields()
    }
    component FormButton: Button {
        Layout.minimumWidth: 0
        font.pixelSize: 12
        leftPadding: 8
        rightPadding: 8
    }
    component SectionLabel: Label {
        Layout.columnSpan: 2
        Layout.topMargin: 8
        text: ""
        font.pixelSize: 13
        font.weight: Font.Medium
        color: pane.inkC
    }

    RowLayout {
        anchors.fill: parent
        spacing: 0
        Rectangle {
            Layout.preferredWidth: Math.min(380, pane.width * 0.4)
            Layout.fillHeight: true
            color: pane.surfaceC
            border.color: pane.lineC
            Flickable {
                id: houseScroll
                objectName: "houseScroll"
                anchors.fill: parent
                clip: true
                contentWidth: width
                contentHeight: formColumn.implicitHeight
                boundsBehavior: Flickable.StopAtBounds
                ScrollIndicator.vertical: ScrollIndicator {
                    active: houseScroll.contentHeight > houseScroll.height
                }
                ColumnLayout {
                    id: formColumn
                    width: houseScroll.width
                    spacing: 4
                    anchors.margins: 12
                    Label {
                        Layout.fillWidth: true
                        Layout.margins: 12
                        text: qsTr("Дом · навесной фасад ЯФАСАД")
                        font.pixelSize: 16
                        font.weight: Font.Medium
                        color: pane.inkC
                    }
                    Label {
                        objectName: "houseSummary"
                        Layout.fillWidth: true
                        Layout.leftMargin: 12
                        Layout.rightMargin: 12
                        text: house.summary
                        wrapMode: Text.WordWrap
                        font.pixelSize: 12
                        color: pane.mutedC
                    }
                    Label {
                        objectName: "houseError"
                        Layout.fillWidth: true
                        Layout.leftMargin: 12
                        Layout.rightMargin: 12
                        visible: text.length > 0
                        text: house.error
                        wrapMode: Text.WordWrap
                        font.pixelSize: 12
                        color: pane.errC
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        Layout.leftMargin: 12
                        Layout.rightMargin: 12
                        spacing: 8
                        FormButton {
                            objectName: "houseUseSketchPlan"
                            visible: house.plan_source_available
                            text: house.plan_mode ? qsTr("Обновить план")
                                                  : qsTr("План из эскиза")
                            Layout.fillWidth: true
                            onClicked: house.use_current_sketch_as_plan()
                        }
                        FormButton {
                            objectName: "houseClearPlan"
                            visible: house.plan_mode
                            text: qsTr("Убрать план")
                            Layout.fillWidth: true
                            onClicked: house.clear_plan()
                        }
                    }
                    FormButton {
                        objectName: "houseUseSketchContour"
                        visible: house.plan_source_available
                        Layout.fillWidth: true
                        Layout.leftMargin: 12
                        Layout.rightMargin: 12
                        text: qsTr("Контур эскиза → компоненты")
                        onClicked: componentContourDialog.open()
                    }
                    Flow {
                        objectName: "housePlanLevels"
                        visible: house.plan_mode
                        Layout.fillWidth: true
                        Layout.leftMargin: 12
                        Layout.rightMargin: 12
                        spacing: 4
                        Repeater {
                            model: house.plan_level_names
                            delegate: FormButton {
                                objectName: "housePlanLevel_" + index
                                text: modelData
                                highlighted: house.active_plan_level === index
                                onClicked: house.set_active_plan_level(index)
                            }
                        }
                    }
                    CheckBox {
                        objectName: "housePlanFacade"
                        visible: house.plan_mode
                        text: qsTr("Фасад на план")
                        checked: house.plan_facade_enabled
                        font.pixelSize: 12
                        Layout.leftMargin: 12
                        onToggled: house.set_plan_facade_enabled(checked)
                    }
                    CheckBox {
                        objectName: "housePlanRoof"
                        visible: house.plan_mode
                        text: qsTr("Крыша")
                        checked: house.plan_roof_enabled
                        font.pixelSize: 12
                        Layout.leftMargin: 12
                        onToggled: house.set_plan_roof_enabled(checked)
                    }
                    CheckBox {
                        objectName: "housePlanSlab"
                        visible: house.plan_mode
                        text: qsTr("Перекрытие")
                        checked: house.plan_slab_enabled
                        font.pixelSize: 12
                        Layout.leftMargin: 12
                        onToggled: house.set_plan_slab_enabled(checked)
                    }
                    Flow {
                        Layout.fillWidth: true
                        Layout.leftMargin: 12
                        Layout.rightMargin: 12
                        visible: house.plan_mode
                        spacing: 6
                        TextField {
                            id: housePlanRoofHeight
                            objectName: "housePlanRoofHeight"
                            width: 74
                            font.pixelSize: 12
                            placeholderText: qsTr("Крыша")
                            onAccepted: pane.applyPlanFields()
                        }
                        TextField {
                            id: housePlanRoofOverhang
                            objectName: "housePlanRoofOverhang"
                            width: 74
                            font.pixelSize: 12
                            placeholderText: qsTr("Свес")
                            onAccepted: pane.applyPlanFields()
                        }
                        TextField {
                            id: housePlanSlabThickness
                            objectName: "housePlanSlabThickness"
                            width: 74
                            font.pixelSize: 12
                            placeholderText: qsTr("Плита")
                            onAccepted: pane.applyPlanFields()
                        }
                        FormButton {
                            objectName: "housePlanApply"
                            text: qsTr("Применить")
                            onClicked: pane.applyPlanFields()
                        }
                    }
                    CheckBox {
                        id: housePlanChimney
                        objectName: "housePlanChimney"
                        visible: house.plan_mode
                        text: qsTr("Труба")
                        checked: house.plan_chimney_enabled
                        font.pixelSize: 12
                        Layout.leftMargin: 12
                        onToggled: pane.applyPlanFields()
                    }
                    Flow {
                        Layout.fillWidth: true
                        Layout.leftMargin: 12
                        Layout.rightMargin: 12
                        visible: house.plan_mode
                        spacing: 4
                        TextField {
                            id: housePlanChimneyX
                            objectName: "housePlanChimneyX"
                            width: 54
                            font.pixelSize: 11
                            placeholderText: qsTr("X")
                        }
                        TextField {
                            id: housePlanChimneyY
                            objectName: "housePlanChimneyY"
                            width: 54
                            font.pixelSize: 11
                            placeholderText: qsTr("Y")
                        }
                        TextField {
                            id: housePlanChimneyWidth
                            objectName: "housePlanChimneyWidth"
                            width: 54
                            font.pixelSize: 11
                            placeholderText: qsTr("Ш")
                        }
                        TextField {
                            id: housePlanChimneyDepth
                            objectName: "housePlanChimneyDepth"
                            width: 54
                            font.pixelSize: 11
                            placeholderText: qsTr("Г")
                        }
                        TextField {
                            id: housePlanChimneyHeight
                            objectName: "housePlanChimneyHeight"
                            width: 54
                            font.pixelSize: 11
                            placeholderText: qsTr("Выс")
                        }
                        FormButton {
                            objectName: "housePlanChimneyApply"
                            text: qsTr("Применить")
                            onClicked: pane.applyPlanFields()
                        }
                    }
                    CheckBox {
                        id: housePlanTerrace
                        objectName: "housePlanTerrace"
                        visible: house.plan_mode
                        text: qsTr("Крыльцо/терраса")
                        checked: house.plan_terrace_enabled
                        font.pixelSize: 12
                        Layout.leftMargin: 12
                        onToggled: pane.applyPlanFields()
                    }
                    Flow {
                        Layout.fillWidth: true
                        Layout.leftMargin: 12
                        Layout.rightMargin: 12
                        visible: house.plan_mode
                        spacing: 4
                        ComboBox {
                            id: housePlanTerraceSide
                            objectName: "housePlanTerraceSide"
                            width: 92
                            font.pixelSize: 11
                            model: [qsTr("Перед"), qsTr("Право"), qsTr("Зад"), qsTr("Лево")]
                            onActivated: pane.applyPlanFields()
                        }
                        TextField {
                            id: housePlanTerraceOffset
                            objectName: "housePlanTerraceOffset"
                            width: 58
                            font.pixelSize: 11
                            placeholderText: qsTr("Смещ")
                        }
                        TextField {
                            id: housePlanTerraceWidth
                            objectName: "housePlanTerraceWidth"
                            width: 58
                            font.pixelSize: 11
                            placeholderText: qsTr("Ш")
                        }
                        TextField {
                            id: housePlanTerraceDepth
                            objectName: "housePlanTerraceDepth"
                            width: 58
                            font.pixelSize: 11
                            placeholderText: qsTr("Глуб")
                        }
                        TextField {
                            id: housePlanTerraceHeight
                            objectName: "housePlanTerraceHeight"
                            width: 58
                            font.pixelSize: 11
                            placeholderText: qsTr("Выс")
                        }
                        TextField {
                            id: housePlanTerraceColumns
                            objectName: "housePlanTerraceColumns"
                            width: 50
                            font.pixelSize: 11
                            placeholderText: qsTr("Ст")
                        }
                        CheckBox {
                            id: housePlanTerraceUnderRoof
                            objectName: "housePlanTerraceUnderRoof"
                            text: qsTr("Под крышей")
                            checked: house.plan_terrace_under_roof
                            font.pixelSize: 11
                            onToggled: pane.applyPlanFields()
                        }
                        CheckBox {
                            id: housePlanTerraceRailing
                            objectName: "housePlanTerraceRailing"
                            text: qsTr("Перила")
                            checked: house.plan_terrace_railing
                            font.pixelSize: 11
                            onToggled: pane.applyPlanFields()
                        }
                        TextField {
                            id: housePlanTerraceSteps
                            objectName: "housePlanTerraceSteps"
                            width: 50
                            font.pixelSize: 11
                            placeholderText: qsTr("Ступ")
                        }
                        FormButton {
                            objectName: "housePlanTerraceApply"
                            text: qsTr("Применить")
                            onClicked: pane.applyPlanFields()
                        }
                    }
                    Flow {
                        Layout.fillWidth: true
                        Layout.leftMargin: 12
                        Layout.rightMargin: 12
                        visible: house.plan_mode
                        spacing: 4
                        TextField {
                            id: housePlanWallColor
                            objectName: "housePlanWallColor"
                            width: 86
                            font.pixelSize: 11
                            placeholderText: qsTr("Стена #")
                        }
                        TextField {
                            id: housePlanRoofColor
                            objectName: "housePlanRoofColor"
                            width: 86
                            font.pixelSize: 11
                            placeholderText: qsTr("Кровля #")
                        }
                        TextField {
                            id: housePlanPanelColor
                            objectName: "housePlanPanelColor"
                            width: 86
                            font.pixelSize: 11
                            placeholderText: qsTr("Панели #")
                        }
                        TextField {
                            id: housePlanTrimColor
                            objectName: "housePlanTrimColor"
                            width: 86
                            font.pixelSize: 11
                            placeholderText: qsTr("Карниз #")
                        }
                        FormButton {
                            objectName: "housePlanColorsApply"
                            text: qsTr("Применить")
                            onClicked: pane.applyPlanFields()
                        }
                    }
                    CheckBox {
                        id: housePlanGutter
                        objectName: "housePlanGutter"
                        visible: house.plan_mode
                        text: qsTr("Водостоки")
                        checked: house.plan_gutter_enabled
                        font.pixelSize: 12
                        Layout.leftMargin: 12
                        onToggled: pane.applyPlanFields()
                    }
                    CheckBox {
                        id: housePlanPlinth
                        objectName: "housePlanPlinth"
                        visible: house.plan_mode
                        text: qsTr("Цоколь")
                        checked: house.plan_plinth_enabled
                        font.pixelSize: 12
                        Layout.leftMargin: 12
                        onToggled: pane.applyPlanFields()
                    }
                    Flow {
                        Layout.fillWidth: true
                        Layout.leftMargin: 12
                        Layout.rightMargin: 12
                        visible: house.plan_mode
                        spacing: 4
                        TextField {
                            id: housePlanPlinthHeight
                            objectName: "housePlanPlinthHeight"
                            width: 72
                            font.pixelSize: 11
                            placeholderText: qsTr("Выс")
                        }
                        TextField {
                            id: housePlanPlinthThickness
                            objectName: "housePlanPlinthThickness"
                            width: 72
                            font.pixelSize: 11
                            placeholderText: qsTr("Толщ")
                        }
                        TextField {
                            id: housePlanPlinthColor
                            objectName: "housePlanPlinthColor"
                            width: 86
                            font.pixelSize: 11
                            placeholderText: qsTr("Цвет #")
                        }
                        FormButton {
                            objectName: "housePlanPlinthApply"
                            text: qsTr("Применить")
                            onClicked: pane.applyPlanFields()
                        }
                    }
                    Flow {
                        Layout.fillWidth: true
                        Layout.leftMargin: 12
                        Layout.rightMargin: 12
                        visible: house.plan_mode
                        spacing: 4
                        ComboBox {
                            id: housePlanAccentSide
                            objectName: "housePlanAccentSide"
                            width: 92
                            font.pixelSize: 11
                            model: [qsTr("Без акцента"), qsTr("Перед"), qsTr("Право"),
                                    qsTr("Зад"), qsTr("Лево")]
                            onActivated: pane.applyPlanFields()
                        }
                        ComboBox {
                            id: housePlanAccentFinish
                            objectName: "housePlanAccentFinish"
                            width: 112
                            font.pixelSize: 11
                            model: [qsTr("Панели"), qsTr("Штукатурка"),
                                    qsTr("Кирпич"), qsTr("Камень"), qsTr("Дерево"),
                                    qsTr("Сайдинг")]
                            onActivated: pane.applyPlanFields()
                        }
                        TextField {
                            id: housePlanAccentColor
                            objectName: "housePlanAccentColor"
                            width: 86
                            font.pixelSize: 11
                            placeholderText: qsTr("Цвет #")
                        }
                        FormButton {
                            objectName: "housePlanAccentApply"
                            text: qsTr("Акцент")
                            onClicked: pane.applyPlanFields()
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        Layout.leftMargin: 12
                        Layout.rightMargin: 12
                        visible: house.plan_mode
                        spacing: 8
                        Label {
                            text: qsTr("Форма крыши")
                            font.pixelSize: 12
                            color: pane.mutedC
                        }
                        ComboBox {
                            id: housePlanRoofType
                            objectName: "housePlanRoofType"
                            Layout.fillWidth: true
                            font.pixelSize: 12
                            model: [qsTr("Вальмовая"), qsTr("Двускатная")]
                            currentIndex: house.plan_roof_type === "gable" ? 1 : 0
                            onActivated: (index) => house.set_plan_roof_type(
                                index === 1 ? "gable" : "hip")
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        Layout.leftMargin: 12
                        Layout.rightMargin: 12
                        visible: house.plan_mode
                        spacing: 8
                        Label {
                            text: qsTr("Отделка стен")
                            font.pixelSize: 12
                            color: pane.mutedC
                        }
                        ComboBox {
                            id: housePlanFinish
                            objectName: "housePlanFinish"
                            Layout.fillWidth: true
                            font.pixelSize: 12
                            model: [qsTr("Панели"), qsTr("Штукатурка"),
                                    qsTr("Кирпич"), qsTr("Камень"), qsTr("Дерево"),
                                    qsTr("Сайдинг")]
                            currentIndex: house.plan_wall_finish === "plaster" ? 1 :
                                          house.plan_wall_finish === "brick" ? 2 :
                                          house.plan_wall_finish === "stone" ? 3 :
                                          house.plan_wall_finish === "wood" ? 4 :
                                          house.plan_wall_finish === "siding" ? 5 : 0
                            onActivated: (index) => house.set_plan_wall_finish(
                                index === 1 ? "plaster" :
                                index === 2 ? "brick" :
                                index === 3 ? "stone" :
                                index === 4 ? "wood" :
                                index === 5 ? "siding" : "panels")
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        Layout.leftMargin: 12
                        Layout.rightMargin: 12
                        visible: house.plan_mode
                        spacing: 8
                        Label {
                            text: qsTr("Допущения по фото")
                            font.pixelSize: 12
                            color: pane.mutedC
                            Layout.alignment: Qt.AlignTop
                        }
                        FormButton {
                            objectName: "housePlanAssumptionsApply"
                            text: qsTr("Применить")
                            onClicked: pane.applyPlanFields()
                        }
                    }
                    TextArea {
                        id: housePlanAssumptions
                        objectName: "housePlanAssumptions"
                        visible: house.plan_mode
                        Layout.fillWidth: true
                        Layout.leftMargin: 12
                        Layout.rightMargin: 12
                        Layout.preferredHeight: 76
                        font.pixelSize: 11
                        wrapMode: TextArea.Wrap
                        placeholderText: qsTr("Что принято для скрытых сторон и размеров")
                    }
                    Label {
                        visible: house.plan_mode
                        Layout.fillWidth: true
                        Layout.leftMargin: 12
                        Layout.rightMargin: 12
                        text: qsTr("Цифровой концепт, не стройпроект.")
                        font.pixelSize: 11
                        color: pane.mutedC
                        wrapMode: Text.WordWrap
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        Layout.leftMargin: 12
                        Layout.rightMargin: 12
                        visible: house.plan_mode
                        FormButton {
                            objectName: "houseAddPlanLevel"
                            text: qsTr("Добавить этаж")
                            Layout.fillWidth: true
                            onClicked: house.add_plan_level()
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        Layout.leftMargin: 12
                        Layout.rightMargin: 12
                        visible: house.plan_mode
                        TextField {
                            id: housePlanName
                            objectName: "housePlanName"
                            Layout.fillWidth: true
                            text: house.active_plan_name
                            font.pixelSize: 12
                            onAccepted: house.rename_active_plan_level(text)
                        }
                        FormButton {
                            objectName: "houseRenamePlanLevel"
                            text: qsTr("Переименовать")
                            onClicked: house.rename_active_plan_level(housePlanName.text)
                        }
                        FormButton {
                            objectName: "houseRemovePlanLevel"
                            text: qsTr("Удалить")
                            onClicked: house.remove_active_plan_level()
                        }
                    }
                    Label {
                        objectName: "housePlanStatus"
                        Layout.fillWidth: true
                        Layout.leftMargin: 12
                        Layout.rightMargin: 12
                        visible: house.plan_mode
                        text: qsTr("План: этажей %1 · стен %2")
                              .arg(house.plan_level_count)
                              .arg(house.plan_wall_count)
                        wrapMode: Text.WordWrap
                        font.pixelSize: 12
                        color: pane.mutedC
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        Layout.leftMargin: 12
                        Layout.rightMargin: 12
                        spacing: 8
                        FormButton {
                            objectName: "houseApply"
                            text: qsTr("Пересобрать")
                            highlighted: true
                            Layout.fillWidth: true
                            onClicked: pane.applyFields()
                        }
                        FormButton {
                            objectName: "houseRender"
                            text: qsTr("Рендер PNG…")
                            enabled: !house.plan_mode
                            Layout.fillWidth: true
                            onClicked: { if (house.render_preview("elevation")) renderPreviewDialog.open() }
                        }
                    }
                    FormButton {
                        objectName: "houseRender3D"
                        text: qsTr("Рендер 3D PNG…")
                        enabled: !house.plan_mode
                        Layout.fillWidth: true
                        Layout.leftMargin: 12
                        Layout.rightMargin: 12
                        onClicked: { if (house.render_preview("axonometric")) renderPreviewDialog.open() }
                    }
                    Label {
                        objectName: "houseRenderFormError"
                        Layout.fillWidth: true
                        Layout.leftMargin: 12
                        Layout.rightMargin: 12
                        visible: text.length > 0
                        text: house.preview_error
                        wrapMode: Text.WordWrap
                        font.pixelSize: 12
                        color: pane.errC
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        Layout.leftMargin: 12
                        Layout.rightMargin: 12
                        spacing: 8
                        Label {
                            text: qsTr("Форма")
                            font.pixelSize: 12
                            color: pane.mutedC
                            Layout.preferredWidth: 60
                        }
                        FormButton {
                            objectName: "houseShapeWall"
                            text: qsTr("Стена")
                            highlighted: house.shape !== "house"
                            Layout.fillWidth: true
                            onClicked: house.set_shape("wall")
                        }
                        FormButton {
                            objectName: "houseShapeHouse"
                            text: qsTr("Дом")
                            highlighted: house.shape === "house"
                            Layout.fillWidth: true
                            onClicked: house.set_shape("house")
                        }
                    }
                    SectionLabel { text: qsTr("Слои фасада") }
                    GridLayout {
                        objectName: "houseLayerPanel"
                        Layout.columnSpan: 2
                        Layout.fillWidth: true
                        Layout.leftMargin: 12
                        Layout.rightMargin: 12
                        columns: 2
                        columnSpacing: 8
                        rowSpacing: 0
                        Repeater {
                            model: house.facade_layers
                            delegate: CheckBox {
                                objectName: "houseLayer_" + modelData.id
                                text: modelData.title
                                checked: modelData.visible
                                font.pixelSize: 12
                                Layout.fillWidth: true
                                onToggled: house.set_facade_layer_visible(
                                               modelData.id, checked)
                            }
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        Layout.leftMargin: 12
                        Layout.rightMargin: 12
                        FormButton {
                            objectName: "houseToggleFacade"
                            text: house.facade_visible ? qsTr("Скрыть фасад")
                                                       : qsTr("Показать фасад")
                            Layout.fillWidth: true
                            onClicked: house.set_facade_visible(!house.facade_visible)
                        }
                    }
                    GridLayout {
                        Layout.fillWidth: true
                        Layout.leftMargin: 12
                        Layout.rightMargin: 12
                        Layout.bottomMargin: 12
                        columns: 2
                        columnSpacing: 8
                        rowSpacing: 4

                        SectionLabel { text: qsTr("Стена") }
                        SectionLabel { text: qsTr("Дом в плане"); visible: house.shape === "house" }
                        ParamLabel { text: qsTr("Ширина плана, мм"); visible: house.shape === "house" }
                        ParamField { id: houseWidth; objectName: "houseFootprintWidth"; visible: house.shape === "house" }
                        ParamLabel { text: qsTr("Глубина плана, мм"); visible: house.shape === "house" }
                        ParamField { id: houseDepth; objectName: "houseFootprintDepth"; visible: house.shape === "house" }
                        ParamLabel { text: qsTr("Ширина стены, мм"); visible: house.shape !== "house" }
                        ParamField { id: wallWidth; objectName: "houseWallWidth"; visible: house.shape !== "house" }
                        ParamLabel { text: qsTr("Высота, мм") }
                        ParamField { id: wallHeight; objectName: "houseWallHeight" }
                        ParamLabel { text: qsTr("Толщина, мм") }
                        ParamField { id: wallThickness; objectName: "houseWallThickness" }

                        SectionLabel { text: qsTr("Обрешётка (9.3–9.9)") }
                        RowLayout {
                            Layout.columnSpan: 2
                            Layout.fillWidth: true
                            spacing: 8
                            Label {
                                text: qsTr("Тип обрешётки")
                                font.pixelSize: 12
                                color: pane.mutedC
                            }
                            ComboBox {
                                objectName: "houseBattenType"
                                Layout.fillWidth: true
                                model: [qsTr("НФС Grand Line"),
                                        qsTr("Деревянная 45×45")]
                                currentIndex: house.batten_type === "nfs" ? 0 : 1
                                onActivated: house.set_batten_type(
                                                 currentIndex === 0 ? "nfs" : "wood")
                            }
                        }
                        ParamLabel { text: qsTr("Ширина бруса, мм") }
                        ParamField { id: battenWidth; objectName: "houseBattenWidth" }
                        ParamLabel { text: qsTr("Глубина бруса, мм") }
                        ParamField { id: battenDepth; objectName: "houseBattenDepth" }
                        ParamLabel { text: qsTr("Макс. шаг, мм") }
                        ParamField { id: maxStep; objectName: "houseMaxStep" }
                        ParamLabel { text: qsTr("Нижний зазор, мм") }
                        ParamField { id: bottomGap; objectName: "houseBottomGap" }
                        ParamLabel { text: qsTr("Вентзазор, мм") }
                        ParamField { id: ventGap; objectName: "houseVentGap" }
                        ParamLabel { text: qsTr("Рама у проёма, мм") }
                        ParamField { id: framingWidth; objectName: "houseFramingWidth" }

                        SectionLabel { text: qsTr("Панели (6.1, 6.10)") }
                        ParamLabel { text: qsTr("Длина панели, мм") }
                        ParamField { id: panelLength; objectName: "housePanelLength" }
                        ParamLabel { text: qsTr("Высота ряда, мм") }
                        ParamField { id: panelHeight; objectName: "housePanelHeight" }
                        ParamLabel { text: qsTr("Толщина, мм") }
                        ParamField { id: panelThickness; objectName: "housePanelThickness" }
                        ParamLabel { text: qsTr("Смещение рядов, мм") }
                        ParamField { id: rowOffset; objectName: "houseRowOffset" }

                        SectionLabel { text: qsTr("Углы, J-профиль, отлив") }
                        ParamLabel { text: qsTr("Ширина угла, мм") }
                        ParamField { id: cornerWidth; objectName: "houseCornerWidth" }
                        ParamLabel { text: qsTr("Толщина отделки, мм") }
                        ParamField { id: cornerThickness; objectName: "houseCornerThickness" }
                        ParamLabel { text: qsTr("Зазор расширения, мм") }
                        ParamField { id: expansionGap; objectName: "houseExpansionGap" }
                        ParamLabel { text: qsTr("J-профиль, мм") }
                        ParamField { id: jProfileSize; objectName: "houseJProfileSize" }
                        ParamLabel { text: qsTr("Толщина J, мм") }
                        ParamField { id: jProfileThickness; objectName: "houseJProfileThickness" }
                        ParamLabel { text: qsTr("Вынос отлива, мм") }
                        ParamField { id: dripDepth; objectName: "houseDripDepth" }
                        ParamLabel { text: qsTr("Высота отлива, мм") }
                        ParamField { id: dripHeight; objectName: "houseDripHeight" }

                        SectionLabel { text: qsTr("Проёмы") }
                        GridLayout {
                            Layout.columnSpan: 2
                            Layout.fillWidth: true
                            columns: 2
                            columnSpacing: 8
                            rowSpacing: 4
                            visible: house.shape === "house" || house.plan_mode
                            Label {
                                Layout.columnSpan: 2
                                text: qsTr("Стена для проёмов")
                                font.pixelSize: 12
                                color: pane.mutedC
                            }
                            FormButton {
                                objectName: "houseWall0"
                                text: qsTr("Передняя")
                                highlighted: house.active_wall === 0
                                Layout.fillWidth: true
                                onClicked: house.set_active_wall(0)
                            }
                            FormButton {
                                objectName: "houseWall1"
                                text: qsTr("Правая")
                                highlighted: house.active_wall === 1
                                Layout.fillWidth: true
                                onClicked: house.set_active_wall(1)
                            }
                            FormButton {
                                objectName: "houseWall2"
                                text: qsTr("Задняя")
                                highlighted: house.active_wall === 2
                                Layout.fillWidth: true
                                onClicked: house.set_active_wall(2)
                            }
                            FormButton {
                                objectName: "houseWall3"
                                text: qsTr("Левая")
                                highlighted: house.active_wall === 3
                                Layout.fillWidth: true
                                onClicked: house.set_active_wall(3)
                            }
                        }
                        GridLayout {
                            Layout.columnSpan: 2
                            Layout.fillWidth: true
                            columns: 2
                            columnSpacing: 8
                            rowSpacing: 4
                            ParamLabel { text: qsTr("X, мм") }
                            ParamField { id: openX; objectName: "houseOpenX"; text: "2000" }
                            ParamLabel { text: qsTr("Y, мм") }
                            ParamField { id: openY; objectName: "houseOpenY"; text: "900" }
                            ParamLabel { text: qsTr("Ширина, мм") }
                            ParamField { id: openW; objectName: "houseOpenW"; text: "1200" }
                            ParamLabel { text: qsTr("Высота, мм") }
                            ParamField { id: openH; objectName: "houseOpenH"; text: "1200" }
                        }
                        RowLayout {
                            Layout.columnSpan: 2
                            Layout.fillWidth: true
                            spacing: 4
                            FormButton {
                                objectName: "houseAddOpening"
                                text: qsTr("Добавить проём")
                                Layout.fillWidth: true
                                onClicked: house.add_opening(pane.numberText(openX),
                                                             pane.numberText(openY),
                                                             pane.numberText(openW),
                                                             pane.numberText(openH))
                            }
                            FormButton {
                                objectName: "houseClearOpenings"
                                text: qsTr("Очистить")
                                onClicked: house.clear_openings()
                            }
                        }
                        Label {
                            objectName: "houseOpenings"
                            Layout.columnSpan: 2
                            Layout.fillWidth: true
                            text: qsTr("Проёмы: %1 · рама: %2").arg(house.openings.length)
                                                                .arg(house.framing_count)
                            wrapMode: Text.WordWrap
                            font.pixelSize: 11
                            color: pane.mutedC
                        }
                    }
                    HouseObjectParameters {
                        Layout.fillWidth: true
                        Layout.leftMargin: 12
                        Layout.rightMargin: 12
                        theme: pane.theme
                    }
                    ColumnLayout {
                        visible: house.plan_mode || house.component_mode
                        Layout.fillWidth: true
                        Layout.leftMargin: 12
                        Layout.rightMargin: 12
                        spacing: 4
                        Label {
                            Layout.fillWidth: true
                            text: qsTr("Компоненты")
                            font.pixelSize: 14
                            font.weight: Font.Medium
                            color: pane.inkC
                        }
                        Label {
                            objectName: "houseComponentLibrary"
                            Layout.fillWidth: true
                            text: qsTr("Библиотека: %1").arg(house.component_library.length)
                            wrapMode: Text.WordWrap
                            font.pixelSize: 11
                            color: pane.mutedC
                        }
                        Repeater {
                            model: house.component_library
                            delegate: RowLayout {
                                Layout.fillWidth: true
                                spacing: 4
                                Label {
                                    Layout.fillWidth: true
                                    text: modelData.id + " · " + modelData.title
                                    elide: Text.ElideRight
                                    font.pixelSize: 11
                                    color: pane.inkC
                                }
                                FormButton {
                                    objectName: "houseComponentAdd_" + modelData.id
                                    text: "+"
                                    onClicked: {
                                        const alias = modelData.id.replace(/\./g, "_") + "_" + house.component_instances.length
                                        if (house.add_component(modelData.id, modelData.version,
                                                                alias, 0, 0, 3000, {}, {}))
                                            pane.selectedComponentAlias = alias
                                    }
                                }
                            }
                        }
                        Label {
                            objectName: "houseComponentInstances"
                            Layout.fillWidth: true
                            text: qsTr("Установлено: %1").arg(house.component_instances.length)
                            wrapMode: Text.WordWrap
                            font.pixelSize: 11
                            color: pane.mutedC
                        }
                        Repeater {
                            model: house.component_instances
                            delegate: RowLayout {
                                Layout.fillWidth: true
                                spacing: 4
                                Label {
                                    Layout.fillWidth: true
                                    text: modelData.path + " · " + modelData.component_id
                                    elide: Text.ElideRight
                                    font.pixelSize: 11
                                    color: pane.inkC
                                }
                                FormButton {
                                    objectName: "houseComponentSelect_" + index
                                    visible: modelData.topLevel
                                    text: qsTr("Изменить")
                                    onClicked: pane.selectedComponentAlias = modelData.path
                                }
                                FormButton {
                                    objectName: "houseComponentRemove_" + index
                                    visible: modelData.topLevel
                                    text: "×"
                                    onClicked: house.remove_component(modelData.id)
                                }
                            }
                        }
                        ColumnLayout {
                            objectName: "houseComponentInspector"
                            visible: pane.selectedComponent !== null && pane.selectedComponentDefinition !== null
                            Layout.fillWidth: true
                            Layout.topMargin: 8
                            spacing: 4
                            Label {
                                Layout.fillWidth: true
                                text: qsTr("Параметры: %1").arg(pane.selectedComponentAlias)
                                font.pixelSize: 12
                                color: pane.inkC
                            }
                            Repeater {
                                model: pane.selectedComponentDefinition ? pane.selectedComponentDefinition.parameters : []
                                delegate: RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 4
                                    Label {
                                        Layout.preferredWidth: 140
                                        text: modelData.id
                                        elide: Text.ElideRight
                                        font.pixelSize: 11
                                        color: pane.mutedC
                                    }
                                    TextField {
                                        objectName: "houseComponentParam_" + modelData.id
                                        Layout.fillWidth: true
                                        enabled: modelData.role !== "derived"
                                        text: {
                                            const instance = pane.selectedComponent
                                            if (!instance) return ""
                                            if (instance.parameters[modelData.id] !== undefined)
                                                return instance.parameters[modelData.id]
                                            return modelData.default !== undefined ? String(modelData.default) : ""
                                        }
                                        onEditingFinished: house.set_component_parameter(pane.selectedComponentAlias, modelData.id, text)
                                    }
                                }
                            }
                            Repeater {
                                model: pane.selectedComponentDefinition ? pane.selectedComponentDefinition.material_slots : []
                                delegate: RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 4
                                    Label {
                                        Layout.preferredWidth: 140
                                        text: modelData
                                        elide: Text.ElideRight
                                        font.pixelSize: 11
                                        color: pane.mutedC
                                    }
                                    TextField {
                                        objectName: "houseComponentMaterial_" + modelData
                                        Layout.fillWidth: true
                                        text: {
                                            const instance = pane.selectedComponent
                                            if (!instance) return ""
                                            return instance.materials[modelData] !== undefined ? instance.materials[modelData] : ""
                                        }
                                        onEditingFinished: house.set_component_material(pane.selectedComponentAlias, modelData, text)
                                    }
                                }
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 4
                                Label { text: qsTr("at X"); font.pixelSize: 11; color: pane.mutedC }
                                TextField {
                                    id: compAtX; objectName: "houseComponentAtX"
                                    Layout.fillWidth: true
                                    text: pane.selectedComponent ? String(pane.selectedComponent.translation[0]) : ""
                                }
                                Label { text: qsTr("Y"); font.pixelSize: 11; color: pane.mutedC }
                                TextField {
                                    id: compAtY; objectName: "houseComponentAtY"
                                    Layout.fillWidth: true
                                    text: pane.selectedComponent ? String(pane.selectedComponent.translation[1]) : ""
                                }
                                Label { text: qsTr("Z"); font.pixelSize: 11; color: pane.mutedC }
                                TextField {
                                    id: compAtZ; objectName: "houseComponentAtZ"
                                    Layout.fillWidth: true
                                    text: pane.selectedComponent ? String(pane.selectedComponent.translation[2]) : ""
                                }
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 4
                                Label { text: qsTr("rot X"); font.pixelSize: 11; color: pane.mutedC }
                                TextField {
                                    id: compRotX; objectName: "houseComponentRotX"
                                    Layout.fillWidth: true
                                    text: pane.selectedComponent ? String(pane.selectedComponent.rotation[0]) : ""
                                }
                                Label { text: qsTr("Y"); font.pixelSize: 11; color: pane.mutedC }
                                TextField {
                                    id: compRotY; objectName: "houseComponentRotY"
                                    Layout.fillWidth: true
                                    text: pane.selectedComponent ? String(pane.selectedComponent.rotation[1]) : ""
                                }
                                Label { text: qsTr("Z"); font.pixelSize: 11; color: pane.mutedC }
                                TextField {
                                    id: compRotZ; objectName: "houseComponentRotZ"
                                    Layout.fillWidth: true
                                    text: pane.selectedComponent ? String(pane.selectedComponent.rotation[2]) : ""
                                }
                            }
                            FormButton {
                                objectName: "houseComponentApplyPlacement"
                                Layout.fillWidth: true
                                text: qsTr("Применить позицию")
                                onClicked: house.set_component_transform(
                                    pane.selectedComponentAlias,
                                    pane.numberText(compAtX), pane.numberText(compAtY),
                                    pane.numberText(compAtZ), pane.numberText(compRotX),
                                    pane.numberText(compRotY), pane.numberText(compRotZ))
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 4
                                Label { text: qsTr("Anchor"); font.pixelSize: 11; color: pane.mutedC }
                                TextField {
                                    id: compAnchor
                                    objectName: "houseComponentAnchor"
                                    Layout.fillWidth: true
                                    text: pane.selectedComponent && pane.selectedComponent.anchor !== undefined
                                          ? pane.selectedComponent.anchor : ""
                                }
                                FormButton {
                                    objectName: "houseComponentApplyAnchor"
                                    text: qsTr("OK")
                                    onClicked: house.set_component_anchor(
                                        pane.selectedComponentAlias, compAnchor.text)
                                }
                            }
                        }
                    }
                }
            }
        }
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            CadView {
                id: cad
                objectName: "houseView"
                anchors.fill: parent
                darkTheme: pane.dark
                gridStep: 100
                Component.onCompleted: {
                    house.attach_view(cad)
                    cad.set_perspective(true)
                }
                Component.onDestruction: house.attach_view(null)
                Button {
                    objectName: "housePhotoView"
                    anchors.left: parent.left
                    anchors.top: parent.top
                    anchors.margins: 10
                    text: qsTr("Ракурс фото")
                    font.pixelSize: 12
                    onClicked: house.set_view_preset("iso_left")
                }
                MouseArea {
                    anchors.fill: parent
                    acceptedButtons: Qt.LeftButton | Qt.MiddleButton | Qt.RightButton
                    property point previous
                    onPressed: (mouse) => {
                        previous = Qt.point(mouse.x, mouse.y)
                        cad.start_orbit(mouse.x, mouse.y)
                    }
                    onPositionChanged: (mouse) => {
                        if (pressedButtons & Qt.LeftButton) {
                            cad.orbit(mouse.x, mouse.y)
                        } else if (pressedButtons) {
                            cad.pan(mouse.x - previous.x, mouse.y - previous.y)
                        }
                        previous = Qt.point(mouse.x, mouse.y)
                    }
                    onWheel: (wheel) => {
                        cad.zoom(Math.max(.1, Math.min(10, Math.pow(1.0015, wheel.angleDelta.y))))
                        wheel.accepted = true
                    }
                }
            }
            Rectangle {
                objectName: "houseCadError"
                visible: cad.error.length > 0
                anchors.fill: parent
                color: pane.dark ? "#cc0e131a" : "#ccffffff"
                Label {
                    anchors.centerIn: parent
                    width: Math.min(parent.width - 32, 480)
                    text: cad.error
                    wrapMode: Text.WordWrap
                    color: pane.errC
                    horizontalAlignment: Text.AlignHCenter
                }
            }
            ViewCube {
                id: houseViewCube
                objectName: "houseViewCube"
                anchors.top: parent.top
                anchors.right: parent.right
                anchors.margins: 10
                view: cad
                theme: pane.theme
            }
        }
    }
}
