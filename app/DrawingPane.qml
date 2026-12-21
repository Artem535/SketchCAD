import QtQuick
import QtQuick.Controls.Material
import QtQuick.Layouts

// Read-only automatic drawing sheet. Main.qml loads this pane only when the
// OCCT part exists and the user enters the drawing mode.
Rectangle {
    id: pane
    property var theme: null
    readonly property bool dark: theme ? theme.dark : false
    readonly property color inkC: theme ? theme.ink : "#1c2b3a"
    readonly property color mutedC: theme ? theme.muted : "#5d7083"
    readonly property color surfaceC: theme ? theme.surface : "#ffffff"
    readonly property color surface2C: theme ? theme.surface2 : "#eef2f6"
    readonly property color lineC: theme ? theme.line : "#d6dfe8"
    readonly property color primaryC: theme ? theme.primary : "#1668c0"
    property string sheetSource: ""
    property var dimensions: []
    readonly property bool hasDrawing: sheetSource.length > 0

    anchors.fill: parent
    color: dark ? "#0e131a" : "#dfe7ee"
    Material.theme: dark ? Material.Dark : Material.Light

    function number(value) {
        const number = Number(value)
        if (!isFinite(number)) return "—"
        return number.toFixed(Math.abs(number - Math.round(number)) < 1e-6 ? 0 : 2)
    }

    function kindTitle(kind) {
        switch (kind) {
        case "overall_x":
        case "overall_y":
        case "overall_z": return qsTr("Габарит")
        case "linear": return qsTr("Линейный размер")
        case "diameter": return qsTr("Диаметр")
        case "radius": return qsTr("Радиус")
        case "extrusion": return qsTr("Выдавливание")
        case "cut_depth": return qsTr("Глубина выреза")
        case "emboss": return qsTr("Рельеф")
        case "circle": return qsTr("Окружность")
        case "diamond": return qsTr("Ромб")
        case "arc": return qsTr("Дуга")
        case "fillet": return qsTr("Скругление")
        case "text": return qsTr("Текст")
        case "box": return qsTr("Параллелепипед")
        case "ellipsoid": return qsTr("Эллипсоид")
        case "cylinder": return qsTr("Цилиндр")
        case "torus": return qsTr("Тор")
        case "wool": return qsTr("Шерсть")
        case "helix": return qsTr("Спираль")
        case "sketch": return qsTr("Эскиз")
        default: return kind
        }
    }

    function labelTitle(label) {
        switch (label) {
        case "height": return qsTr("высота")
        case "depth": return qsTr("глубина")
        case "radius": return qsTr("радиус")
        case "diameter": return qsTr("диаметр")
        case "width": return qsTr("ширина")
        case "length": return qsTr("длина")
        case "distance": return qsTr("расстояние")
        case "angle": return qsTr("угол")
        case "pitch": return qsTr("шаг")
        case "thickness": return qsTr("толщина")
        case "major_diameter": return qsTr("наружный диаметр")
        case "minor_diameter": return qsTr("внутренний диаметр")
        default: return label
        }
    }

    function unitTitle(unit) {
        if (unit === "mm") return qsTr("мм")
        if (unit === "deg") return "°"
        if (unit === "count") return qsTr("шт.")
        return unit
    }

    function refresh() {
        if (!part.has_extrusion) {
            sheetSource = ""
            dimensions = []
            return
        }
        sheetSource = part.render_drawing_sheet(1400, 990)
        dimensions = part.drawing_dimensions()
    }

    Component.onCompleted: refresh()

    Connections {
        target: part
        function onChanged() {
            if (pane.visible) refreshTimer.restart()
        }
    }

    Timer {
        id: refreshTimer
        interval: 220
        onTriggered: pane.refresh()
    }

    Rectangle {
        id: sheetArea
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.right: dimensionsPanel.left
        anchors.leftMargin: 12
        anchors.topMargin: 12
        anchors.bottomMargin: 12
        anchors.rightMargin: 6
        radius: 16
        color: pane.dark ? "#141b21" : "#c9d3dd"
        border.color: pane.lineC

        Image {
            id: drawingImage
            objectName: "drawingImage"
            anchors.fill: parent
            anchors.margins: 8
            fillMode: Image.PreserveAspectFit
            source: pane.sheetSource
            asynchronous: true
            cache: false
            smooth: true
        }

        Rectangle {
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.margins: 14
            radius: 12
            color: pane.surfaceC
            border.color: pane.lineC
            implicitWidth: sheetBadge.implicitWidth + 24
            implicitHeight: 34
            visible: pane.hasDrawing
            Text {
                id: sheetBadge
                anchors.centerIn: parent
                text: qsTr("Чертёж · только чтение")
                color: pane.mutedC
                font.pixelSize: 13
            }
        }

        Text {
            anchors.centerIn: parent
            visible: !pane.hasDrawing
            width: Math.min(parent.width - 60, 420)
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            color: pane.mutedC
            font.pixelSize: 16
            text: qsTr("Пока нет тела для чертежа.\nПостройте деталь в режиме «Деталь», и лист появится здесь.")
        }
    }

    Rectangle {
        id: dimensionsPanel
        objectName: "drawingDimensionsPanel"
        width: Math.min(340, Math.max(236, pane.width * 0.34))
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.topMargin: 12
        anchors.bottomMargin: 12
        anchors.rightMargin: 12
        radius: 16
        color: pane.surfaceC
        border.color: pane.lineC

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 14
            spacing: 8

            RowLayout {
                Layout.fillWidth: true
                Text {
                    Layout.fillWidth: true
                    text: qsTr("Размеры детали")
                    color: pane.inkC
                    font.pixelSize: 19
                    font.bold: true
                }
                Button {
                    objectName: "drawingRefresh"
                    text: qsTr("Обновить")
                    flat: true
                    onClicked: pane.refresh()
                }
            }
            Text {
                Layout.fillWidth: true
                text: qsTr("Лист и точные размеры автоматически уходят в AI при каждом запросе.")
                color: pane.mutedC
                font.pixelSize: 12
                wrapMode: Text.WordWrap
            }
            ListView {
                id: dimensionList
                objectName: "drawingDimensions"
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                spacing: 6
                model: pane.dimensions
                ScrollBar.vertical: ScrollBar {}
                delegate: Rectangle {
                    required property var modelData
                    width: dimensionList.width
                    height: 56
                    radius: 10
                    color: pane.dark ? "#26323d" : "#f2f5f8"
                    border.color: pane.lineC
                    Column {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        spacing: 2
                        Text {
                            text: pane.kindTitle(modelData.kind) + " · " +
                                  pane.labelTitle(modelData.label)
                            color: pane.mutedC
                            font.pixelSize: 12
                            elide: Text.ElideRight
                            width: parent.width
                        }
                        Text {
                            text: pane.number(modelData.value) + " " +
                                  pane.unitTitle(modelData.unit) +
                                  (modelData.detail !== "" ? "  ·  " + modelData.detail : "")
                            color: pane.inkC
                            font.pixelSize: 15
                            elide: Text.ElideRight
                            width: parent.width
                        }
                    }
                }
            }
            Text {
                Layout.fillWidth: true
                visible: pane.dimensions.length === 0 && pane.hasDrawing
                text: qsTr("Для этой детали нет извлечённых размеров.")
                color: pane.mutedC
                font.pixelSize: 12
                wrapMode: Text.WordWrap
            }
        }
    }
}
