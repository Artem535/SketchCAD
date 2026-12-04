import QtQuick
import QtQuick.Controls.Material
import QtQuick.Layouts
import QtQuick.Dialogs
import SketchCAD.Spike 1.0

ApplicationWindow {
    id: window
    width: 1100
    height: 760
    minimumWidth: 720
    minimumHeight: 560
    visible: true
    title: qsTr("SketchCAD — первое выдавливание")
    Material.theme: Material.Dark
    Material.accent: "#8ebfff"
    color: "#0e131a"

    FileDialog {
        id: sourceFile
        title: qsTr("Открыть эскиз для выдавливания")
        nameFilters: [qsTr("Эскиз SketchCAD (*.sketchcad)")]
        onAccepted: cad.load_sketch(selectedFile)
    }

    CadView {
        id: cad
        objectName: "cadView"
        anchors.fill: parent
        darkTheme: true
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
    }

    Rectangle {
        id: header
        anchors { top: parent.top; left: parent.left; right: parent.right }
        height: 74
        color: "#e61c2731"
        RowLayout {
            anchors { fill: parent; margins: 12 }
            spacing: 12
            ColumnLayout {
                Layout.fillWidth: true
                Label { text: cad.sourceTitle; font.pixelSize: 17; elide: Text.ElideRight; Layout.fillWidth: true }
                Label { text: qsTr("Пробный 3D-вид · изменения не сохраняются"); color: "#a4b4c2"; font.pixelSize: 12 }
            }
            Button { objectName: "openSketch"; text: qsTr("Открыть эскиз"); onClicked: sourceFile.open() }
            Button { objectName: "fitAll"; text: qsTr("Вписать"); onClicked: cad.fit_all() }
        }
    }

    Rectangle {
        anchors { left: parent.left; bottom: parent.bottom; margins: 16 }
        width: 330
        height: controls.implicitHeight + 28
        radius: 16
        color: "#ed1c2731"
        ColumnLayout {
            id: controls
            anchors { fill: parent; margins: 14 }
            spacing: 10
            Label { text: qsTr("Выдавливание"); font.pixelSize: 20 }
            Label { text: qsTr("Высота, мм"); color: "#a4b4c2" }
            RowLayout {
                TextField {
                    id: heightInput
                    objectName: "heightInput"
                    Layout.fillWidth: true
                    text: "10"
                    inputMethodHints: Qt.ImhFormattedNumbersOnly
                    selectByMouse: true
                    onAccepted: apply.clicked()
                }
                Button {
                    id: apply
                    objectName: "applyHeight"
                    text: qsTr("Применить")
                    onClicked: cad.extrude_height(Number(heightInput.text.replace(",", ".")))
                }
            }
            Label { text: qsTr("Текущая высота: %1 мм").arg(cad.heightMm) }
            Label { text: qsTr("Объём: %1 мм³").arg(cad.volume.toFixed(3)) }
            Label {
                objectName: "modelError"
                visible: cad.error.length > 0
                text: cad.error
                color: "#ffb4aa"
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }
            Label {
                text: qsTr("Левая кнопка — вращение\nПравая / средняя — сдвиг\nКолесо — масштаб")
                color: "#a4b4c2"
                font.pixelSize: 12
            }
        }
    }
}
