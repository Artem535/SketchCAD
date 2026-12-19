import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Dialogs
import QtQuick.Layouts
import SketchCAD.Spike 1.0

// Dedicated Filament render workspace (render-workspace.adoc). The CadView
// behind the image owns the camera; mouse gestures move that camera and the
// Filament preview is refreshed after the gesture. The image fills the page,
// replacing the old modal preview for the full render.
Rectangle {
    id: pane
    objectName: "renderPane"
    property var theme: null
    property bool initialRendered: false
    property bool rerenderPending: false
    property bool rendering: false
    color: "#0b1117"
    Material.theme: Material.Dark

    function refresh() {
        if (!house.filament_available) return
        if (renderCad.renderedFrames < 1) return
        if (rendering) return
        rerenderPending = false
        rendering = true
        house.render_preview("filament")
        rendering = false
    }

    CadView {
        id: renderCad
        objectName: "renderCad"
        anchors.fill: parent
        darkTheme: true
    }

    Image {
        id: renderImage
        objectName: "renderImage"
        anchors.fill: parent
        fillMode: Image.PreserveAspectFit
        source: house.preview_url
        cache: false
        visible: house.preview_url.length > 0
    }

    Rectangle {
        objectName: "renderLoading"
        anchors.fill: parent
        color: "#880b1117"
        visible: !renderImage.visible
        Label {
            anchors.centerIn: parent
            width: parent.width - 48
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            text: house.preview_error.length > 0 ? house.preview_error
                                                 : qsTr("Рендер…")
            color: "#e6eef7"
            font.pixelSize: 18
        }
    }

    MouseArea {
        id: cameraMouse
        objectName: "renderCameraMouse"
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton | Qt.RightButton | Qt.MiddleButton
        property real lastX: 0
        property real lastY: 0
        property bool orbiting: false
        property bool panning: false
        onPressed: (mouse) => {
            lastX = mouse.x
            lastY = mouse.y
            if (mouse.button === Qt.LeftButton &&
                !(mouse.modifiers & Qt.ShiftModifier)) {
                renderCad.start_orbit(mouse.x, mouse.y)
                orbiting = true
                panning = false
            } else {
                orbiting = false
                panning = true
            }
        }
        onPositionChanged: (mouse) => {
            if (!pressed) return
            if (orbiting) {
                renderCad.orbit(mouse.x, mouse.y)
            } else if (panning) {
                renderCad.pan(mouse.x - lastX, mouse.y - lastY)
                lastX = mouse.x
                lastY = mouse.y
            }
        }
        onReleased: {
            orbiting = false
            panning = false
            pane.rerenderPending = true
        }
        onWheel: (wheel) => {
            const steps = wheel.angleDelta.y / 120.0
            if (steps !== 0) {
                renderCad.zoom(Math.pow(1.15, steps))
                pane.rerenderPending = true
            }
        }
    }

    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        height: 56
        color: "#b30b1117"
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 12
            anchors.rightMargin: 12
            spacing: 8
            Label {
                objectName: "renderTitle"
                text: qsTr("Рендер")
                color: "#f2f7fc"
                font.pixelSize: 18
                font.weight: Font.Medium
                Layout.fillWidth: true
                elide: Text.ElideRight
            }
            Button {
                objectName: "renderLayers"
                text: qsTr("Слои")
                font.pixelSize: 12
                onClicked: layersPopup.open()
            }
            Button {
                objectName: "renderRefresh"
                text: qsTr("Обновить рендер")
                font.pixelSize: 12
                enabled: renderCad.renderedFrames >= 1 && !pane.rendering
                onClicked: pane.refresh()
            }
            Button {
                objectName: "renderSave"
                text: qsTr("Сохранить…")
                font.pixelSize: 12
                highlighted: true
                enabled: house.preview_url.length > 0
                onClicked: saveDialog.open()
            }
        }
    }

    Label {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: 12
        objectName: "renderHint"
        horizontalAlignment: Text.AlignHCenter
        text: qsTr("ЛКМ — вращение · Shift/ПКМ — панорама · колесо — масштаб")
        color: "#c9d7e6"
        font.pixelSize: 12
        wrapMode: Text.WordWrap
    }

    Label {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 40
        anchors.leftMargin: 12
        anchors.rightMargin: 12
        objectName: "renderError"
        horizontalAlignment: Text.AlignHCenter
        visible: text.length > 0
        text: house.preview_error
        color: "#ff9b90"
        font.pixelSize: 13
        wrapMode: Text.WordWrap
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
            color: "#18232e"
            radius: 12
            border.color: "#33475b"
        }
        contentItem: ScrollView {
            clip: true
            ColumnLayout {
                width: layersPopup.availableWidth
                spacing: 0
                Label {
                    text: qsTr("Слои фасада")
                    color: "#f2f7fc"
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
                        onToggled: {
                            house.set_facade_layer_visible(modelData.id, checked)
                            pane.refresh()
                        }
                    }
                }
            }
        }
    }

    FileDialog {
        id: saveDialog
        objectName: "renderSaveDialog"
        title: qsTr("Сохранить рендер")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "png"
        nameFilters: [qsTr("PNG (*.png)")]
        onAccepted: house.save_preview(selectedFile.toLocalFile())
    }

    Connections {
        target: renderCad
        function onFrame_rendered() {
            if (!pane.initialRendered) {
                pane.initialRendered = true
                pane.refresh()
            } else if (pane.rerenderPending) {
                pane.refresh()
            }
        }
    }

    Component.onCompleted: {
        house.attach_view(renderCad)
        renderCad.set_standard_view("iso")
    }
}
