import QtQuick
import QtQuick.Controls.Material
import QtQuick.Layouts
import QtQuick.Dialogs as FileDialogs
import SketchCAD.Plugins 1.0

// Tablet shell from design/sketchcad-tablet.html (tablet-shell.adoc).
ApplicationWindow {
    id: window
    readonly property bool compactHeader: width < 1150
    readonly property bool cornerTool: sketch.tool === "chamfer" || sketch.tool === "fillet"
    readonly property string cornerStep: sketch.tool === "fillet" ? sketch.fillet_step : sketch.chamfer_step
    // Part mode exists only in builds with the OCCT backend: the `part` context
    // property is set there and only there (part-workflow.adoc).
    readonly property bool partAvailable: typeof part !== "undefined"
    readonly property bool assemblyOnly: typeof part !== "undefined" && part.assemblyOnly
    property bool partMode: false
    property bool assemblyMode: false
    property bool drawingMode: false
    property bool aiChatOpen: false
    // Workspaces and their order come from the plugin registry
    // (plugin-system.adoc). Built-in shell workspaces activate here; any other
    // plugin workspace is loaded by the generic Loader from its `page`.
    readonly property var activeWorkspaceInfo: PluginRegistry.workspace(PluginRegistry.active_workspace)
    readonly property bool genericWorkspaceMode: activeWorkspaceInfo
                                                   && String(activeWorkspaceInfo.page || "").length > 0
    readonly property bool houseMode: PluginRegistry.active_workspace === "house"
    // Sketch-only overlays, rails and shortcuts are hidden in all 3D modes.
    readonly property bool sketchMode: !partMode && !drawingMode && !assemblyMode
                                         && !assemblyOnly && !genericWorkspaceMode

    function workspaceAvailable(workspace) {
        if (!workspace) return false
        const requirement = workspace.requires || "none"
        if (requirement === "assembly")
            return window.partAvailable && part.assembly_available
        if (requirement === "modeling")
            return window.partAvailable && !window.assemblyOnly
        return !window.assemblyOnly
    }
    function workspaceCaption(workspace) {
        if (!workspace) return ""
        if (workspace.id === "part") return window.partAvailable ? "" : "1.0"
        if (workspace.id === "assembly")
            return window.partAvailable && part.assembly_available ? "MVP" : "1.0"
        if (workspace.id === "drawing") return window.partAvailable ? "" : "1.0"
        return ""
    }
    function enterHouseMode() { window.activateWorkspace("house") }
    function enterRenderMode() { window.activateWorkspace("render") }
    function leavePluginWorkspace() {
        if (window.genericWorkspaceMode)
            PluginRegistry.active_workspace = "sketch"
    }
    function activateWorkspace(id) {
        if (id === "sketch") {
            editor.close()
            window.leavePartMode()
            window.leaveAssemblyMode()
            window.leaveDrawingMode()
            sketch.prepare_file_operation()
            PluginRegistry.active_workspace = "sketch"
            return
        }
        if (id === "part") { window.enterPartMode(); return }
        if (id === "assembly") { window.enterAssemblyMode(); return }
        if (id === "drawing") { window.enterDrawingMode(); return }
        const workspace = PluginRegistry.workspace(id)
        if (!window.workspaceAvailable(workspace)) return
        editor.close()
        window.leavePartMode()
        window.leaveAssemblyMode()
        window.leaveDrawingMode()
        sketch.prepare_file_operation()
        PluginRegistry.active_workspace = id
    }
    function enterPartMode() {
        if (!window.partAvailable || window.assemblyOnly) return
        window.leavePluginWorkspace()
        window.leaveAssemblyMode()
        editor.close()
        sketch.prepare_file_operation()
        window.drawingMode = false
        window.partMode = true
        PluginRegistry.active_workspace = "part"
    }
    function leavePartMode() {
        if (window.partMode && partAvailable && part.previewing) part.cancel()
        window.partMode = false
        if (PluginRegistry.active_workspace === "part")
            PluginRegistry.active_workspace = "sketch"
    }
    function enterAssemblyMode() {
        if (!window.partAvailable || !part.assembly_available) return
        if (window.assemblyMode && part.assembly_mode()) return
        editor.close()
        window.leavePluginWorkspace()
        window.leavePartMode()
        window.leaveDrawingMode()
        sketch.prepare_file_operation()
        if (!part.enter_assembly_mode()) return
        window.assemblyMode = true
        PluginRegistry.active_workspace = "assembly"
    }
    function leaveAssemblyMode() {
        if (!window.assemblyMode) return
        if (window.partAvailable) part.leave_assembly_mode()
        window.assemblyMode = false
        if (PluginRegistry.active_workspace === "assembly")
            PluginRegistry.active_workspace = "sketch"
    }
    function enterDrawingMode() {
        if (!window.partAvailable || window.assemblyOnly) return
        editor.close()
        window.leavePluginWorkspace()
        window.leavePartMode()
        window.leaveAssemblyMode()
        sketch.prepare_file_operation()
        window.drawingMode = true
        PluginRegistry.active_workspace = "drawing"
    }
    function leaveDrawingMode() {
        window.drawingMode = false
        if (PluginRegistry.active_workspace === "drawing")
            PluginRegistry.active_workspace = "sketch"
    }
    function undoDocument() {
        if (partAvailable && part.previewing) part.cancel()
        sketch.undo()
    }
    function redoDocument() {
        if (partAvailable && part.previewing) part.cancel()
        sketch.redo()
    }

    visible: true
    width: 1280
    height: 800
    minimumWidth: 720
    minimumHeight: 480
    title: project.display_name + (project.dirty ? " *" : "") + " — SketchCAD"
    property bool closeAuthorized: false
    property bool syncingFileDialogs: false
    onClosing: function(event) {
        if (!closeAuthorized) {
            event.accepted = false
            project.request_close()
        }
    }
    Shortcut { sequences: [StandardKey.New]; enabled: !project.busy; onActivated: project.request_new() }
    Shortcut { sequences: [StandardKey.Open]; enabled: !project.busy; onActivated: project.request_open() }
    Shortcut { sequences: [StandardKey.Save]; enabled: !project.busy; onActivated: project.request_save() }
    Shortcut { sequence: "Ctrl+Shift+S"; enabled: !project.busy; onActivated: project.request_save_as() }
    FileDialogs.FileDialog {
        id: projectOpenDialog
        objectName: "projectOpenDialog"
        title: qsTr("Открыть проект")
        fileMode: FileDialogs.FileDialog.OpenFile
        nameFilters: [qsTr("Проекты SketchCAD (*.sketchcad)"), qsTr("Все файлы (*)")]
        onAccepted: project.accept_file(selectedFile)
        onRejected: if (!window.syncingFileDialogs) project.cancel_file()
    }
    FileDialogs.FileDialog {
        id: referenceImageDialog
        objectName: "referenceImageDialog"
        title: qsTr("Подложка для эскиза")
        fileMode: FileDialogs.FileDialog.OpenFile
        nameFilters: [qsTr("Изображения (*.png *.jpg *.jpeg *.webp *.bmp)"),
                      qsTr("Все файлы (*)")]
        onAccepted: sketch.set_reference_image(selectedFile.toString())
    }
    FileDialogs.FileDialog {
        id: projectSaveDialog
        objectName: "projectSaveDialog"
        title: qsTr("Сохранить проект")
        fileMode: FileDialogs.FileDialog.SaveFile
        defaultSuffix: "sketchcad"
        nameFilters: [qsTr("Проекты SketchCAD (*.sketchcad)"), qsTr("Все файлы (*)")]
        onAccepted: project.accept_file(selectedFile)
        onRejected: if (!window.syncingFileDialogs) project.cancel_file()
    }
    Dialog {
        id: unsavedDialog
        objectName: "unsavedDialog"
        width: Math.min(560, window.width - 40)
        anchors.centerIn: parent
        modal: true
        title: qsTr("Сохранить изменения?")
        closePolicy: Popup.CloseOnEscape
        onRejected: project.answer_unsaved("cancel")
        contentItem: Label {
            text: qsTr("В проекте есть несохранённые изменения.")
            wrapMode: Text.WordWrap
        }
        footer: DialogButtonBox {
            Button {
                objectName: "unsavedSave"
                text: qsTr("Сохранить")
                DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
                onClicked: { unsavedDialog.close(); project.answer_unsaved("save") }
            }
            Button {
                objectName: "unsavedDiscard"
                text: qsTr("Не сохранять")
                DialogButtonBox.buttonRole: DialogButtonBox.DestructiveRole
                onClicked: { unsavedDialog.close(); project.answer_unsaved("discard") }
            }
            Button {
                objectName: "unsavedCancel"
                text: qsTr("Отмена")
                DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
                onClicked: { unsavedDialog.close(); project.answer_unsaved("cancel") }
            }
        }
    }
    Dialog {
        id: projectErrorDialog
        objectName: "projectErrorDialog"
        anchors.centerIn: parent
        width: Math.min(480, window.width - 40)
        modal: true
        title: qsTr("Не удалось выполнить операцию")
        standardButtons: Dialog.Ok
        property string message: ""
        contentItem: Label { text: projectErrorDialog.message; wrapMode: Text.WordWrap }
    }
    Connections {
        target: project
        function onAsk_unsaved() { unsavedDialog.open() }
        function onChoose_open() {
            window.syncingFileDialogs = true
            projectSaveDialog.close()
            window.syncingFileDialogs = false
            projectOpenDialog.open()
        }
        function onChoose_save(suggested_url) {
            if (suggested_url.toString().length) projectSaveDialog.selectedFile = suggested_url
            projectSaveDialog.open()
        }
        function onClose_ready() { window.closeAuthorized = true; window.close() }
        function onDocument_replaced() {
            editor.close()
            window.leavePluginWorkspace()
            window.leaveAssemblyMode()
            window.leavePartMode()
            if (window.partAvailable && part.assemblyOnly)
                Qt.callLater(window.enterAssemblyMode)
        }
        function onChanged() {
            if (!project.busy) {
                window.syncingFileDialogs = true
                projectOpenDialog.close()
                projectSaveDialog.close()
                window.syncingFileDialogs = false
            }
        }
        function onError(key) {
            const messages = {
                project_unreadable: qsTr("Не удалось прочитать файл. Проверьте путь и доступ к нему."),
                project_model_invalid: qsTr("Не удалось перестроить модель или моделирующий модуль недоступен. Текущий проект сохранён."),
                project_invalid: qsTr("Файл повреждён или не является корректным проектом SketchCAD."),
                project_version: qsTr("Проект создан в неподдерживаемой версии формата. Откройте его в более новой версии SketchCAD."),
                project_too_large: qsTr("Проект превышает допустимый размер или количество объектов."),
                project_write_failed: qsTr("Не удалось сохранить проект. Проверьте свободное место и доступ к папке. Предыдущий файл сохранён."),
                project_unsupported_url: qsTr("Выберите локальный файл проекта."),
                recovery_cleanup_failed: qsTr("Проект сохранён, но копию восстановления удалить не удалось. Повторим автоматически; закрыть проект можно после успешной попытки."),
                recovery_locked: qsTr("Эту копию сейчас использует другое окно SketchCAD."),
                recovery_restore_failed: qsTr("Не удалось восстановить копию. Текущий проект не изменён.")
            }
            projectErrorDialog.message = messages[key] || messages.project_invalid
            projectErrorDialog.open()
        }
    }
    Dialog {
        id: sketchTextDialog
        objectName: "sketchTextDialog"
        title: qsTr("Текст в эскиз")
        modal: true
        width: 320
        standardButtons: Dialog.NoButton
        contentItem: ColumnLayout {
            spacing: 8
            TextField { id: sketchTextValue; objectName: "sketchTextValue"; text: "PASTA" }
            TextField { id: sketchTextHeight; objectName: "sketchTextHeight"; text: "12" }
            RowLayout {
                Button {
                    objectName: "sketchTextAdd"
                    text: qsTr("Добавить")
                    Layout.fillWidth: true
                    onClicked: {
                        if (sketch.sketch_text(sketchTextValue.text,
                                               Number(sketchTextHeight.text)))
                            sketchTextDialog.close()
                    }
                }
                Button { text: qsTr("Отмена"); onClicked: sketchTextDialog.close() }
            }
        }
    }
    FileDialogs.FileDialog {
        id: fontFileDialog
        objectName: "fontFileDialog"
        title: qsTr("Файл шрифта")
        nameFilters: [qsTr("Шрифты (*.ttf *.otf)")]
        onAccepted: fontFile.text = selectedFile.toLocalFile()
    }
    Dialog {
        id: sketchFontDialog
        objectName: "sketchFontDialog"
        title: qsTr("Текст кастомного шрифта")
        modal: true
        width: 380
        standardButtons: Dialog.NoButton
        contentItem: ColumnLayout {
            spacing: 8
            Label {
                Layout.fillWidth: true
                text: qsTr("Контуры TTF/OTF добавляются в новый эскиз на опоре активного эскиза. Исходный эскиз остаётся.")
                color: theme.muted
                font.pixelSize: 12
                wrapMode: Text.WordWrap
            }
            RowLayout {
                TextField {
                    id: fontFile
                    objectName: "fontFile"
                    placeholderText: qsTr("Путь к TTF/OTF")
                    Layout.fillWidth: true
                }
                Button {
                    objectName: "fontBrowse"
                    text: qsTr("…")
                    onClicked: fontFileDialog.open()
                }
            }
            GridLayout {
                columns: 2
                Label { text: qsTr("Текст") }
                TextField { id: fontText; objectName: "fontText"; text: "Galaxy"; Layout.fillWidth: true }
                Label { text: qsTr("Высота, мм") }
                TextField { id: fontHeight; objectName: "fontHeight"; text: "12"; Layout.fillWidth: true }
            }
            Label {
                id: fontDialogError
                objectName: "fontDialogError"
                Layout.fillWidth: true
                color: theme.err
                font.pixelSize: 12
                wrapMode: Text.WordWrap
                text: ""
            }
            RowLayout {
                Button {
                    objectName: "fontApply"
                    text: qsTr("Импортировать")
                    Layout.fillWidth: true
                    onClicked: {
                        if (part.add_font_sketch(fontFile.text,
                                                 fontText.text,
                                                 Number(fontHeight.text))) {
                            sketchFontDialog.close()
                        } else {
                            fontDialogError.text = part.error
                        }
                    }
                }
                Button { text: qsTr("Отмена"); onClicked: sketchFontDialog.close() }
            }
        }
        onOpened: fontDialogError.text = ""
    }
    Dialog {
        id: sketchPatternDialog
        objectName: "sketchPatternDialog"
        title: qsTr("Массив эскиза")
        modal: true
        width: 320
        standardButtons: Dialog.NoButton
        contentItem: ColumnLayout {
            spacing: 8
            GridLayout {
                columns: 2
                TextField { id: sketchPatternCountX; objectName: "sketchPatternCountX"; text: "2" }
                TextField { id: sketchPatternStepX; objectName: "sketchPatternStepX"; text: "20" }
                TextField { id: sketchPatternCountY; objectName: "sketchPatternCountY"; text: "1" }
                TextField { id: sketchPatternStepY; objectName: "sketchPatternStepY"; text: "0" }
            }
            RowLayout {
                Button {
                    objectName: "sketchPatternAdd"
                    text: qsTr("Размножить")
                    Layout.fillWidth: true
                    onClicked: {
                        if (part.add_parametric_linear_pattern(
                                Number(sketchPatternCountX.text),
                                Number(sketchPatternStepX.text),
                                Number(sketchPatternCountY.text),
                                Number(sketchPatternStepY.text))) {
                            sketchPatternDialog.close()
                            window.enterPartMode()
                        }
                    }
                }
                Button { text: qsTr("Отмена"); onClicked: sketchPatternDialog.close() }
            }
        }
    }
    Dialog {
        id: sketchParametricTextDialog
        objectName: "sketchParametricTextDialog"
        title: qsTr("Параметрический текст")
        modal: true
        width: 340
        standardButtons: Dialog.NoButton
        contentItem: ColumnLayout {
            spacing: 8
            TextField { id: parametricTextValue; objectName: "parametricTextValue"; text: "PASTA" }
            GridLayout {
                columns: 2
                Label { text: qsTr("Высота") }
                TextField { id: parametricTextHeight; objectName: "parametricTextHeight"; text: "12" }
                Label { text: qsTr("Глубина") }
                TextField { id: parametricTextDepth; objectName: "parametricTextDepth"; text: "1" }
            }
            CheckBox { id: parametricTextRaised; objectName: "parametricTextRaised"; text: qsTr("Выступающая") }
            RowLayout {
                Button {
                    objectName: "parametricTextApply"
                    text: qsTr("Создать")
                    Layout.fillWidth: true
                    onClicked: {
                        if (part.add_parametric_text(parametricTextValue.text,
                                                     Number(parametricTextHeight.text),
                                                     Number(parametricTextDepth.text),
                                                     parametricTextRaised.checked)) {
                            sketchParametricTextDialog.close()
                            window.enterPartMode()
                        }
                    }
                }
                Button { text: qsTr("Отмена"); onClicked: sketchParametricTextDialog.close() }
            }
        }
    }
    Dialog {
        id: sketchParametricMirrorDialog
        objectName: "sketchParametricMirrorDialog"
        title: qsTr("Параметрическое зеркало")
        modal: true
        width: 300
        standardButtons: Dialog.NoButton
        contentItem: RowLayout {
            spacing: 8
            Button {
                objectName: "parametricMirrorX"
                text: qsTr("По X")
                Layout.fillWidth: true
                onClicked: {
                    if (part.add_parametric_mirror(true)) {
                        sketchParametricMirrorDialog.close()
                        window.enterPartMode()
                    }
                }
            }
            Button {
                objectName: "parametricMirrorY"
                text: qsTr("По Y")
                Layout.fillWidth: true
                onClicked: {
                    if (part.add_parametric_mirror(false)) {
                        sketchParametricMirrorDialog.close()
                        window.enterPartMode()
                    }
                }
            }
            Button { text: qsTr("Отмена"); onClicked: sketchParametricMirrorDialog.close() }
        }
    }
    Dialog {
        id: sketchFillDialog
        objectName: "sketchFillDialog"
        title: qsTr("Заполнить область ромбами")
        modal: true
        width: 360
        standardButtons: Dialog.NoButton
        contentItem: ColumnLayout {
            spacing: 8
            Label {
                Layout.fillWidth: true
                text: qsTr("В замкнутых контурах активного эскиза создаётся новый эскиз с отверстиями-ромбами. Исходный контур остаётся.")
                color: theme.muted
                font.pixelSize: 12
                wrapMode: Text.WordWrap
            }
            GridLayout {
                columns: 2
                Label { text: qsTr("Шаг X, мм") }
                TextField { id: fillStepX; objectName: "fillStepX"; text: "15" }
                Label { text: qsTr("Шаг Y, мм") }
                TextField { id: fillStepY; objectName: "fillStepY"; text: "15" }
                Label { text: qsTr("Ромб по X, мм") }
                TextField { id: fillDiamondX; objectName: "fillDiamondX"; text: "8" }
                Label { text: qsTr("Ромб по Y, мм") }
                TextField { id: fillDiamondY; objectName: "fillDiamondY"; text: "8" }
                Label { text: qsTr("Отступ от края, мм") }
                TextField { id: fillMargin; objectName: "fillMargin"; text: "2" }
            }
            Label {
                id: fillDialogError
                objectName: "fillDialogError"
                Layout.fillWidth: true
                color: theme.err
                font.pixelSize: 12
                wrapMode: Text.WordWrap
                text: ""
            }
            Label {
                Layout.fillWidth: true
                text: qsTr("Затем завершите эскиз и нажмите «Насквозь» в режиме «Деталь».")
                color: theme.muted
                font.pixelSize: 12
                wrapMode: Text.WordWrap
            }
            RowLayout {
                Button {
                    objectName: "fillApply"
                    text: qsTr("Заполнить")
                    Layout.fillWidth: true
                    onClicked: {
                        if (part.add_diamond_fill_sketch(
                                Number(fillStepX.text),
                                Number(fillStepY.text),
                                Number(fillDiamondX.text),
                                Number(fillDiamondY.text),
                                Number(fillMargin.text))) {
                            sketchFillDialog.close()
                        } else {
                            fillDialogError.text = part.error
                        }
                    }
                }
                Button { text: qsTr("Отмена"); onClicked: sketchFillDialog.close() }
            }
        }
        onOpened: fillDialogError.text = ""
    }
    Dialog {
        id: honeycombFillDialog
        objectName: "honeycombFillDialog"
        title: qsTr("Заполнить область сотами")
        modal: true
        width: 380
        standardButtons: Dialog.NoButton
        contentItem: ColumnLayout {
            spacing: 8
            Label {
                Layout.fillWidth: true
                text: qsTr("В замкнутых контурах активного эскиза создаётся новый эскиз с отверстиями-сотами. Исходный контур остаётся.")
                color: theme.muted
                font.pixelSize: 12
                wrapMode: Text.WordWrap
            }
            GridLayout {
                columns: 2
                Label { text: qsTr("Сота по лыскам, мм") }
                TextField { id: honeycombCell; objectName: "honeycombCell"; text: "8" }
                Label { text: qsTr("Толщина стенки, мм") }
                TextField { id: honeycombWall; objectName: "honeycombWall"; text: "1.5" }
                Label { text: qsTr("Отступ от края, мм") }
                TextField { id: honeycombMargin; objectName: "honeycombMargin"; text: "2" }
            }
            CheckBox {
                id: honeycombFlatTop
                objectName: "honeycombFlatTop"
                text: qsTr("Плоская сторона сверху")
                checked: false
            }
            Label {
                id: honeycombDialogError
                objectName: "honeycombDialogError"
                Layout.fillWidth: true
                color: theme.err
                font.pixelSize: 12
                wrapMode: Text.WordWrap
                text: ""
            }
            Label {
                Layout.fillWidth: true
                text: qsTr("Затем завершите эскиз и нажмите «Насквозь» или «Глубина» в режиме «Деталь».")
                color: theme.muted
                font.pixelSize: 12
                wrapMode: Text.WordWrap
            }
            RowLayout {
                Button {
                    objectName: "honeycombApply"
                    text: qsTr("Заполнить")
                    Layout.fillWidth: true
                    onClicked: {
                        if (part.add_honeycomb_fill_sketch(
                                Number(honeycombCell.text),
                                Number(honeycombWall.text),
                                Number(honeycombMargin.text),
                                honeycombFlatTop.checked)) {
                            honeycombFillDialog.close()
                        } else {
                            honeycombDialogError.text = part.error
                        }
                    }
                }
                Button { text: qsTr("Отмена"); onClicked: honeycombFillDialog.close() }
            }
        }
        onOpened: honeycombDialogError.text = ""
    }
    Dialog {
        id: sketchParametricDialog
        objectName: "sketchParametricDialog"
        title: qsTr("Параметрический круговой массив")
        modal: true
        width: 340
        standardButtons: Dialog.NoButton
        contentItem: ColumnLayout {
            spacing: 8
            Label { text: qsTr("Создаёт редактируемую фичу из выделенного контура"); color: theme.muted }
            GridLayout {
                columns: 2
                Label { text: qsTr("Количество") }
                TextField { id: parametricCount; objectName: "parametricCount"; text: "6" }
                Label { text: qsTr("Шаг, °") }
                TextField { id: parametricStep; objectName: "parametricStep"; text: "60" }
            }
            CheckBox { id: parametricFull; objectName: "parametricFull"; text: qsTr("Полный круг (360°)"); checked: true }
            RowLayout {
                Button {
                    objectName: "parametricApply"
                    text: qsTr("Создать")
                    Layout.fillWidth: true
                    onClicked: {
                        const count = Number(parametricCount.text)
                        const step = parametricFull.checked
                            ? 360 / count : Number(parametricStep.text)
                        if (part.add_parametric_pattern(count, step)) {
                            sketchParametricDialog.close()
                            window.enterPartMode()
                        }
                    }
                }
                Button { text: qsTr("Отмена"); onClicked: sketchParametricDialog.close() }
            }
        }
    }
    Dialog {
        id: sketchCircularDialog
        objectName: "sketchCircularDialog"
        title: qsTr("Круговой массив выделенного")
        modal: true
        width: 320
        standardButtons: Dialog.NoButton
        contentItem: ColumnLayout {
            spacing: 8
            Label { text: qsTr("Выделите элемент выреза; повторится весь контур"); color: theme.muted }
            GridLayout {
                columns: 2
                Label { text: qsTr("Количество") }
                TextField { id: circularCount; objectName: "circularCount"; text: "6" }
                Label { text: qsTr("Шаг, °") }
                TextField { id: circularStep; objectName: "circularStep"; text: "60" }
            }
            CheckBox { id: circularFull; objectName: "circularFull"; text: qsTr("Полный круг (360°)"); checked: true }
            RowLayout {
                Button {
                    objectName: "circularApply"
                    text: qsTr("Размножить")
                    Layout.fillWidth: true
                    onClicked: {
                        const count = Number(circularCount.text)
                        const step = circularFull.checked
                            ? 360 / count : Number(circularStep.text)
                        if (part.add_parametric_pattern(count, step)) {
                            sketchCircularDialog.close()
                            window.enterPartMode()
                        }
                    }
                }
                Button { text: qsTr("Отмена"); onClicked: sketchCircularDialog.close() }
            }
        }
    }
    Dialog {
        id: sketchMirrorDialog
        objectName: "sketchMirrorDialog"
        title: qsTr("Симметрия эскиза")
        modal: true
        width: 320
        standardButtons: Dialog.NoButton
        contentItem: ColumnLayout {
            spacing: 8
            Button {
                objectName: "sketchMirrorX"
                text: qsTr("Зеркало по X")
                Layout.fillWidth: true
                Layout.minimumWidth: 180
                onClicked: {
                    if (part.add_parametric_mirror(true)) {
                        sketchMirrorDialog.close()
                        window.enterPartMode()
                    }
                }
            }
            Button {
                objectName: "sketchMirrorY"
                text: qsTr("Зеркало по Y")
                Layout.fillWidth: true
                Layout.minimumWidth: 180
                onClicked: {
                    if (part.add_parametric_mirror(false)) {
                        sketchMirrorDialog.close()
                        window.enterPartMode()
                    }
                }
            }
            Button {
                text: qsTr("Отмена")
                Layout.fillWidth: true
                Layout.minimumWidth: 180
                onClicked: sketchMirrorDialog.close()
            }
        }
    }

    RecoveryDialog { id: recoveryDialog; theme: theme }
    // Startup check for copies left by a crash (autosave-recovery.adoc).
    Component.onCompleted: Qt.callLater(function() {
        recovery.refresh()
        if (recovery.candidates.length) recoveryDialog.open()
    })
    color: theme.bg
    Material.theme: theme.dark ? Material.Dark : Material.Light
    Material.accent: theme.primary
    Material.primary: theme.surface
    Material.background: theme.bg
    Material.foreground: theme.ink
    font.pixelSize: 16

    Theme { id: theme }
    Help { id: help }
    HelpPopup { id: helpPopup; help: help; theme: theme }
    // Test hooks: help keys, hints and titles (ui-help.adoc).
    readonly property var helpKeys: help.keys
    readonly property var helpTitles: {
        const titles = {}
        for (const key of help.keys) titles[key] = help.title(key)
        return titles
    }
    function helpHint(key) { return help.hint(key) }

    // The current diagnosis in plain words for the DOF help.
    function dofState() {
        const n = sketch.dof
        const ways = n === 1 ? qsTr("одним способом") : qsTr("%1 способами").arg(n)
        switch (sketch.diagnosis) {
        case "unknown": return qsTr("Сейчас: диагностика недоступна для этой геометрии")
        case "conflicting": return qsTr("Сейчас: конфликт — правила противоречат друг другу")
        case "redundant":
            return n === 0 ? qsTr("Сейчас: полностью определён, но есть лишние правила")
                           : qsTr("Сейчас: есть лишние правила; чертёж можно сдвинуть ещё %1").arg(ways)
        }
        return n === 0 ? qsTr("Сейчас: полностью определён — двигать нечего")
                       : qsTr("Сейчас: чертёж можно сдвинуть ещё %1").arg(ways)
    }
    // Test hook and future settings: the active theme.
    property alias darkTheme: theme.dark

    readonly property var tools: PluginRegistry.tools("sketch")
    // U16: registry groups shown as two-column sections of the sketch rail.
    readonly property var geometryTools: tools.filter(function(tool) {
        return tool.plugin === "sketch-draw" || tool.plugin === "sketch-dimension"
    })
    readonly property var editTools: tools.filter(function(tool) {
        return tool.plugin === "sketch-edit"
    })
    readonly property var featureTools: tools.filter(function(tool) {
        return tool.plugin === "sketch-features"
    })

    readonly property var actionLabels: ({
        coincident: qsTr("Совпадение"), on_curve: qsTr("На кривой"),
        horizontal: qsTr("Горизонтально"),
        vertical: qsTr("Вертикально"), parallel: qsTr("Параллельно"),
        perpendicular: qsTr("Перпендикулярно"), tangent: qsTr("Касание"),
        equal: qsTr("Равенство"), fix: qsTr("Фиксация"), length: qsTr("Длина"),
        distance: qsTr("Расстояние"), angle: qsTr("Угол"), radius: qsTr("Радиус"),
        construction: qsTr("Вспомогательная")
    })
    readonly property var dimensionKeys: ["length", "distance", "angle", "radius"]

    function labelOf(key) { return actionLabels[key] || key }

    // kind: action tools keep their dialogs in the shell; the plugin registry
    // only declares the rail button (plugin-system.adoc).
    function runToolAction(id) {
        switch (id) {
        case "sketchText": sketchTextDialog.open(); break
        case "sketchFont":
            if (sketch.has_support_reference) sketchFontDialog.open()
            break
        case "sketchPattern": sketchPatternDialog.open(); break
        case "sketchCircularPattern": sketchCircularDialog.open(); break
        case "sketchMirror": sketchMirrorDialog.open(); break
        case "sketchFill":
            if (sketch.has_support_reference) sketchFillDialog.open()
            break
        case "sketchHoneycomb":
            if (sketch.has_support_reference) honeycombFillDialog.open()
            break
        }
    }

    // Visible text for a controller message key.
    function describe(key) {
        switch (key) {
        case "point_in_use": return qsTr("Точка используется другой геометрией")
        case "conflict": return qsTr("Конфликт ограничений — изменение отменено")
        case "invalid_value": return qsTr("Значение должно быть конечным числом в допустимых пределах")
        case "invalid_geometry": return qsTr("Геометрия вырождена — ограничение не определено")
        case "numerical_failure": return qsTr("Решатель не сошёлся — изменение отменено; попробуйте меньшее изменение значения")
        case "degenerate": return qsTr("Ограничение схлопывает геометрию — изменение отменено")
        case "invalid_action": return qsTr("Ограничение не подходит к выбранным объектам")
        case "invalid_dimension": return qsTr("Размер не подходит к выбранным объектам")
        case "invalid_expression": return qsTr("Формула недопустима: проверьте имена параметров и синтаксис")
        case "expression_needs_part": return qsTr("Формулы размеров доступны в режиме «Деталь» с параметрами")
        case "merge_nothing": return qsTr("Нет вершин ближе заданного допуска")
        case "merge_collapsed": return qsTr("Есть короткое ребро. Для его удаления включите «Схлопывать короткие рёбра» или уменьшите допуск.")
        case "fillet_pick_line": return qsTr("Выберите другой отрезок")
        case "fillet_not_corner": return qsTr("Нужен общий угол двух отрезков")
        case "fillet_too_long": return qsTr("Радиус слишком большой для этого угла")
        case "fillet_collinear": return qsTr("Отрезки на одной прямой")
        case "fillet_equal_length": return qsTr("Отрезок связан равенством длин")
        case "fillet_failed": return qsTr("Не удалось построить скругление — изменение отменено")
        case "chamfer_pick_line": return qsTr("Выберите другой отрезок")
        case "chamfer_not_corner": return qsTr("Нужен угол двух отрезков")
        case "chamfer_too_long": return qsTr("Фаска длиннее отрезка")
        case "chamfer_collinear": return qsTr("Отрезки на одной прямой")
        case "chamfer_equal_length": return qsTr("Отрезок связан равенством длин")
        case "chamfer_failed": return qsTr("Не удалось построить фаску — изменение отменено")
        }
        return ""
    }

    function diagnosisText() {
        switch (sketch.diagnosis) {
        case "conflicting": return qsTr("Конфликт")
        case "unknown": return qsTr("Диагностика недоступна")
        case "redundant": return qsTr("Избыточно · DOF %1").arg(sketch.dof)
        }
        return sketch.dof === 0 ? qsTr("DOF 0 · Полностью определён")
                                : qsTr("Свободно: DOF %1").arg(sketch.dof)
    }

    function profileText() {
        if (sketch.profile_ready) {
            if (sketch.hole_count > 0)
                return qsTr("Контуров: %1 · Отв.: %2").arg(sketch.profile_count).arg(sketch.hole_count)
            return sketch.profile_count === 1 ? qsTr("Контур замкнут")
                                              : qsTr("Контуров: %1").arg(sketch.profile_count)
        }
        if (sketch.open_endpoint_count > 0)
            return qsTr("Открытых концов: %1").arg(sketch.open_endpoint_count)
        return qsTr("Пересечений: %1").arg(sketch.invalid_intersection_count)
    }

    function applyAction(key) {
        const id = sketch.apply(key)
        if (id !== 0 && dimensionKeys.indexOf(key) >= 0) editor.edit(id)
    }

    function inputText() {
        if (window.cornerTool)
            return (window.cornerStep === "distance" || window.cornerStep === "radius") ? qsTr("Тяните маркер · Размер — точный ввод · «Готово» — применить")
                                                     : qsTr("Выберите два отрезка с общей вершиной")
        if (sketch.inserting_spline_point)
            return qsTr("Коснитесь сплайна, чтобы вставить вершину")
        if (sketch.in_progress) {
            if (sketch.tool === "polyline" || sketch.tool === "spline")
                return qsTr("Касание — вершина; первая точка замыкает, «Готово» — завершить")
            return qsTr("Укажите следующую точку · Esc — отмена")
        }
        return sketch.finger_draws ? qsTr("Палец рисует") : qsTr("Палец двигает вид")
    }

    // Rail button: icon over a short label, active tool highlighted.
    component RailButton: ToolButton {
        id: railButton
        property string iconName
        Layout.fillWidth: true
        Layout.preferredWidth: 60
        Layout.preferredHeight: 50
        display: AbstractButton.TextUnderIcon
        icon.source: "qrc:/icons/" + iconName + ".svg"
        icon.width: 24
        icon.height: 24
        icon.color: checked ? theme.primary : theme.muted
        font.pixelSize: 11
        font.weight: checked ? Font.Medium : Font.Normal
        spacing: 2
        padding: 2
        checkable: true
        Material.foreground: checked ? theme.primary : theme.muted
        background: Rectangle {
            radius: 16
            color: railButton.checked || railButton.down ? theme.primaryContainer
                                                         : "transparent"
        }
    }

    // Round 48 dp icon button of the app bar and the zoom control.
    component IconButton: ToolButton {
        property string iconName
        icon.source: "qrc:/icons/" + iconName + ".svg"
        icon.color: theme.ink
        implicitWidth: 48
        implicitHeight: 48
    }

    // Pill chip of the context bar.
    component Chip: Button {
        id: chip
        property color tint: theme.ink
        flat: true
        implicitHeight: 52
        leftPadding: 14
        rightPadding: 14
        topInset: 0
        bottomInset: 0
        font.pixelSize: 14
        font.capitalization: Font.MixedCase
        icon.color: tint
        Material.foreground: tint
        background: Rectangle {
            radius: 26
            color: chip.down ? theme.primaryContainer : "transparent"
        }
    }

    component Separator: Rectangle {
        Layout.preferredWidth: 1
        Layout.fillHeight: true
        Layout.topMargin: 8
        Layout.bottomMargin: 8
        color: theme.line
    }

    // Segment of the mode switch.
    component ModeButton: AbstractButton {
        id: modeButton
        property string caption
        property string hint: ""
        // Disabled buttons get no hover, so the hint uses a HoverHandler;
        // enabled buttons hover on their own.
        HoverHandler { id: modeHover }
        ToolTip.visible: (modeHover.hovered && !enabled) || (enabled && hovered)
        ToolTip.delay: 600
        ToolTip.text: hint.length > 0 ? hint : help.hint("modes")
        implicitHeight: 42
        leftPadding: 16
        rightPadding: 16
        checkable: true
        opacity: enabled ? 1 : 0.5
        contentItem: Row {
            spacing: 4
            Label {
                text: modeButton.text
                font.pixelSize: 14
                font.weight: modeButton.checked ? Font.Medium : Font.Normal
                color: modeButton.checked ? theme.primary : theme.muted
                anchors.verticalCenter: parent.verticalCenter
            }
            Label {
                visible: modeButton.caption !== ""
                text: modeButton.caption
                font.pixelSize: 11
                color: theme.muted
                anchors.verticalCenter: parent.verticalCenter
            }
        }
        background: Rectangle {
            objectName: modeButton.objectName + "_background"
            radius: 21
            color: modeButton.checked ? theme.primaryContainer : "transparent"
        }
    }

    header: Rectangle {
        objectName: "appBar"
        height: 56
        color: theme.surface
        Rectangle {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: 1
            color: theme.line
        }
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 16
            anchors.rightMargin: 8
            spacing: 6
            ColumnLayout {
                spacing: 0
                Label {
                    objectName: "projectName"
                    text: project.display_name
                    elide: Text.ElideMiddle
                    Layout.maximumWidth: window.compactHeader ? 120 : 220
                    font.pixelSize: 16
                    font.weight: Font.Medium
                    color: theme.ink
                }
                Label {
                    objectName: "projectState"
                    Layout.maximumWidth: window.compactHeader ? 120 : 220
                    elide: Text.ElideRight
                    text: (project.dirty ? qsTr("Не сохранено · объектов: %1") : qsTr("Сохранено · объектов: %1")).arg(sketch.entity_count)
                    font.pixelSize: 12
                    color: theme.muted
                }
            }
            Rectangle {
                visible: !window.compactHeader
                Layout.leftMargin: 8
                implicitWidth: modes.implicitWidth + 6
                implicitHeight: 48
                radius: 24
                color: theme.surface2
                Row {
                    id: modes
                    anchors.centerIn: parent
                    spacing: 2
                    Repeater {
                        model: PluginRegistry.workspaces
                        delegate: ModeButton {
                            required property var modelData
                            objectName: "mode_" + modelData.id
                            text: modelData.title
                            caption: window.workspaceCaption(modelData)
                            enabled: window.workspaceAvailable(modelData)
                            checked: PluginRegistry.active_workspace === modelData.id
                            hint: window.workspaceAvailable(modelData)
                                  ? (String(modelData.description || "").length > 0
                                     ? modelData.description : qsTr("Режим"))
                                  : help.hint("modes")
                            onClicked: window.activateWorkspace(modelData.id)
                        }
                    }
                }
            }
            Item { Layout.fillWidth: true }
            IconButton {
                objectName: "openAi"
                iconName: "chat"
                visible: typeof ai !== "undefined"
                Accessible.name: qsTr("AI-чат")
                onClicked: window.aiChatOpen = !window.aiChatOpen
                ToolTip.visible: hovered
                ToolTip.delay: 600
                ToolTip.text: qsTr("AI-чат")
            }
            IconButton {
                objectName: "openSettings"
                iconName: "settings"
                visible: typeof aiSettings !== "undefined"
                onClicked: settingsLoader.item.open()
                ToolTip.visible: hovered
                ToolTip.delay: 600
                ToolTip.text: qsTr("Настройки AI")
            }
            IconButton {
                objectName: "openScript"
                iconName: "script"
                visible: typeof script !== "undefined"
                onClicked: scriptLoader.item.open()
                ToolTip.visible: hovered
                ToolTip.delay: 600
                ToolTip.text: qsTr("Скрипт OpenSCAD-подмножества")
            }
            AbstractButton {
                id: profilePill
                objectName: "profileStatus"
                visible: sketch.profile_count > 0 || sketch.open_endpoint_count > 0
                         || sketch.invalid_intersection_count > 0
                readonly property bool ok: sketch.profile_ready
                readonly property color tint: ok ? theme.ok : theme.err
                text: window.profileText()
                implicitHeight: 40
                leftPadding: 10
                rightPadding: 14
                onClicked: window.sketchMode && sketch.open_endpoint_count > 0 ? editor.openMergeTolerance()
                                                          : helpPopup.show("profiles")
                ToolTip.visible: hovered
                ToolTip.delay: 600
                ToolTip.text: sketch.open_endpoint_count > 0 ? help.hint("merge_vertices")
                                                             : help.hint("profiles")
                contentItem: Row {
                    spacing: 6
                    Label {
                        text: profilePill.ok ? "⬢" : "◌"
                        color: profilePill.tint
                        font.pixelSize: 15
                        font.weight: Font.Bold
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    Label {
                        text: profilePill.text
                        color: profilePill.tint
                        font.pixelSize: 13
                        font.weight: Font.Medium
                        anchors.verticalCenter: parent.verticalCenter
                    }
                }
                background: Rectangle {
                    objectName: "profileStatus_background"
                    radius: 20
                    color: profilePill.ok ? theme.okContainer : theme.errContainer
                }
            }
            AbstractButton {
                id: dof
                objectName: "dofStatus"
                visible: !window.assemblyMode
                readonly property string state: sketch.diagnosis === "conflicting"
                                                || sketch.diagnosis === "unknown" ? "err"
                                              : sketch.diagnosis === "redundant" ? "warn"
                                              : sketch.dof === 0 ? "ok" : "free"
                readonly property color tint: state === "err" ? theme.err
                                            : state === "warn" ? theme.warn
                                            : state === "ok" ? theme.ok : theme.primary
                text: window.compactHeader
                      ? (sketch.diagnosis === "conflicting" ? qsTr("Конфликт")
                         : sketch.dof < 0 ? "DOF ?" : qsTr("DOF %1").arg(sketch.dof))
                      : window.diagnosisText()
                implicitHeight: 40
                leftPadding: 10
                rightPadding: 14
                onClicked: sketch.highlight_dependent()
                ToolTip.visible: hovered
                ToolTip.delay: 600
                ToolTip.text: window.diagnosisText() + "\n" + qsTr("Показать избыточные и конфликтующие ограничения")
                contentItem: Row {
                    spacing: 8
                    Label {
                        text: dof.state === "ok" ? "✓" : dof.state === "free" ? "↔" : "!"
                        color: dof.tint
                        font.pixelSize: 16
                        font.weight: Font.Bold
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    Label {
                        text: dof.text
                        color: dof.tint
                        font.pixelSize: 14
                        font.weight: Font.Medium
                        anchors.verticalCenter: parent.verticalCenter
                    }
                }
                background: Rectangle {
                    objectName: "dofStatus_background"
                    radius: 20
                    color: dof.state === "err" ? theme.errContainer
                         : dof.state === "warn" ? theme.surface2
                         : dof.state === "ok" ? theme.okContainer : theme.primaryContainer
                }
            }
            IconButton {
                objectName: "help_dof"
                visible: !window.assemblyMode
                iconName: "help"
                icon.color: theme.muted
                onClicked: helpPopup.show("dof", window.dofState())
                ToolTip.visible: hovered
                ToolTip.delay: 600
                ToolTip.text: help.hint("dof")
            }
            IconButton {
                objectName: "undoButton"
                iconName: "undo"
                enabled: sketch.can_undo
                onClicked: window.undoDocument()
                ToolTip.visible: hovered
                ToolTip.delay: 600
                ToolTip.text: qsTr("Отменить")
            }
            IconButton {
                objectName: "redoButton"
                iconName: "redo"
                enabled: sketch.can_redo
                onClicked: window.redoDocument()
                ToolTip.visible: hovered
                ToolTip.delay: 600
                ToolTip.text: qsTr("Повторить")
            }
            IconButton {
                id: moreButton
                objectName: "moreButton"
                iconName: "more"
                onClicked: moreMenu.open()
                Menu {
                    id: moreMenu
                    objectName: "moreMenu"
                    y: moreButton.height
                    background: Rectangle {
                        implicitWidth: 240
                        radius: 12
                        color: theme.surface
                        border.color: theme.line
                    }
                    MenuItem {
                        visible: window.partAvailable
                        text: window.drawingMode
                              ? qsTr("Редактировать деталь")
                              : window.partMode ? qsTr("Редактировать эскиз")
                                                : qsTr("Обзор детали")
                        onTriggered: window.partMode ? window.leavePartMode() : window.enterPartMode()
                    }
                    MenuItem {
                        objectName: "fileNew"
                        text: qsTr("Создать")
                        enabled: !project.busy
                        onTriggered: project.request_new()
                    }
                    MenuItem {
                        objectName: "fileOpen"
                        text: qsTr("Открыть…")
                        enabled: !project.busy
                        onTriggered: project.request_open()
                    }
                    MenuItem {
                        objectName: "fileSave"
                        text: qsTr("Сохранить")
                        enabled: !project.busy
                        onTriggered: project.request_save()
                    }
                    MenuItem {
                        objectName: "fileSaveAs"
                        text: qsTr("Сохранить как…")
                        enabled: !project.busy
                        onTriggered: project.request_save_as()
                    }
                    MenuItem {
                        objectName: "fileRecovery"
                        text: qsTr("Восстановление…")
                        enabled: !project.busy
                        onTriggered: recoveryDialog.show()
                    }
                    MenuSeparator {}
                    MenuItem {
                        objectName: "referenceImageAction"
                        text: qsTr("Подложка…")
                        enabled: window.sketchMode && !project.busy
                        onTriggered: referenceImageDialog.open()
                    }
                    MenuItem {
                        objectName: "mergeVerticesAction"
                        text: qsTr("Объединить вершины…")
                        enabled: window.sketchMode && !project.busy
                        onTriggered: editor.openMergeTolerance()
                    }
                    MenuSeparator {}
                    MenuItem {
                        objectName: "darkThemeToggle"
                        text: qsTr("Тёмная тема")
                        checkable: true
                        checked: theme.dark
                        onTriggered: theme.dark = !theme.dark
                    }
                    MenuItem {
                        objectName: "autoDimensionsToggle"
                        text: qsTr("Авторазмеры")
                        checkable: true
                        checked: sketch.auto_dimensions
                        onTriggered: sketch.auto_dimensions = !sketch.auto_dimensions
                    }
                    MenuItem {
                        objectName: "autoConstraintsToggle"
                        text: qsTr("Автоограничения")
                        checkable: true
                        checked: sketch.auto_constraints
                        onTriggered: sketch.auto_constraints = !sketch.auto_constraints
                    }
                    MenuItem {
                        objectName: "constraintGlyphsToggle"
                        text: qsTr("Значки ограничений")
                        checkable: true
                        checked: sketch.constraint_glyphs_enabled
                        onTriggered: sketch.constraint_glyphs_enabled =
                                         !sketch.constraint_glyphs_enabled
                    }
                    MenuItem {
                        objectName: "gridOnCurvesToggle"
                        text: qsTr("Сетка на линиях")
                        checkable: true
                        checked: sketch.grid_on_curves
                        onTriggered: sketch.grid_on_curves = !sketch.grid_on_curves
                        ToolTip.visible: hovered
                        ToolTip.delay: 600
                        ToolTip.text: qsTr("Точка на линии прыгает туда, где линия пересекает сетку")
                    }
                    MenuItem {
                        objectName: "fingerMenuToggle"
                        text: qsTr("Палец рисует")
                        checkable: true
                        checked: sketch.finger_draws
                        onTriggered: sketch.finger_draws = !sketch.finger_draws
                    }
                }
            }
        }
    }

    SketchViewport {
        id: viewport
        anchors.fill: parent
        visible: window.sketchMode ||
                 (window.partMode && window.partAvailable &&
                  !part.has_extrusion && !part.previewing)
        enabled: window.sketchMode
        controller: sketch
        theme: theme
        onDimensionClicked: (id) => editor.edit(id)
        onPreviewDimensionClicked: if (sketch.input_field !== "") editor.input(sketch.input_field)
    }

    // The active Sketch can be a house floor plan; this is the visible badge
    // promised by house-plan.adoc when editing it in the Sketch workspace.
    Rectangle {
        objectName: "sketchPlanBadge"
        visible: window.sketchMode && typeof house !== "undefined" && house.plan_mode
        anchors.left: parent.left
        anchors.leftMargin: 96
        anchors.top: parent.top
        anchors.topMargin: 12
        radius: 10
        color: theme.primaryContainer
        border.color: theme.primary
        implicitWidth: planBadgeText.implicitWidth + 24
        implicitHeight: 32
        Label {
            id: planBadgeText
            objectName: "sketchPlanBadgeText"
            anchors.centerIn: parent
            text: typeof house !== "undefined" && house.plan_mode
                  ? qsTr("План: %1").arg(house.active_plan_name) : ""
            color: theme.primary
            font.pixelSize: 12
            font.weight: Font.Medium
        }
    }

    // Part mode swaps the sketch canvas for the OCCT body (part-workflow.adoc).
    // Loaded only in OCCT builds; the pane registers itself with `part`.
    Loader {
        id: partPane
        objectName: "partPane"
        anchors.fill: parent
        active: window.partMode && window.partAvailable && !window.drawingMode &&
                !window.assemblyMode
        source: "PartPane.qml"
        // One theme for the whole shell; the pane must not pick the system
        // scheme on its own (it diverged from the user's in-app choice).
        onLoaded: {
            item.theme = theme
            item.scriptRequested.connect(function() {
                if (scriptLoader.item) scriptLoader.item.open()
            })
        }
    }

    // Assembly workspace: places bodies and imported STL components. The
    // same controller owns the 3D view; only one 3D pane is loaded at a time.
    Loader {
        id: assemblyPane
        objectName: "assemblyPane"
        anchors.fill: parent
        active: window.assemblyMode && window.partAvailable
        source: "AssemblyPane.qml"
        onLoaded: item.theme = theme
    }

    // Read-only drawing mode: an automatic dimensioned sheet of the current
    // part. It is loaded only when the OCCT backend is present.
    Loader {
        id: drawingPane
        objectName: "drawingPane"
        anchors.fill: parent
        active: window.drawingMode && window.partAvailable
        source: "DrawingPane.qml"
        onLoaded: item.theme = theme
    }

    // Plugin workspace with its own QML page (house-facade.adoc). The page is
    // discovered from the registry, so adding a workspace needs no mode list.
    Loader {
        id: pluginPane
        objectName: "pluginPane"
        anchors.fill: parent
        active: window.genericWorkspaceMode
        source: window.genericWorkspaceMode && window.activeWorkspaceInfo
                ? window.activeWorkspaceInfo.page : ""
        onLoaded: if (item) item.theme = theme
    }

    Button {
        objectName: "finishSketch"
        visible: window.partAvailable && window.sketchMode
        anchors.top: parent.top
        anchors.right: parent.right
        anchors.margins: 12
        anchors.rightMargin: inspector.open ? inspector.width + 24 : 12
        text: window.partAvailable && part.active_sketch !== "1"
                  ? qsTr("Завершить эскиз на плоскости") : qsTr("Завершить эскиз")
        onClicked: window.enterPartMode()
    }

    Label {
        objectName: sketch.tool === "fillet" ? "filletPrompt" : "chamferPrompt"
        visible: window.sketchMode && window.cornerTool
        anchors.left: parent.left
        anchors.leftMargin: 96
        anchors.top: parent.top
        anchors.topMargin: 12
        text: window.cornerStep === "first" ? qsTr("Выберите первый отрезок")
            : window.cornerStep === "second" ? qsTr("Выберите второй отрезок")
            : sketch.tool === "fillet" ? qsTr("Задайте радиус и подтвердите")
            : qsTr("Задайте отступ и подтвердите")
        padding: 10
        color: theme.ink
        font.pixelSize: 14
        background: Rectangle {
            radius: 12
            color: theme.surface
            border.color: theme.line
        }
    }

    Button {
        objectName: sketch.tool === "fillet" ? "filletRadius" : "chamferDistance"
        visible: window.sketchMode && (window.cornerStep === "distance" || window.cornerStep === "radius")
        anchors.left: parent.left
        anchors.leftMargin: 96
        anchors.top: parent.top
        anchors.topMargin: 60
        text: (sketch.tool === "fillet" ? qsTr("Радиус: %1 мм ✎") : qsTr("Отступ фаски: %1 мм ✎"))
                  .arg(Number(sketch.input_value.toFixed(3)))
        implicitHeight: 40
        leftPadding: 14
        rightPadding: 14
        onClicked: editor.input(sketch.input_field)
        ToolTip.visible: hovered
        ToolTip.text: help.hint(sketch.tool)
        contentItem: Label {
            text: parent.text
            color: theme.primary
            font.pixelSize: 14
            font.weight: Font.Medium
            verticalAlignment: Text.AlignVCenter
        }
        // A filled chip, not a bare caption over the grid.
        background: Rectangle {
            objectName: "chamferDistance_background"
            radius: 20
            color: theme.surface
            border.color: theme.line
        }
    }

    // Floating two-column tool palette (U16). Every sketch tool, action and
    // toggle is visible at 1280x800; a shorter window scrolls the palette.
    Rectangle {
        id: rail
        objectName: "toolRail"
        visible: window.sketchMode
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.margins: 8
        width: 136
        radius: 20
        color: theme.surface
        border.color: theme.dark ? "transparent" : theme.line
        // Wheel events the palette does not take stop here instead of zooming
        // the sketch below.
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.NoButton
            onWheel: (wheel) => wheel.accepted = true
        }
        ColumnLayout {
            anchors.fill: parent
            anchors.topMargin: 6
            anchors.bottomMargin: 6
            spacing: 2
            Flickable {
                id: railFlick
                objectName: "toolRailFlick"
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredHeight: toolColumn.implicitHeight
                contentHeight: toolColumn.implicitHeight
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                // Always shown while some tools are out of view.
                ScrollIndicator.vertical: ScrollIndicator {
                    active: railFlick.contentHeight > railFlick.height
                }
                GridLayout {
                    id: toolColumn
                    objectName: "toolPalette"
                    width: railFlick.width
                    columns: 2
                    rowSpacing: 2
                    columnSpacing: 2

                    component GroupCaption: Label {
                        Layout.columnSpan: 2
                        Layout.fillWidth: true
                        Layout.leftMargin: 4
                        Layout.topMargin: 4
                        Layout.bottomMargin: 1
                        font.pixelSize: 11
                        font.weight: Font.Medium
                        font.capitalization: Font.AllUppercase
                        color: theme.muted
                        elide: Text.ElideRight
                        maximumLineCount: 1
                    }

                    GroupCaption {
                        objectName: "toolGroup_geometry"
                        text: qsTr("Геометрия")
                    }
                    Repeater {
                        model: window.geometryTools
                        delegate: RailButton {
                            required property var modelData
                            objectName: modelData.kind === "action"
                                        ? modelData.name : "tool_" + modelData.name
                            iconName: String(modelData.icon || modelData.name)
                            text: modelData.label
                            checkable: modelData.kind !== "action"
                            checked: modelData.kind !== "action"
                                     && sketch.tool === modelData.name
                            enabled: modelData.requires === "sketch_support"
                                     ? sketch.has_support_reference : true
                            ToolTip.visible: hovered
                                           && String(modelData.tooltip || "").length > 0
                            ToolTip.delay: 600
                            ToolTip.text: String(modelData.tooltip || "")
                            onClicked: {
                                if (modelData.kind === "action")
                                    window.runToolAction(modelData.name)
                                else
                                    sketch.tool = modelData.name
                            }
                        }
                    }

                    GroupCaption {
                        objectName: "toolGroup_edit"
                        text: qsTr("Правка")
                    }
                    Repeater {
                        model: window.editTools
                        delegate: RailButton {
                            required property var modelData
                            objectName: modelData.kind === "action"
                                        ? modelData.name : "tool_" + modelData.name
                            iconName: String(modelData.icon || modelData.name)
                            text: modelData.label
                            checkable: modelData.kind !== "action"
                            checked: modelData.kind !== "action"
                                     && sketch.tool === modelData.name
                            enabled: modelData.requires === "sketch_support"
                                     ? sketch.has_support_reference : true
                            ToolTip.visible: hovered
                                           && String(modelData.tooltip || "").length > 0
                            ToolTip.delay: 600
                            ToolTip.text: String(modelData.tooltip || "")
                            onClicked: {
                                if (modelData.kind === "action")
                                    window.runToolAction(modelData.name)
                                else
                                    sketch.tool = modelData.name
                            }
                        }
                    }

                    GroupCaption {
                        objectName: "toolGroup_features"
                        text: qsTr("Операции")
                    }
                    Repeater {
                        model: window.featureTools
                        delegate: RailButton {
                            required property var modelData
                            objectName: modelData.kind === "action"
                                        ? modelData.name : "tool_" + modelData.name
                            iconName: String(modelData.icon || modelData.name)
                            text: modelData.label
                            checkable: modelData.kind !== "action"
                            checked: modelData.kind !== "action"
                                     && sketch.tool === modelData.name
                            enabled: modelData.requires === "sketch_support"
                                     ? sketch.has_support_reference : true
                            ToolTip.visible: hovered
                                           && String(modelData.tooltip || "").length > 0
                            ToolTip.delay: 600
                            ToolTip.text: String(modelData.tooltip || "")
                            onClicked: {
                                if (modelData.kind === "action")
                                    window.runToolAction(modelData.name)
                                else
                                    sketch.tool = modelData.name
                            }
                        }
                    }

                    GroupCaption {
                        objectName: "toolGroup_view"
                        text: qsTr("Вид")
                    }
                    RailButton {
                        objectName: "snapToggle"
                        iconName: "snap"
                        text: qsTr("Привязка")
                        ToolTip.visible: hovered
                        ToolTip.delay: 600
                        ToolTip.text: help.hint("snap")
                        checked: sketch.snap_enabled
                        onToggled: sketch.snap_enabled = checked
                    }
                    RailButton {
                        objectName: "fingerToggle"
                        iconName: "finger"
                        text: qsTr("Палец")
                        ToolTip.visible: hovered
                        ToolTip.delay: 600
                        ToolTip.text: help.hint("finger")
                        checked: sketch.finger_draws
                        onToggled: sketch.finger_draws = checked
                    }
                    RailButton {
                        objectName: "constraintsToggle"
                        iconName: "constraints"
                        text: qsTr("Связи")
                        checked: inspector.open
                        onToggled: inspector.open = checked
                        ToolTip.visible: hovered
                        ToolTip.delay: 600
                        ToolTip.text: qsTr("Список ограничений и свойства выбранного")
                    }
                    RailButton {
                        objectName: "help_glossary"
                        iconName: "help"
                        text: qsTr("Справка")
                        checkable: false
                        onClicked: helpPopup.showList(qsTr("Справка: термины"), help.keys)
                        ToolTip.visible: hovered
                        ToolTip.delay: 600
                        ToolTip.text: qsTr("Что означают термины и действия")
                    }
                }
            }
        }
    }

    // Non-modal autosave problem; editing continues (autosave-recovery.adoc).
    Rectangle {
        objectName: "autosaveWarning"
        visible: recovery.warning.length > 0
        anchors.top: parent.top
        anchors.topMargin: 12
        anchors.horizontalCenter: parent.horizontalCenter
        width: Math.min(warningText.implicitWidth + 32, parent.width - 160)
        height: warningText.implicitHeight + 16
        radius: 12
        color: theme.errContainer
        border.color: theme.err
        z: 5
        Label {
            id: warningText
            objectName: "autosaveWarningText"
            anchors.centerIn: parent
            width: Math.min(implicitWidth, parent.width - 32)
            wrapMode: Text.WordWrap
            color: theme.ink
            font.pixelSize: 14
            text: recovery.warning === "recovery_cleanup_failed"
                  ? qsTr("Проект сохранён, но копию восстановления удалить не удалось. Повторим через 30 секунд.")
                  : qsTr("Не удалось записать копию для восстановления. Повторим через 30 секунд; работу можно продолжать.")
        }
    }

    // Units, snap and input mode.
    Rectangle {
        id: bottomStatus
        objectName: "bottomStatus"
        readonly property string text: [qsTr("мм"),
            sketch.snap_enabled ? qsTr("Привязки: сетка %1 мм").arg(Number(sketch.grid_step.toFixed(3)))
                                : qsTr("Привязки выкл."),
            window.inputText()].join(" · ")
        anchors.left: rail.right
        anchors.leftMargin: 12
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 14
        visible: window.sketchMode && (!contextBar.visible || contextBar.x > x + width + 8)
        width: statusLabel.implicitWidth + 24
        height: 28
        radius: 14
        color: theme.surface
        border.color: theme.dark ? "transparent" : theme.line
        Label {
            id: statusLabel
            anchors.centerIn: parent
            text: bottomStatus.text
            font.pixelSize: 12
            color: theme.muted
        }
    }

    AiChatPanel {
        id: aiChatPanel
        open: window.aiChatOpen
        theme: theme
        onCloseRequested: window.aiChatOpen = false
    }

    Inspector {
        id: inspector
        visible: window.sketchMode
        controller: sketch
        theme: theme
        help: help
        helpPopup: helpPopup
        labelOf: window.labelOf
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.margins: 8
    }

    Loader {
        id: scriptLoader
        active: typeof script !== "undefined"
        sourceComponent: ScriptDialog {
            controller: script
            appTheme: theme
            appWindow: window
        }
    }
    Loader {
        id: settingsLoader
        active: typeof aiSettings !== "undefined"
        sourceComponent: SettingsDialog {
            controller: aiSettings
            appTheme: theme
            appWindow: window
        }
    }

    DimensionEditor {
        id: editor
        objectName: "dimensionEditorPopup"
        controller: sketch
        theme: theme
        helpPopup: helpPopup
        describe: window.describe
    }

    // Context bar: selection actions or the shape in progress.
    Rectangle {
        id: contextBar
        objectName: "contextBar"
        // Centred in the free space between the rail and the zoom control.
        readonly property real freeLeft: rail.x + rail.width + 12
        readonly property real freeRight: zoomControl.x - 12
        visible: window.sketchMode && (sketch.has_selection || sketch.in_progress)
        x: Math.max(freeLeft, (freeLeft + freeRight - width) / 2)
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 14
        width: Math.min(chips.implicitWidth + 12, freeRight - freeLeft)
        height: 64
        radius: 28
        color: theme.surface
        border.color: theme.dark ? "transparent" : theme.line
        clip: true
        RowLayout {
            id: chips
            anchors.verticalCenter: parent.verticalCenter
            anchors.left: parent.left
            anchors.leftMargin: 6
            spacing: 4
            Repeater {
                model: sketch.in_progress ? [] : sketch.applicable
                delegate: Chip {
                    required property string modelData
                    objectName: "action_" + modelData
                    text: window.labelOf(modelData)
                    onClicked: window.applyAction(modelData)
                    ToolTip.visible: hovered
                    ToolTip.delay: 600
                    ToolTip.text: help.hint(modelData)
                }
            }
            Chip {
                objectName: "help_actions"
                visible: !sketch.in_progress && sketch.applicable.length > 0
                icon.source: "qrc:/icons/help.svg"
                tint: theme.muted
                onClicked: helpPopup.showList(qsTr("Что делают эти действия"),
                                              sketch.applicable)
                ToolTip.visible: hovered
                ToolTip.delay: 600
                ToolTip.text: qsTr("Объяснить действия")
            }
            Separator { visible: sketch.applicable.length > 0 && !sketch.in_progress }
            Chip {
                objectName: "deleteSelection"
                visible: sketch.has_selection
                icon.source: "qrc:/icons/delete.svg"
                text: qsTr("Удалить")
                tint: theme.err
                onClicked: sketch.delete_selection()
            }
            Chip {
                objectName: "insertSplinePoint"
                visible: sketch.spline_selected || sketch.inserting_spline_point
                enabled: !sketch.inserting_spline_point
                icon.source: "qrc:/icons/spline.svg"
                text: sketch.inserting_spline_point ? qsTr("Коснитесь сплайна")
                                                    : qsTr("Добавить точку")
                tint: theme.primary
                onClicked: sketch.begin_insert_spline_point()
            }
            Chip {
                objectName: "finishShape"
                visible: sketch.in_progress && (sketch.tool === "polyline"
                                               || sketch.tool === "spline"
                                               || window.cornerStep === "distance" || window.cornerStep === "radius")
                enabled: sketch.can_finish
                icon.source: "qrc:/icons/check.svg"
                text: qsTr("Готово")
                tint: theme.primary
                onClicked: sketch.finish()
            }
            Chip {
                objectName: "closeContext"
                icon.source: "qrc:/icons/close.svg"
                text: sketch.in_progress ? qsTr("Отмена") : ""
                onClicked: sketch.in_progress ? sketch.cancel()
                                              : sketch.clear_selection()
            }
        }
    }

    // Zoom control; moves aside while the inspector is open.
    Rectangle {
        id: zoomControl
        objectName: "zoomControl"
        visible: window.sketchMode
        x: parent.width - width - 16 - (inspector.open ? inspector.width + 8 : 0)
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 14
        width: 48
        height: zoomColumn.implicitHeight
        radius: 24
        color: theme.surface
        border.color: theme.dark ? "transparent" : theme.line
        Behavior on x { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }
        Column {
            id: zoomColumn
            IconButton {
                objectName: "zoomIn"
                iconName: "zoom_in"
                onClicked: sketch.zoom_at(viewport.width / 2, viewport.height / 2, 1.25)
            }
            IconButton {
                objectName: "zoomOut"
                iconName: "zoom_out"
                onClicked: sketch.zoom_at(viewport.width / 2, viewport.height / 2, 0.8)
            }
            IconButton {
                objectName: "fitView"
                iconName: "fit"
                onClicked: sketch.fit()
            }
        }
    }

    // Rejected actions appear as a toast at the top.
    Rectangle {
        id: toast
        objectName: "toast"
        property string text: ""
        property string shownKey: ""
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.top
        anchors.topMargin: 12
        width: Math.min(toastLabel.implicitWidth + 40, 640)
        height: toastLabel.implicitHeight + 28
        radius: 14
        color: theme.err
        visible: false
        z: 10
        Label {
            id: toastLabel
            anchors.centerIn: parent
            width: Math.min(implicitWidth, 600)
            text: toast.text
            // White on the light error colour; dark text on the pale dark one.
            color: theme.dark ? theme.errContainer : "#ffffff"
            font.pixelSize: 14
            wrapMode: Text.WordWrap
        }
        Timer {
            id: toastTimer
            interval: 2600
            onTriggered: toast.visible = false
        }
        Connections {
            target: sketch
            function onChanged() {
                if (sketch.message === toast.shownKey) return
                toast.shownKey = sketch.message
                const text = window.describe(sketch.message)
                if (text === "") {
                    toast.visible = false
                    toastTimer.stop()
                    return
                }
                toast.text = text
                toast.visible = true
                toastTimer.restart()
            }
        }
    }

    // Typing a number while drawing opens the editor for that value (U08).
    Instantiator {
        model: ["0", "1", "2", "3", "4", "5", "6", "7", "8", "9", ".", ","]
        delegate: Shortcut {
            required property string modelData
            enabled: window.sketchMode && sketch.input_field !== "" && !editor.opened && !helpPopup.opened
            sequence: modelData
            onActivated: editor.input(sketch.input_field, modelData === "," ? "." : modelData)
        }
    }

    Shortcut { sequences: [StandardKey.Undo]; onActivated: window.undoDocument() }
    Shortcut { sequences: [StandardKey.Redo]; onActivated: window.redoDocument() }
    // Esc in part mode cancels the preview and returns to the sketch.
    Shortcut {
        enabled: window.partMode
        sequences: ["Escape"]
        onActivated: if (part.previewing) part.cancel()
    }
    // Disabled while the dimension editor owns the keyboard.
    Shortcut {
        enabled: !editor.opened && !helpPopup.opened && window.sketchMode
        sequences: ["Escape"]
        onActivated: sketch.cancel() || sketch.clear_selection()
    }
    Shortcut {
        enabled: window.sketchMode && !editor.opened
        sequences: [StandardKey.Delete, "Backspace"]
        onActivated: {
            if (inspector.open && sketch.selected_constraint !== 0)
                sketch.remove_constraint(sketch.selected_constraint)
            else
                sketch.delete_selection()
        }
    }
    Shortcut {
        enabled: window.sketchMode && !editor.opened
        sequences: ["Return", "Enter"]
        onActivated: sketch.finish()
    }
}
