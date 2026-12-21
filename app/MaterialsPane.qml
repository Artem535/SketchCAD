import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Material library workspace (materials-plugin.adoc). The catalog and
// assignments come from MaterialsController; the house project owns the
// persisted map. The page intentionally edits slots, not geometry.
Rectangle {
    id: pane
    objectName: "materialsPane"
    property var theme: null
    readonly property bool dark: theme ? theme.dark : false
    readonly property color inkC: theme ? theme.ink : "#1c2b3a"
    readonly property color mutedC: theme ? theme.muted : "#5d7083"
    readonly property color surfaceC: theme ? theme.surface : "#ffffff"
    readonly property color lineC: theme ? theme.line : "#d6dfe8"
    readonly property color surface2C: theme ? theme.surface2 : "#eef2f6"

    readonly property var choices: {
        var rows = [{ id: "", title: "Без материала" }];
        for (var i = 0; i < materials.materials.length; ++i)
            rows.push(materials.materials[i]);
        return rows;
    }

    function materialIndex(slot) {
        if (!slot.material || slot.material.length === 0) return 0;
        for (var i = 1; i < choices.length; ++i)
            if (choices[i].id === slot.material) return i;
        return 0;
    }

    color: dark ? "#0e131a" : "#dfe7ee"
    Material.theme: dark ? Material.Dark : Material.Light

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 24
        spacing: 12

        Label {
            text: qsTr("Материалы")
            color: inkC
            font.pixelSize: 24
            font.bold: true
        }
        Label {
            objectName: "materialsHint"
            text: qsTr("PBR-библиотека материалов дома. Назначение попадает в проект и используется Blender-рендером; Filament-превью пока остаётся на палитре.")
            color: mutedC
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
        }
        Label {
            objectName: "materialsError"
            visible: materials.error.length > 0
            text: materials.error
            color: theme ? theme.err : "#b3261e"
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 20

            Rectangle {
                Layout.preferredWidth: Math.min(520, pane.width * 0.42)
                Layout.fillHeight: true
                radius: 16
                color: surfaceC
                border.color: lineC

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 16
                    spacing: 8
                    Label {
                        text: qsTr("Поверхности дома")
                        color: inkC
                        font.pixelSize: 16
                        font.bold: true
                    }
                    ScrollView {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true

                        ColumnLayout {
                            width: parent.availableWidth
                            spacing: 8
                            Repeater {
                                model: materials.surfaceSlots
                                delegate: Rectangle {
                                    required property var modelData
                                    objectName: "materialsSlot_" + modelData.id
                                    Layout.fillWidth: true
                                    implicitHeight: 64
                                    radius: 10
                                    color: surface2C

                                    RowLayout {
                                        anchors.fill: parent
                                        anchors.leftMargin: 12
                                        anchors.rightMargin: 12
                                        spacing: 10
                                        ColumnLayout {
                                            Layout.fillWidth: true
                                            spacing: 2
                                            Label {
                                                text: modelData.title
                                                color: inkC
                                                font.pixelSize: 14
                                            }
                                            Label {
                                                text: modelData.material_title.length > 0
                                                      ? modelData.material_title
                                                      : qsTr("Цвет / процедурная отделка")
                                                color: mutedC
                                                font.pixelSize: 11
                                            }
                                        }
                                        ComboBox {
                                            objectName: "materialsChoice_" + modelData.id
                                            Layout.preferredWidth: 200
                                            model: pane.choices
                                            textRole: "title"
                                            currentIndex: pane.materialIndex(modelData)
                                            onActivated: function(index) {
                                                var choice = pane.choices[index];
                                                if (!choice || !choice.id)
                                                    materials.clear(modelData.id);
                                                else
                                                    materials.assign(modelData.id, choice.id);
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                radius: 16
                color: surfaceC
                border.color: lineC

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 16
                    spacing: 8
                    Label {
                        text: qsTr("Каталог")
                        color: inkC
                        font.pixelSize: 16
                        font.bold: true
                    }
                    ScrollView {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true

                        Flow {
                            objectName: "materialsCatalog"
                            width: parent.availableWidth
                            spacing: 12
                            Repeater {
                                model: materials.materials
                                delegate: Rectangle {
                                    required property var modelData
                                    objectName: "materialsCard_" + modelData.id
                                    width: 180
                                    height: 238
                                    radius: 12
                                    color: surface2C
                                    border.color: lineC

                                    ColumnLayout {
                                        anchors.fill: parent
                                        anchors.margins: 8
                                        spacing: 4
                                        Image {
                                            Layout.fillWidth: true
                                            Layout.preferredHeight: 130
                                            visible: modelData.preview_url.length > 0
                                            source: modelData.preview_url
                                            fillMode: Image.PreserveAspectCrop
                                            clip: true
                                        }
                                        Rectangle {
                                            Layout.fillWidth: true
                                            Layout.preferredHeight: 130
                                            visible: modelData.preview_url.length === 0
                                            radius: 6
                                            color: modelData.base_color
                                        }
                                        Label {
                                            text: modelData.title
                                            color: inkC
                                            font.pixelSize: 13
                                            elide: Text.ElideRight
                                            Layout.fillWidth: true
                                        }
                                        Label {
                                            text: modelData.category + " · " + modelData.license
                                            color: mutedC
                                            font.pixelSize: 10
                                            elide: Text.ElideRight
                                            Layout.fillWidth: true
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
