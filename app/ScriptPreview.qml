import QtQuick
import SketchCAD.Spike 1.0

// 3D preview of the script result inside ScriptDialog. Loaded lazily so 2D
// builds, where CadView is not registered, never instantiate it.
CadView {
    id: preview
    objectName: "scriptPreview"
    property var appTheme: null
    darkTheme: appTheme ? appTheme.dark : false
    gridStep: 10
    Component.onCompleted: script.attach_view(preview)
    Component.onDestruction: script.attach_view(null)
}
