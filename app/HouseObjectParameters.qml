import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: root
    objectName: "houseObjectParameters"
    property var theme: null
    property int selectedIndex: 0
    property bool showAdvanced: false
    property var objects: []
    property var parameters: []
    readonly property color inkC: theme ? theme.ink : "#1c2b3a"
    readonly property color mutedC: theme ? theme.muted : "#5d7083"
    readonly property color primaryC: theme ? theme.primary : "#1668c0"
    readonly property var visibleParameters: {
        const result = []
        for (let i = 0; i < parameters.length; ++i) {
            if (parameters[i].favorite || showAdvanced)
                result.push(parameters[i])
        }
        return result
    }

    function refresh() {
        objects = house.plan_objects()
        if (selectedIndex >= objects.length) selectedIndex = 0
        parameters = objects.length > 0
                     ? house.plan_object_parameters(selectedIndex) : []
    }

    Component.onCompleted: refresh()
    Connections {
        target: house
        function onChanged() { root.refresh() }
    }

    Label {
        Layout.fillWidth: true
        text: qsTr("Параметры объектов")
        font.pixelSize: 13
        font.weight: Font.Medium
        color: root.inkC
    }
    Label {
        Layout.fillWidth: true
        visible: root.objects.length === 0
        text: qsTr("На плане пока нет объектов")
        wrapMode: Text.WordWrap
        font.pixelSize: 11
        color: root.mutedC
    }
    ComboBox {
        objectName: "housePlanObjectSelector"
        Layout.fillWidth: true
        visible: root.objects.length > 0
        model: root.objects
        textRole: "type_id"
        currentIndex: root.selectedIndex
        onActivated: (index) => {
            root.selectedIndex = index
            root.refresh()
        }
    }
    CheckBox {
        objectName: "housePlanObjectAdvanced"
        visible: root.objects.length > 0
        text: qsTr("Показать advanced")
        checked: root.showAdvanced
        onToggled: root.showAdvanced = checked
    }
    Repeater {
        model: root.visibleParameters
        delegate: RowLayout {
            Layout.fillWidth: true
            spacing: 6
            Label {
                Layout.preferredWidth: 120
                text: modelData.label ? modelData.label : modelData.id
                wrapMode: Text.Wrap
                font.pixelSize: 11
                color: root.inkC
            }
            TextField {
                Layout.fillWidth: true
                text: modelData.override.length > 0
                      ? modelData.override
                      : String(modelData.value)
                readOnly: modelData.role === "derived"
                selectByMouse: true
                font.pixelSize: 11
                onEditingFinished: {
                    house.set_plan_object_override(root.selectedIndex,
                                                   modelData.id, text)
                }
            }
            Label {
                text: modelData.unit
                font.pixelSize: 10
                color: root.mutedC
            }
            ToolButton {
                visible: modelData.role !== "derived" &&
                         modelData.override.length > 0
                text: "×"
                onClicked: {
                    house.set_plan_object_override(root.selectedIndex,
                                                   modelData.id, "")
                }
            }
        }
    }
}
