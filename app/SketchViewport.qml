import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Shapes

// Sketch canvas: renders the controller's SVG layers and forwards input.
// All geometry, picking and snapping live in C++ (ADR-0002).
Item {
    id: root
    objectName: "sketchCanvas"
    required property var controller
    required property var theme
    // A dimension label was tapped.
    signal dimensionClicked(var id)
    // A live dimension of the shape being drawn was tapped.
    signal previewDimensionClicked()
    clip: true

    onWidthChanged: controller.set_viewport_size(width, height)
    onHeightChanged: controller.set_viewport_size(width, height)
    Component.onCompleted: controller.set_viewport_size(width, height)

    readonly property color geometryColor: theme.geom
    readonly property color accent: theme.primary

    Rectangle {
        objectName: "canvasBackground"
        anchors.fill: parent
        color: root.theme.canvas
    }

    // Tracing aid: a reference image under the grid and geometry. It is a view
    // overlay, not document data, and is not saved with the project.
    Image {
        id: referenceUnderlay
        objectName: "referenceUnderlay"
        visible: root.controller.has_reference
        source: root.controller.reference_image
        x: root.controller.reference_rect.x
        y: root.controller.reference_rect.y
        width: root.controller.reference_rect.width
        height: root.controller.reference_rect.height
        opacity: root.controller.reference_opacity
        fillMode: Image.Stretch
        smooth: true
        onStatusChanged: {
            if (status === Image.Error) {
                root.controller.clear_reference_image()
            } else if (status === Image.Ready
                       && sourceSize.width > 0 && sourceSize.height > 0) {
                root.controller.set_reference_aspect(
                    sourceSize.width / sourceSize.height)
            }
        }
    }

    Shape {
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            strokeColor: root.theme.grid
            strokeWidth: 1
            fillColor: "transparent"
            PathSvg { path: root.controller.grid_minor_path }
        }
        ShapePath {
            strokeColor: root.theme.line
            strokeWidth: 1
            fillColor: "transparent"
            PathSvg { path: root.controller.grid_major_path }
        }
        ShapePath {
            strokeColor: root.theme.muted
            strokeWidth: 1.5
            fillColor: "transparent"
            PathSvg { path: root.controller.axes_path }
        }
        // Support face/plane reference: a viewing aid, never sketch geometry.
        ShapePath {
            objectName: "supportReference"
            strokeColor: root.accent
            strokeWidth: 1.5
            strokeStyle: ShapePath.DashLine
            dashPattern: [5, 3]
            fillColor: Qt.rgba(root.accent.r, root.accent.g, root.accent.b, 0.06)
            fillRule: ShapePath.OddEvenFill
            PathSvg { path: root.controller.support_reference_path }
        }
        // Closed profile fill (U13); OddEvenFill leaves inner holes clear.
        ShapePath {
            strokeColor: "transparent"
            strokeWidth: 0
            fillColor: Qt.rgba(root.accent.r, root.accent.g, root.accent.b,
                               root.theme.dark ? 0.14 : 0.09)
            fillRule: ShapePath.OddEvenFill
            PathSvg { path: root.controller.profile_fill_path }
        }
        // ESKD dimension lines and arrows (ADR-0004).
        ShapePath {
            strokeColor: root.theme.muted
            strokeWidth: 1
            fillColor: "transparent"
            PathSvg { path: root.controller.dimension_path }
        }
        ShapePath {
            strokeColor: root.theme.muted
            strokeWidth: 0.5
            fillColor: root.theme.muted
            PathSvg { path: root.controller.dimension_arrows_path }
        }
        // Live dimensions of the shape being drawn (U08).
        ShapePath {
            strokeColor: root.accent
            strokeWidth: 1
            strokeStyle: ShapePath.DashLine
            dashPattern: [3, 2]
            fillColor: "transparent"
            PathSvg { path: root.controller.preview_dimension_path }
        }
        ShapePath {
            strokeColor: root.accent
            strokeWidth: 0.5
            fillColor: root.accent
            PathSvg { path: root.controller.preview_dimension_arrows_path }
        }
        ShapePath {
            strokeColor: root.geometryColor
            strokeWidth: 2.5
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap
            joinStyle: ShapePath.RoundJoin
            PathSvg { path: root.controller.geometry_path }
        }
        // Trim removes this piece (err); extend adds it (dashed primary).
        ShapePath {
            strokeColor: root.controller.tool === "trim" ? root.theme.err : root.accent
            strokeWidth: 3
            strokeStyle: root.controller.tool === "trim" ? ShapePath.SolidLine
                                                         : ShapePath.DashLine
            dashPattern: [4, 3]
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap
            PathSvg { path: root.controller.edit_preview_path }
        }
        // Construction geometry (U04): thin dashed, not part of the outline.
        ShapePath {
            strokeColor: root.theme.muted
            strokeWidth: 2
            strokeStyle: ShapePath.DashLine
            dashPattern: [6, 4]
            fillColor: "transparent"
            PathSvg { path: root.controller.construction_path }
        }
        ShapePath {
            strokeColor: root.accent
            strokeWidth: 2
            strokeStyle: ShapePath.DashLine
            dashPattern: [4, 3]
            fillColor: "transparent"
            PathSvg { path: root.controller.preview_path }
        }
        ShapePath {
            strokeColor: root.geometryColor
            strokeWidth: 1.5
            fillColor: root.theme.surface
            PathSvg { path: root.controller.points_path }
        }
        ShapePath {
            strokeColor: root.accent
            strokeWidth: 1.5
            fillColor: root.accent
            PathSvg { path: root.controller.fixed_path }
        }
        // Open contour endpoints and untrimmed crossings (U13).
        ShapePath {
            strokeColor: root.theme.err
            strokeWidth: 2
            fillColor: Qt.rgba(root.theme.err.r, root.theme.err.g, root.theme.err.b, 0.16)
            PathSvg { path: root.controller.open_endpoints_path }
        }
        ShapePath {
            strokeColor: root.accent
            strokeWidth: 4
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap
            PathSvg { path: root.controller.selected_path }
        }
        ShapePath {
            strokeColor: root.accent
            strokeWidth: 3
            strokeStyle: ShapePath.DashLine
            dashPattern: [2, 2]
            fillColor: "transparent"
            PathSvg { path: root.controller.constraint_path }
        }
        ShapePath {
            strokeColor: root.theme.err
            strokeWidth: 4
            strokeStyle: ShapePath.DashLine
            dashPattern: [2.5, 1.25]
            fillColor: "transparent"
            PathSvg { path: root.controller.conflict_path }
        }
    }

    // Constraint badges (U14): geometric relations at a constant screen size.
    // They are chosen/highlighted from the pointer handler below, so they do
    // not steal drawing pointer events.
    Repeater {
        id: constraintGlyphs
        objectName: "constraintGlyphs"
        model: root.controller.constraint_glyphs
        delegate: Item {
            id: glyph
            required property var modelData
            required property int index
            objectName: "constraintGlyph_" + index
            width: 40
            height: 40
            x: modelData.x - width / 2
            y: modelData.y - height / 2
            readonly property bool bad: modelData.dependent || modelData.violated
            readonly property color tint: modelData.selected ? root.accent
                                            : bad ? root.theme.err
                                            : root.theme.muted
            Accessible.name: root.glyphName(modelData.kind)
            Accessible.role: Accessible.Button
            Rectangle {
                anchors.centerIn: parent
                width: 26
                height: 26
                radius: 8
                color: glyph.modelData.selected ? root.theme.primaryContainer
                                                : root.theme.surface
                border.width: glyph.modelData.selected ? 2 : 1
                border.color: glyph.modelData.selected ? root.accent
                              : glyph.bad ? root.theme.err : root.theme.line
                Label {
                    anchors.centerIn: parent
                    text: root.glyphSymbol(glyph.modelData.kind)
                    color: glyph.tint
                    font.pixelSize: 14
                    font.weight: Font.Medium
                }
            }
            HoverHandler { id: glyphHover }
            ToolTip.visible: glyphHover.hovered
            ToolTip.delay: 600
            ToolTip.text: root.glyphName(glyph.modelData.kind)
        }
    }

    // Dimension texts above their dimension lines (ESKD), each a 48 px
    // touch target; (x, y) is the bottom centre of the text.
    Repeater {
        id: dimensionLabels
        model: root.controller.dimension_labels
        delegate: Item {
            id: label
            required property var modelData
            required property int index
            readonly property real radians: modelData.angle * Math.PI / 180
            objectName: "dimensionLabel_" + index
            width: Math.max(48, text.implicitWidth + 16)
            height: 48
            // Rotating about the centre equals rotating about the text's
            // bottom centre once the centre is moved up by half the text.
            x: modelData.x + Math.sin(radians) * text.implicitHeight / 2 - width / 2
            y: modelData.y - Math.cos(radians) * text.implicitHeight / 2 - height / 2
            rotation: modelData.angle
            Rectangle {
                anchors.centerIn: parent
                width: text.implicitWidth + 4
                height: text.implicitHeight - 4
                color: root.theme.canvas
                opacity: 0.85
            }
            Label {
                id: text
                anchors.centerIn: parent
                text: label.modelData.text
                // Reference dimensions (U10) are muted: they show, not drive.
                color: label.modelData.bad ? root.theme.err
                     : label.modelData.reference ? root.theme.muted : root.accent
                font.pixelSize: 15
                font.weight: Font.Medium
            }
        }
    }

    // Reference dimensions have no value to edit (U10).
    function isReference(id) {
        for (let i = 0; i < dimensionLabels.count; ++i) {
            const label = dimensionLabels.itemAt(i)
            if (label && label.modelData.id === id) return label.modelData.reference === true
        }
        return false
    }

    // One-character visual of a geometric constraint (U14).
    function glyphSymbol(kind) {
        switch (kind) {
        case "horizontal": return "H"
        case "vertical": return "V"
        case "parallel": return "∥"
        case "perpendicular": return "⊥"
        case "tangent": return "T"
        case "equal": return "="
        case "coincident": return "◦"
        case "on_curve": return "◠"
        case "fix": return "F"
        }
        return "?"
    }

    function glyphName(kind) {
        switch (kind) {
        case "horizontal": return qsTr("Горизонтально")
        case "vertical": return qsTr("Вертикально")
        case "parallel": return qsTr("Параллельно")
        case "perpendicular": return qsTr("Перпендикулярно")
        case "tangent": return qsTr("Касание")
        case "equal": return qsTr("Равенство")
        case "coincident": return qsTr("Совпадение")
        case "on_curve": return qsTr("Точка на кривой")
        case "fix": return qsTr("Фиксация")
        }
        return qsTr("Ограничение")
    }

    // Constraint identifier under `p` (canvas px), or 0. The 40 px item is a
    // larger touch target than the 26 px badge.
    function glyphAt(p) {
        for (let i = 0; i < constraintGlyphs.count; ++i) {
            const glyph = constraintGlyphs.itemAt(i)
            if (glyph && glyph.contains(glyph.mapFromItem(root, p.x, p.y)))
                return glyph.modelData.id
        }
        return 0
    }

    // ID of the committed dimension whose text is at `p` (canvas px), or 0.
    function dimensionAt(p) {
        for (let i = 0; i < dimensionLabels.count; ++i) {
            const label = dimensionLabels.itemAt(i)
            if (label && label.contains(label.mapFromItem(root, p.x, p.y)))
                return label.modelData.id
        }
        return 0
    }

    // True when `p` (canvas px) is on a live dimension: the drawing tool
    // leaves such presses to the label.
    function onLiveLabel(p) {
        // The dimension tool's preview follows the pointer by design (U10):
        // its label is placed, not clicked.
        if (root.controller.tool === "dimension") return false
        for (let i = 0; i < liveLabels.count; ++i) {
            const label = liveLabels.itemAt(i)
            if (label && label.contains(label.mapFromItem(root, p.x, p.y))) return true
        }
        return false
    }

    Repeater {
        id: liveLabels
        model: root.controller.preview_dimension_labels
        delegate: Item {
            id: live
            required property var modelData
            required property int index
            readonly property real radians: modelData.angle * Math.PI / 180
            objectName: "previewDimensionLabel_" + index
            width: Math.max(48, liveText.implicitWidth + 16)
            height: 48
            x: modelData.x + Math.sin(radians) * liveText.implicitHeight / 2 - width / 2
            y: modelData.y - Math.cos(radians) * liveText.implicitHeight / 2 - height / 2
            rotation: modelData.angle
            Rectangle {
                anchors.centerIn: parent
                width: liveText.implicitWidth + 10
                height: liveText.implicitHeight + 2
                radius: 4
                color: root.theme.primaryContainer
            }
            Label {
                id: liveText
                anchors.centerIn: parent
                text: live.modelData.text
                color: root.accent
                font.pixelSize: 15
                font.weight: Font.Medium
            }
            TapHandler { onTapped: root.previewDimensionClicked() }
        }
    }

    Shape {
        anchors.fill: parent
        visible: root.controller.chamfer_handle.visible === true
        ShapePath {
            strokeColor: root.accent
            strokeWidth: 1.5
            strokeStyle: ShapePath.DashLine
            fillColor: "transparent"
            PathSvg { path: root.controller.chamfer_handle.leader || "" }
        }
    }

    // The hit area is larger than the grip; its offset keeps the finger
    // away from the actual chamfer. This control also works in pan mode.
    Item {
        id: chamferHandle
        objectName: root.controller.tool === "fillet" ? "filletHandle" : "chamferHandle"
        readonly property var grip: root.controller.chamfer_handle
        visible: grip.visible === true
        width: 56
        height: 56
        x: (grip.x || 0) - width / 2
        y: (grip.y || 0) - height / 2
        Rectangle {
            anchors.centerIn: parent
            width: 34
            height: 34
            radius: 17
            color: gripDrag.active ? root.theme.primary : root.theme.primaryContainer
            border.color: root.accent
            border.width: 2
            Label {
                anchors.centerIn: parent
                text: "↔"
                font.pixelSize: 24
                color: gripDrag.active ? root.theme.onPrimary : root.accent
                rotation: chamferHandle.grip.angle || 0
            }
        }
        DragHandler {
            id: gripDrag
            objectName: "chamferGripDrag"
            target: null
            acceptedButtons: Qt.LeftButton
            acceptedDevices: PointerDevice.AllDevices
            // The canvas pan handler is also a DragHandler; let this
            // local grip take over, while still allowing a two-finger pinch.
            grabPermissions: PointerHandler.CanTakeOverFromAnything
                             | PointerHandler.ApprovesTakeOverByHandlersOfDifferentType
            // Project the full vector once: independent axis clamping
            // would alter a perpendicular drag at a size limit.
            onTranslationChanged: (delta) => root.controller.resize_chamfer(delta.x, delta.y)
        }
    }

    // Snap indicator: ring on a point, small ring on a curve, × on an
    // intersection, small diamond on the grid.
    Item {
        id: snapIndicator
        objectName: "snapIndicator"
        readonly property string kind: root.controller.snap_kind
        visible: root.controller.snap_visible
        width: kind === "point" ? 18 : kind === "intersection" ? 16 : 10
        height: width
        x: root.controller.snap_x - width / 2
        y: root.controller.snap_y - height / 2
        Rectangle {
            visible: snapIndicator.kind !== "intersection"
            anchors.fill: parent
            radius: snapIndicator.kind === "grid" ? 0 : width / 2
            rotation: snapIndicator.kind === "grid" ? 45 : 0
            color: "transparent"
            border.color: root.accent
            border.width: 2
        }
        Repeater {
            model: snapIndicator.kind === "intersection" ? [45, -45] : []
            Rectangle {
                required property int modelData
                anchors.centerIn: parent
                width: parent.width
                height: 2.5
                radius: 1
                color: root.accent
                rotation: modelData
            }
        }
    }

    HoverHandler {
        id: hover
        // The rubber band holds still over its own live dimension, so the
        // label can be clicked instead of running away from the pointer.
        onPointChanged: if (!root.onLiveLabel(point.position))
                            root.controller.hover(point.position.x, point.position.y)
    }

    // Drives the active tool: mouse, touchpad, stylus, and touch when
    // fingers draw. Wayland reports laptop touchpads as TouchPad.
    PointHandler {
        id: toolPoint
        objectName: "toolPoint"
        property point last
        // The press started on a live dimension label (U08).
        property bool onLabel: false
        // The press started on a dimension text (U09): a tap edits it, a
        // drag moves it.
        property var dimensionId: 0
        // The press started on a constraint badge (U14).
        property var glyphId: 0
        property bool moved: false
        property point pressed
        acceptedButtons: Qt.LeftButton
        acceptedDevices: root.controller.finger_draws
                         ? PointerDevice.AllDevices
                         : PointerDevice.AllDevices & ~PointerDevice.TouchScreen
        onActiveChanged: {
            if (active) {
                last = point.position
                // Chamfer taps select lines; dimension touch targets can
                // overlap them and must not open an unrelated editor.
                dimensionId = (root.controller.tool === "chamfer" || root.controller.tool === "fillet")
                              ? 0 : root.dimensionAt(last)
                moved = false
                pressed = last
                onLabel = dimensionId === 0 && root.onLiveLabel(last)
                glyphId = dimensionId === 0 && !onLabel
                          && root.controller.tool === "select"
                          ? root.glyphAt(last) : 0
                if (dimensionId === 0 && !onLabel && glyphId === 0)
                    root.controller.press(last.x, last.y)
            } else if (dimensionId !== 0) {
                if (moved) root.controller.end_dimension_drag()
                else if (!root.isReference(dimensionId)) root.dimensionClicked(dimensionId)
                dimensionId = 0
            } else if (onLabel) {
                onLabel = false
            } else if (glyphId !== 0) {
                if (!moved) root.controller.selected_constraint = glyphId
                glyphId = 0
            } else {
                root.controller.release(last.x, last.y)
            }
        }
        onPointChanged: {
            if (!active || onLabel || glyphId !== 0) return
            if (dimensionId !== 0) {
                const p = point.position
                if (!moved && Math.hypot(p.x - pressed.x, p.y - pressed.y) > 6)
                    moved = root.controller.begin_dimension_drag(dimensionId)
                if (moved) root.controller.drag_dimension(p.x, p.y)
                return
            }
            last = point.position
            root.controller.drag(last.x, last.y)
        }
    }

    // Middle or right mouse button pans.
    DragHandler {
        target: null
        acceptedButtons: Qt.MiddleButton | Qt.RightButton
        xAxis.onActiveValueChanged: (delta) => root.controller.pan(delta, 0)
        yAxis.onActiveValueChanged: (delta) => root.controller.pan(0, delta)
    }

    // One finger pans when fingers do not draw.
    DragHandler {
        target: null
        enabled: !root.controller.finger_draws && !gripDrag.active
        acceptedDevices: PointerDevice.TouchScreen
        xAxis.onActiveValueChanged: (delta) => root.controller.pan(delta, 0)
        yAxis.onActiveValueChanged: (delta) => root.controller.pan(0, delta)
    }

    PinchHandler {
        target: null
        onTranslationChanged: (delta) => root.controller.pan(delta.x, delta.y)
        onScaleChanged: (delta) => root.controller.zoom_at(
                            centroid.position.x, centroid.position.y, delta)
    }

    WheelHandler {
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
        onWheel: (event) => root.controller.zoom_at(
                     event.x, event.y, Math.pow(1.0015, event.angleDelta.y))
    }

    // Reference-underlay controls: opacity, width in mm and 1 mm nudges.
    Rectangle {
        id: underlayPanel
        objectName: "underlayPanel"
        visible: root.controller.has_reference
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.rightMargin: 12
        anchors.bottomMargin: 172
        width: 236
        height: underlayColumn.implicitHeight + 24
        radius: 12
        color: root.theme.surface
        border.color: root.theme.line
        z: 6
        Column {
            id: underlayColumn
            anchors.fill: parent
            anchors.margins: 12
            spacing: 6
            Label {
                text: qsTr("Подложка")
                color: root.theme.ink
                font.bold: true
            }
            Label {
                text: qsTr("Прозрачность")
                color: root.theme.muted
                font.pixelSize: 12
            }
            Slider {
                objectName: "underlayOpacity"
                width: parent.width
                from: 0.05
                to: 0.9
                value: root.controller.reference_opacity
                onMoved: root.controller.reference_opacity = value
            }
            Label {
                text: qsTr("Ширина: %1 мм")
                          .arg(Math.round(root.controller.reference_width))
                color: root.theme.muted
                font.pixelSize: 12
            }
            Slider {
                objectName: "underlayWidth"
                width: parent.width
                from: 10
                to: 400
                stepSize: 1
                value: root.controller.reference_width
                onMoved: root.controller.reference_width = value
            }
            Row {
                spacing: 2
                Button {
                    objectName: "underlayLeft"
                    text: "←"
                    flat: true
                    width: 40
                    height: 36
                    padding: 0
                    onClicked: root.controller.nudge_reference(-1, 0)
                }
                Button {
                    objectName: "underlayRight"
                    text: "→"
                    flat: true
                    width: 40
                    height: 36
                    padding: 0
                    onClicked: root.controller.nudge_reference(1, 0)
                }
                Button {
                    objectName: "underlayUp"
                    text: "↑"
                    flat: true
                    width: 40
                    height: 36
                    padding: 0
                    onClicked: root.controller.nudge_reference(0, 1)
                }
                Button {
                    objectName: "underlayDown"
                    text: "↓"
                    flat: true
                    width: 40
                    height: 36
                    padding: 0
                    onClicked: root.controller.nudge_reference(0, -1)
                }
            }
            Row {
                spacing: 2
                Button {
                    objectName: "underlayCenter"
                    text: qsTr("Центр")
                    flat: true
                    onClicked: root.controller.center_reference()
                }
                Button {
                    objectName: "underlayClear"
                    text: qsTr("Убрать")
                    flat: true
                    onClicked: root.controller.clear_reference_image()
                }
            }
        }
    }

    Rectangle {
        id: supportReferenceChip
        objectName: "supportReferenceChip"
        visible: root.controller.has_support_reference
        anchors.left: parent.left
        anchors.leftMargin: 92
        anchors.top: parent.top
        anchors.topMargin: 82
        radius: 12
        color: root.theme.surface
        border.color: root.accent
        opacity: 0.96
        implicitWidth: supportReferenceText.implicitWidth + 24
        implicitHeight: 34
        Text {
            id: supportReferenceText
            anchors.centerIn: parent
            text: root.controller.support_reference_label
            color: root.theme.ink
            font.pixelSize: 13
        }
    }

}
