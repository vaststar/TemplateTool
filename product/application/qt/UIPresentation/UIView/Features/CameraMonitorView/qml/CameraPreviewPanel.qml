import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import UIView 1.0
import UTComponent 1.0
import UIResourceLoader 1.0

// 2×2 camera preview wall. Each slot owns at most one MediaCameraView;
// assigning a new node id destroys-and-recreates it (one camera == one VM).
// A node is never bound in two slots simultaneously.
Item {
    id: root
    required property CameraMonitorViewController controller

    readonly property int slotCount: 4

    function _evictDuplicates(nodeId, exceptIndex) {
        if (!nodeId) return;
        for (var i = 0; i < slotCount; ++i) {
            if (i === exceptIndex) continue;
            var s = slotsRepeater.itemAt(i);
            if (s && s.currentNodeId === nodeId) {
                s.clearCamera();
            }
        }
    }

    Connections {
        target: root.controller
        function onDirectoryInvalidated() {
            for (let i = 0; i < root.slotCount; ++i) {
                const slot = slotsRepeater.itemAt(i);
                if (slot) slot.clearCamera();
            }
        }
    }

    Rectangle {
        anchors.fill: parent
        color: UTComponentUtil.getPlainUIColor(UIColorToken.Main_Window_Background, UIColorState.Normal)
    }

    GridLayout {
        anchors.fill: parent
        anchors.margins: 8
        columns: 2
        rows: 2
        rowSpacing: 8
        columnSpacing: 8

        Repeater {
            id: slotsRepeater
            model: root.slotCount

            delegate: Rectangle {
                id: slot
                required property int index
                readonly property int slotIndex: index

                property string currentNodeId: ""
                property string directoryToken: ""

                Layout.fillWidth: true
                Layout.fillHeight: true
                color: UTComponentUtil.getPlainUIColor(UIColorToken.Sidebar_Item_Background, UIColorState.Normal)
                border.width: dropArea.containsDrag ? 2 : 1
                border.color: dropArea.containsDrag
                    ? UTComponentUtil.getPlainUIColor(UIColorToken.Focus_Outline, UIColorState.Normal)
                    : UTComponentUtil.getPlainUIColor(UIColorToken.Content_Section_Border, UIColorState.Normal)
                radius: 4

                // Inline Component so the Loader resolves the cross-folder type.
                Component {
                    id: mediaCameraComponent
                    MediaCameraView {}
                }

                function clearCamera() {
                    const item = contentLoader.item;
                    if (item && item.controller) item.controller.closeCamera();
                    contentLoader.active = false;
                    slot.currentNodeId = "";
                    slot.directoryToken = "";
                }

                function assignCamera(nodeId, token) {
                    if (!nodeId || !root.controller.isCurrentDirectoryToken(token)) return false;
                    if (nodeId === slot.currentNodeId && token === slot.directoryToken) return true;
                    const src = root.controller.cameraSourceForNode(nodeId, token);
                    if (!src || !src.kind) return false;
                    root._evictDuplicates(nodeId, slot.slotIndex);
                    slot.clearCamera();
                    slot.currentNodeId = nodeId;
                    slot.directoryToken = token;
                    contentLoader.active = true;
                    return true;
                }

                Loader {
                    id: contentLoader
                    anchors.fill: parent
                    anchors.margins: 4
                    sourceComponent: mediaCameraComponent
                    active: false
                    asynchronous: false
                }

                // Empty-slot placeholder.
                Item {
                    anchors.fill: parent
                    visible: !contentLoader.active || contentLoader.status !== Loader.Ready

                    UTText {
                        anchors.centerIn: parent
                        text: qsTr("Slot %1 — empty").arg(slot.slotIndex + 1)
                        colorEnum: UIColorToken.Content_Secondary_Text
                        fontEnum: UIFontToken.Body_Text
                    }
                }

                DropArea {
                    id: dropArea
                    anchors.fill: parent
                    keys: ["text/x-camera-node-id"]
                    onDropped: function(drop) {
                        const data = drop.getDataAsString("text/x-camera-node-id");
                        const nodeId = root.controller.cameraNodeForDragData(data);
                        if (slot.assignCamera(nodeId, root.controller.directoryToken))
                            drop.acceptProposedAction();
                        else
                            drop.accepted = false;
                    }
                }

                // Double-click pops the camera into a standalone window.
                // MouseArea must accept presses (default) for doubleClick to fire.
                MouseArea {
                    anchors.fill: parent
                    acceptedButtons: Qt.LeftButton
                    onDoubleClicked: (mouse) => {
                        if (slot.currentNodeId !== "") {
                            root.controller.openCameraWindow(slot.currentNodeId, slot.directoryToken);
                        }
                    }
                }

                Connections {
                    target: contentLoader
                    function onLoaded() {
                        if (!contentLoader.item) return;
                        var mc = contentLoader.item.controller;
                        if (!mc) return;
                        const nodeId = slot.currentNodeId;
                        const token = slot.directoryToken;
                        if (!root.controller.isCurrentDirectoryToken(token)) return;
                        root.controller.setupController(mc);
                        const src = root.controller.cameraSourceForNode(nodeId, token);
                        if (!src || !src.kind) return;
                        if (src.kind === "local") {
                            mc.openLocalCamera(src.index);
                        } else if (src.kind === "network") {
                            mc.openNetworkCamera(src.url, src.transport,
                                                 src.openTimeoutMs, src.readTimeoutMs);
                        }
                    }
                }
            }
        }
    }
}
