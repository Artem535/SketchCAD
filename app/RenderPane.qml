import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Dialogs
import QtQuick.Layouts
import SketchCAD.Plugins 1.0

// Result viewer for the explicit Filament render (render-workspace.adoc).
// The camera is chosen in the House 3D viewport; this page has no CadView and
// never renders automatically. The explicit Render button repeats the last
// House camera if the user wants another pass.
Rectangle {
    id: pane
    objectName: "renderPane"
    property var theme: null
    property bool rendering: false
    property bool showReference: true
    property real referenceOpacity: 0.45
    color: "#0b1117"
    Material.theme: Material.Dark

    function renderNow() {
        if (!house.render_camera_ready || pane.rendering) return
        pane.rendering = true
        house.render_preview("filament")
        pane.rendering = false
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
        objectName: "renderLoading"
        anchors.fill: parent
        color: "#880b1117"
        visible: !renderImage.visible
        Label {
            anchors.centerIn: parent
            width: parent.width - 48
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            text: !house.render_camera_ready
                  ? qsTr("Камера не выбрана. Откройте вкладку «Дом», выберите ракурс и нажмите «Рендер».")
                  : (house.preview_error.length > 0 ? house.preview_error
                                                    : qsTr("Нажмите «Рендер»…"))
            color: "#e6eef7"
            font.pixelSize: 18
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
                enabled: house.render_camera_ready && !pane.rendering
                onClicked: pane.renderNow()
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

    Rectangle {
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.topMargin: 64
        anchors.leftMargin: 12
        height: 40
        radius: 8
        color: "#cc0b1117"
        visible: house.reference_photo_available
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 6
            anchors.rightMargin: 6
            spacing: 6
            Button {
                objectName: "renderReferenceOpen"
                text: qsTr("Фото-эталон…")
                font.pixelSize: 12
                onClicked: referenceDialog.open()
            }
            Button {
                objectName: "renderReferenceToggle"
                text: qsTr("Эталон")
                font.pixelSize: 12
                checkable: true
                checked: pane.showReference
                onToggled: pane.showReference = checked
            }
            Slider {
                objectName: "renderReferenceOpacity"
                Layout.preferredWidth: 100
                from: 0.0
                to: 1.0
                value: pane.referenceOpacity
                onMoved: pane.referenceOpacity = value
            }
            Button {
                objectName: "renderReferenceCompare"
                text: qsTr("Сравнить…")
                font.pixelSize: 12
                enabled: house.reference_photo_available && house.preview_url.length > 0
                onClicked: referenceCompareDialog.open()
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
        text: qsTr("Камера — в 3D-виде «Дом»: выберите ракурс и нажмите «Рендер». Размер и качество — в «Доме».")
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
        onAccepted: house.save_preview(selectedFile.toLocalFile())
    }
}
