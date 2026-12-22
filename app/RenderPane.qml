import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Dialogs
import QtQuick.Layouts
import SketchCAD.Plugins 1.0
import SketchCAD.Spike 1.0

// Render workspace: one place for camera, renderer, resolution, quality and
// the final image. Only Filament and Mitsuba are offered; Blender/LuxCore
// remain hidden legacy backends.
Rectangle {
    id: pane
    objectName: "renderPane"
    property var theme: null
    readonly property bool dark: theme ? theme.dark : false
    readonly property color inkC: theme ? theme.ink : "#1c2b3a"
    readonly property color mutedC: theme ? theme.muted : "#5d7083"
    readonly property color surfaceC: theme ? theme.surface : "#ffffff"
    readonly property color lineC: theme ? theme.line : "#d6dfe8"
    readonly property color errC: theme ? theme.err : "#b3261e"
    readonly property color bgC: theme ? theme.bg : "#f4f6f9"
    property bool rendering: false
    property bool showReference: true
    property real referenceOpacity: 0.45
    property string localError: ""
    readonly property bool photoRenderAvailable: typeof photoRender !== "undefined"
    readonly property string resultUrl:
        house.render_mode === "mitsuba" && pane.photoRenderAvailable
        ? photoRender.image_url : house.preview_url
    readonly property bool busy: pane.rendering ||
        (pane.photoRenderAvailable && photoRender.running)
    readonly property var sampleChoices: [128, 256, 512, 1024, 2048, 4096]
    color: pane.bgC
    Material.theme: pane.dark ? Material.Dark : Material.Light
    Material.foreground: pane.inkC

    function renderNow() {
        if (!house.render_camera_ready || pane.busy) return
        pane.localError = ""
        if (house.render_mode === "mitsuba") {
            if (!pane.photoRenderAvailable) {
                pane.localError = qsTr("Mitsuba недоступна в этой сборке")
                return
            }
            photoRender.render(house.render_width, house.render_height,
                               house.render_samples, "mitsuba-embedded")
            return
        }
        pane.rendering = true
        house.render_preview("filament")
        pane.rendering = false
    }

    Rectangle {
        id: topBar
        objectName: "renderBar"
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        height: 56
        color: pane.dark ? "#b30b1117" : "#ccffffff"
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 12
            anchors.rightMargin: 12
            spacing: 8
            Label {
                objectName: "renderTitle"
                text: qsTr("Рендер")
                color: pane.inkC
                font.pixelSize: 18
                font.weight: Font.Medium
                Layout.fillWidth: true
                elide: Text.ElideRight
            }
            Button {
                objectName: "renderReferenceOpenTop"
                text: qsTr("Фото-эталон…")
                font.pixelSize: 12
                onClicked: referenceDialog.open()
            }
            Button {
                objectName: "renderCameraBack"
                text: qsTr("К камере")
                font.pixelSize: 12
                onClicked: PluginRegistry.active_workspace = "house"
            }
            Button {
                objectName: "renderLayers"
                text: qsTr("Слои")
                font.pixelSize: 12
                onClicked: layersPopup.open()
            }
            Button {
                objectName: "renderRefresh"
                text: qsTr("Рендер")
                font.pixelSize: 12
                enabled: house.render_camera_ready && !pane.busy
                onClicked: pane.renderNow()
            }
            Button {
                objectName: "renderSave"
                text: qsTr("Сохранить…")
                font.pixelSize: 12
                highlighted: true
                enabled: pane.resultUrl.length > 0 && !pane.busy
                onClicked: saveDialog.open()
            }
        }
    }

    RowLayout {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: topBar.bottom
        anchors.bottom: parent.bottom
        anchors.margins: 12
        spacing: 12

        Rectangle {
            Layout.preferredWidth: 224
            Layout.minimumWidth: 200
            Layout.fillHeight: true
            radius: 12
            color: pane.surfaceC
            border.color: pane.lineC
            ScrollView {
                anchors.fill: parent
                clip: true
                ColumnLayout {
                    width: parent.availableWidth
                    spacing: 8
                    Label {
                        text: qsTr("Настройки рендера")
                        color: pane.inkC
                        font.pixelSize: 15
                        font.weight: Font.Medium
                        Layout.leftMargin: 10
                        Layout.topMargin: 10
                    }
                    Label {
                        text: qsTr("Renderer")
                        color: pane.mutedC
                        font.pixelSize: 11
                        Layout.leftMargin: 10
                    }
                    ComboBox {
                        objectName: "renderMode"
                        Layout.fillWidth: true
                        Layout.leftMargin: 10
                        Layout.rightMargin: 10
                        model: [qsTr("Filament"), qsTr("Mitsuba")]
                        currentIndex: house.render_mode === "mitsuba" ? 1 : 0
                        onActivated: (index) => house.set_render_mode(
                            index === 1 ? "mitsuba" : "filament")
                    }
                    Label {
                        text: qsTr("Качество Filament")
                        color: pane.mutedC
                        font.pixelSize: 11
                        Layout.leftMargin: 10
                    }
                    ComboBox {
                        objectName: "renderQuality"
                        Layout.fillWidth: true
                        Layout.leftMargin: 10
                        Layout.rightMargin: 10
                        model: [qsTr("Черновик"), qsTr("Обычное"), qsTr("Высокое")]
                        currentIndex: house.render_quality
                        enabled: house.render_mode === "filament"
                        onActivated: (index) => house.set_render_quality(index)
                    }
                    Label {
                        text: qsTr("Сэмплы Mitsuba")
                        color: pane.mutedC
                        font.pixelSize: 11
                        Layout.leftMargin: 10
                    }
                    ComboBox {
                        objectName: "renderSamples"
                        Layout.fillWidth: true
                        Layout.leftMargin: 10
                        Layout.rightMargin: 10
                        model: pane.sampleChoices
                        currentIndex: Math.max(0, pane.sampleChoices.indexOf(
                                                   house.render_samples))
                        enabled: house.render_mode === "mitsuba"
                        onActivated: (index) => house.set_render_samples(
                            pane.sampleChoices[index])
                    }
                    Label {
                        text: qsTr("Разрешение")
                        color: pane.mutedC
                        font.pixelSize: 11
                        Layout.leftMargin: 10
                    }
                    ComboBox {
                        objectName: "renderResolution"
                        Layout.fillWidth: true
                        Layout.leftMargin: 10
                        Layout.rightMargin: 10
                        model: ["1280×720", "1920×1080", "2560×1440", "3840×2160"]
                        currentIndex: house.render_width === 1280 ? 0 :
                                      house.render_width === 1920 ? 1 :
                                      house.render_width === 2560 ? 2 : 3
                        onActivated: (index) => {
                            const sizes = [[1280, 720], [1920, 1080],
                                           [2560, 1440], [3840, 2160]]
                            house.set_render_size(sizes[index][0], sizes[index][1])
                        }
                    }
                    Label {
                        objectName: "renderModeHint"
                        Layout.fillWidth: true
                        Layout.leftMargin: 10
                        Layout.rightMargin: 10
                        text: house.render_mode === "mitsuba"
                              ? qsTr("Mitsuba: финальный фотореалистичный кадр.")
                              : qsTr("Filament: быстрый 3D-кадр.")
                        color: pane.mutedC
                        font.pixelSize: 11
                        wrapMode: Text.WordWrap
                    }
                    Item { Layout.fillHeight: true }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 10

            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                radius: 12
                color: pane.dark ? "#111a23" : pane.surfaceC
                border.color: pane.lineC
                clip: true
                CadView {
                    id: renderCad
                    objectName: "renderCadView"
                    anchors.fill: parent
                    darkTheme: pane.dark
                    gridStep: 100
                    Component.onCompleted: {
                        house.attach_view(renderCad)
                        renderCad.set_perspective(true)
                    }
                    Component.onDestruction: house.attach_view(null)
                    MouseArea {
                        anchors.fill: parent
                        acceptedButtons: Qt.LeftButton | Qt.MiddleButton |
                                         Qt.RightButton
                        property point previous
                        onPressed: (mouse) => {
                            previous = Qt.point(mouse.x, mouse.y)
                            renderCad.start_orbit(mouse.x, mouse.y)
                        }
                        onPositionChanged: (mouse) => {
                            if (pressedButtons & Qt.LeftButton)
                                renderCad.orbit(mouse.x, mouse.y)
                            else if (pressedButtons)
                                renderCad.pan(mouse.x - previous.x,
                                              mouse.y - previous.y)
                            previous = Qt.point(mouse.x, mouse.y)
                        }
                        onWheel: (wheel) => {
                            renderCad.zoom(Math.max(.1, Math.min(10,
                                Math.pow(1.0015, wheel.angleDelta.y))))
                            wheel.accepted = true
                        }
                    }
                    Row {
                        anchors.left: parent.left
                        anchors.top: parent.top
                        anchors.margins: 8
                        spacing: 4
                        Button {
                            objectName: "renderViewPhoto"
                            text: qsTr("Фото")
                            font.pixelSize: 11
                            onClicked: house.set_view_preset("photo_left")
                        }
                        Button {
                            objectName: "renderViewIso"
                            text: qsTr("Изо")
                            font.pixelSize: 11
                            onClicked: house.set_view_preset("iso")
                        }
                    }
                }
                Label {
                    anchors.left: parent.left
                    anchors.bottom: parent.bottom
                    anchors.margins: 8
                    text: qsTr("Камера: орбита ЛКМ, панорама ПКМ, зум колесом")
                    color: pane.mutedC
                    font.pixelSize: 10
                }
            }

            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                Image {
                    id: renderImage
                    objectName: "renderImage"
                    anchors.fill: parent
                    fillMode: Image.PreserveAspectFit
                    source: pane.resultUrl
                    cache: false
                    visible: pane.resultUrl.length > 0
                }
                Image {
                    id: renderReferenceImage
                    objectName: "renderReferenceImage"
                    anchors.fill: parent
                    fillMode: Image.PreserveAspectFit
                    source: house.reference_photo_url
                    cache: false
                    opacity: pane.referenceOpacity
                    visible: house.reference_photo_available && pane.showReference
                }
                Rectangle {
                    id: renderLoading
                    objectName: "renderLoading"
                    anchors.fill: parent
                    color: pane.dark ? "#880b1117" : "#ccffffff"
                    visible: !renderImage.visible
                    Label {
                        anchors.centerIn: parent
                        width: parent.width - 48
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.WordWrap
                        text: !house.render_camera_ready
                              ? qsTr("Камера не выбрана. Двигайте 3D-вид слева.")
                              : (pane.busy ? qsTr("Рендер…")
                                           : (renderLoading.textError.length > 0
                                              ? renderLoading.textError
                                              : qsTr("Нажмите «Рендер».")))
                        color: pane.inkC
                        font.pixelSize: 15
                    }
                    property string textError: pane.localError.length > 0
                                                 ? pane.localError
                                                 : (house.preview_error.length > 0
                                                    ? house.preview_error
                                                    : (pane.photoRenderAvailable
                                                       ? photoRender.error : ""))
                }
                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    height: 44
                    color: pane.dark ? "#b30b1117" : "#ccffffff"
                    visible: house.reference_photo_available
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 6
                        anchors.rightMargin: 6
                        spacing: 6
                        Button {
                            objectName: "renderReferenceOpen"
                            text: qsTr("Фото-эталон…")
                            font.pixelSize: 11
                            onClicked: referenceDialog.open()
                        }
                        Button {
                            objectName: "renderReferenceToggle"
                            text: qsTr("Эталон")
                            font.pixelSize: 11
                            checkable: true
                            checked: pane.showReference
                            onToggled: pane.showReference = checked
                        }
                        Slider {
                            objectName: "renderReferenceOpacity"
                            Layout.preferredWidth: 70
                            from: 0.0
                            to: 1.0
                            value: pane.referenceOpacity
                            onMoved: pane.referenceOpacity = value
                        }
                        Button {
                            objectName: "renderReferenceCompare"
                            text: qsTr("Сравнить…")
                            font.pixelSize: 11
                            enabled: house.reference_photo_available &&
                                     pane.resultUrl.length > 0
                            onClicked: referenceCompareDialog.open()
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
        visible: false
        objectName: "renderHint"
    }

    Label {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 8
        objectName: "renderError"
        horizontalAlignment: Text.AlignHCenter
        visible: text.length > 0
        text: pane.localError.length > 0 ? pane.localError
              : (house.preview_error.length > 0
                 ? house.preview_error
                 : (pane.photoRenderAvailable ? photoRender.error : ""))
        color: pane.errC
        font.pixelSize: 13
        wrapMode: Text.WordWrap
        z: 5
    }

    Popup {
        id: layersPopup
        objectName: "renderLayersPopup"
        parent: Overlay.overlay
        x: parent ? parent.width - width - 12 : 0
        y: 64
        width: 270
        height: Math.min(390, pane.height - 80)
        modal: false
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        background: Rectangle {
            color: pane.surfaceC
            radius: 12
            border.color: pane.lineC
        }
        contentItem: ScrollView {
            clip: true
            ColumnLayout {
                width: layersPopup.availableWidth
                spacing: 0
                Label {
                    text: qsTr("Слои фасада")
                    color: pane.inkC
                    font.pixelSize: 15
                    font.weight: Font.Medium
                    Layout.leftMargin: 10
                    Layout.topMargin: 8
                    Layout.bottomMargin: 4
                }
                Repeater {
                    model: house.facade_layers
                    delegate: CheckBox {
                        objectName: "renderLayer_" + modelData.id
                        text: modelData.title
                        checked: modelData.visible
                        Layout.fillWidth: true
                        Layout.leftMargin: 4
                        Layout.rightMargin: 4
                        onToggled: house.set_facade_layer_visible(modelData.id, checked)
                    }
                }
            }
        }
    }

    FileDialog {
        id: referenceCompareDialog
        objectName: "renderReferenceCompareDialog"
        title: qsTr("Сохранить сравнение")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "png"
        nameFilters: [qsTr("PNG (*.png)")]
        onAccepted: house.save_reference_comparison(selectedFile.toLocalFile())
    }

    FileDialog {
        id: referenceDialog
        objectName: "renderReferenceDialog"
        title: qsTr("Фото-эталон")
        fileMode: FileDialog.OpenFile
        nameFilters: [qsTr("Изображения (*.png *.jpg *.jpeg *.webp *.bmp)")]
        onAccepted: house.set_reference_photo(selectedFile.toLocalFile())
    }

    FileDialog {
        id: saveDialog
        objectName: "renderSaveDialog"
        title: qsTr("Сохранить рендер")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "png"
        nameFilters: [qsTr("PNG (*.png)")]
        onAccepted: {
            if (house.render_mode === "mitsuba" && pane.photoRenderAvailable)
                photoRender.save(selectedFile.toLocalFile())
            else
                house.save_preview(selectedFile.toLocalFile())
        }
    }
}
