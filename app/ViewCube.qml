import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import QtQuick.Shapes

// Navigation cube for the House viewport (view-cube.adoc). The cube is drawn
// from the live OCCT camera orientation; its visible faces are pressable and
// choose the matching Z-up standard view. The widget is deliberately local to
// the House page and does not touch the document or the render model.
Item {
    id: root
    property var view: null
    property var theme: null
    property var faces: []

    readonly property bool dark: theme ? theme.dark : false
    readonly property color surfaceC: theme ? theme.surface : "#ffffff"
    readonly property color lineC: theme ? theme.line : "#d6dfe8"
    readonly property color inkC: theme ? theme.ink : "#1c2b3a"

    width: 220
    height: 216

    Rectangle {
        anchors.fill: parent
        radius: 12
        color: root.surfaceC
        border.color: root.lineC
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 8
        spacing: 4

        CheckBox {
            objectName: "houseProjection"
            text: qsTr("Перспектива")
            checked: root.view ? root.view.perspective : false
            font.pixelSize: 11
            Layout.fillWidth: true
            onToggled: if (root.view) root.view.set_perspective(checked)
        }

        Item {
            id: cube
            objectName: "houseViewCubeCanvas"
            Layout.preferredWidth: 200
            Layout.preferredHeight: 136
            Layout.alignment: Qt.AlignHCenter

            Repeater {
                model: root.faces
                delegate: Shape {
                    width: cube.width
                    height: cube.height
                    visible: modelData.visible
                    antialiasing: true
                    ShapePath {
                        strokeColor: root.dark ? "#dfe8f0" : "#26323e"
                        strokeWidth: 1
                        fillColor: modelData.color
                        PathSvg { path: modelData.path }
                    }
                }
            }

            Repeater {
                model: root.faces
                delegate: Text {
                    visible: modelData.visible
                    x: modelData.center[0] - width / 2
                    y: modelData.center[1] - height / 2
                    text: modelData.label
                    color: "#ffffff"
                    font.pixelSize: 10
                    font.bold: true
                }
            }

            MouseArea {
                anchors.fill: parent
                onClicked: (mouse) => root.pick(mouse.x, mouse.y)
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 4
            Button {
                objectName: "houseFitView"
                text: qsTr("Вписать")
                font.pixelSize: 11
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                onClicked: if (root.view) root.view.fit_all()
            }
            Button {
                objectName: "houseIsoView"
                text: qsTr("Изо")
                font.pixelSize: 11
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                onClicked: if (root.view) root.view.set_standard_view("iso")
            }
        }
    }

    function dot(a, b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2] }
    function sub(a, b) { return [a[0] - b[0], a[1] - b[1], a[2] - b[2]] }
    function cross(a, b) {
        return [a[1] * b[2] - a[2] * b[1],
                a[2] * b[0] - a[0] * b[2],
                a[0] * b[1] - a[1] * b[0]]
    }
    function normalize(a) {
        const length = Math.sqrt(dot(a, a))
        return length > 1e-9 ? [a[0] / length, a[1] / length, a[2] / length]
                             : [0, 0, 1]
    }

    function refresh() {
        if (!root.view) {
            root.faces = []
            return
        }
        const state = root.view.cameraState
        let eye = [1.5, -2.0, 1.2]
        let center = [0, 0, 0]
        let up = [0, 0, 1]
        if (state && state.valid) {
            eye = state.eye
            center = state.center
            up = state.up
        }
        const forward = normalize(sub(center, eye))
        const right = normalize(cross(forward, up))
        const camUp = normalize(cross(right, forward))
        const defs = [
            {normal: [1, 0, 0], label: qsTr("Справа"), view: "right",
             color: "#c65049",
             verts: [[1, -1, -1], [1, 1, -1], [1, 1, 1], [1, -1, 1]]},
            {normal: [-1, 0, 0], label: qsTr("Слева"), view: "left",
             color: "#c65049",
             verts: [[-1, -1, -1], [-1, -1, 1], [-1, 1, 1], [-1, 1, -1]]},
            {normal: [0, 1, 0], label: qsTr("Сзади"), view: "backzup",
             color: "#4b9b5c",
             verts: [[-1, 1, -1], [1, 1, -1], [1, 1, 1], [-1, 1, 1]]},
            {normal: [0, -1, 0], label: qsTr("Спереди"), view: "front",
             color: "#4b9b5c",
             verts: [[-1, -1, -1], [-1, -1, 1], [1, -1, 1], [1, -1, -1]]},
            {normal: [0, 0, 1], label: qsTr("Сверху"), view: "top",
             color: "#4a7ec4",
             verts: [[-1, -1, 1], [1, -1, 1], [1, 1, 1], [-1, 1, 1]]},
            {normal: [0, 0, -1], label: qsTr("Снизу"), view: "bottom",
             color: "#4a7ec4",
             verts: [[-1, -1, -1], [-1, 1, -1], [1, 1, -1], [1, -1, -1]]}
        ]
        const w = cube.width > 0 ? cube.width : 200
        const h = cube.height > 0 ? cube.height : 136
        const scale = Math.min(w, h) / 3.5
        const faces = []
        for (const def of defs) {
            const points = []
            let cx = 0
            let cy = 0
            for (const v of def.verts) {
                const p = [w / 2 + dot(v, right) * scale,
                           h / 2 - dot(v, camUp) * scale]
                points.push(p)
                cx += p[0]
                cy += p[1]
            }
            const count = def.verts.length
            let path = ""
            for (let i = 0; i < points.length; ++i) {
                path += (i === 0 ? "M " : "L ") +
                        points[i][0].toFixed(2) + " " +
                        points[i][1].toFixed(2) + " "
            }
            path += "Z"
            faces.push({label: def.label, view: def.view, color: def.color,
                        points: points, path: path,
                        center: [cx / count, cy / count],
                        visible: dot(def.normal, forward) < -0.02})
        }
        root.faces = faces
    }

    function pointInPolygon(x, y, points) {
        let inside = false
        for (let i = 0, j = points.length - 1; i < points.length; j = i++) {
            const xi = points[i][0], yi = points[i][1]
            const xj = points[j][0], yj = points[j][1]
            const intersect = ((yi > y) !== (yj > y)) &&
                (x < (xj - xi) * (y - yi) / (yj - yi + 1e-12) + xi)
            if (intersect) inside = !inside
        }
        return inside
    }

    function pick(x, y) {
        if (!root.view) return
        for (const face of root.faces) {
            if (face.visible && root.pointInPolygon(x, y, face.points)) {
                root.view.set_standard_view(face.view)
                return
            }
        }
    }

    onViewChanged: refresh()
    Component.onCompleted: refresh()
    Connections {
        target: root.view
        function onChanged() { root.refresh() }
    }
}
