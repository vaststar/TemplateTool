import QtQuick
import QtQuick.Controls
import UIView 1.0
import UTComponent 1.0
import UIResourceLoader 1.0

Item {
    id: root
    required property CameraMonitorViewController controller

    Rectangle {
        anchors.fill: parent
        color: UTComponentUtil.getPlainUIColor(UIColorToken.Main_Window_Background, UIColorState.Normal)
    }

    Rectangle {
        id: header
        anchors {
            left: parent.left
            right: parent.right
            top: parent.top
        }
        height: 40
        color: "transparent"

        UTText {
            anchors {
                left: parent.left
                leftMargin: 12
                verticalCenter: parent.verticalCenter
            }
            text: qsTr("Cameras")
            fontEnum: UIFontToken.Section_Title
            colorEnum: UIColorToken.Sidebar_Item_Text
        }
    }

    UTTreeView {
        id: treeContainer
        anchors {
            left: parent.left
            right: parent.right
            top: header.bottom
            bottom: parent.bottom
        }
        model: controller.cameraTreeModel
        visible: controller.loadState === CameraMonitorViewController.Ready
        expandAll: true

        onItemInvoked: function(idx) {
            var nodeId = treeView.model.data(idx, Qt.UserRole + 1);
            if (nodeId) controller.selectNode(nodeId);
        }

        // Resolve the target node and preserve the input source when opening the menu.
        onContextRequested: function(idx, pos, fromKeyboard) {
            const id   = idx.valid ? (treeView.model.data(idx, Qt.UserRole + 1) || "") : "";
            const type = idx.valid ? treeView.model.data(idx, Qt.UserRole + 3) : -1;
            contextMenu.openFor(id, type, pos, fromKeyboard);
        }

        acceptedMimeTypes: ["text/x-camera-node-id"]
        dropValidate: function(_mt, data, idx) {
            const targetId = idx.valid ? (treeView.model.data(idx, Qt.UserRole + 1) || "") : "";
            const sourceId = controller.cameraNodeForDragData(data);
            return sourceId !== "" && controller.canDropOnNode(sourceId, targetId);
        }
        onDropAccepted: function(_mt, data, idx) {
            const targetId = idx.valid ? (treeView.model.data(idx, Qt.UserRole + 1) || "") : "";
            const sourceId = controller.cameraNodeForDragData(data);
            if (sourceId !== "") controller.moveCameraNode(sourceId, targetId);
        }

        delegate: UTTreeViewDelegate {
            text: (model.nodeType === 0 ? "📁 " : "🎥 ") + model.displayName
            highlighted: model.id === controller.currentCameraId
            dragMimeData: controller.directoryToken === "" ? null
                : ({ "text/x-camera-node-id": controller.directoryToken + "\n" + model.id })
            onClicked: controller.selectNode(model.id)
        }
    }

    Connections {
        target: root.controller
        function onDirectoryInvalidated() {
            contextMenu.close();
            contextMenu.targetId = "";
            contextMenu.targetType = -1;
            contextMenu.directoryToken = "";
        }
        function onNodeMoved(newParentId) {
            if (newParentId === "") return;
            const tv = treeContainer.treeView;
            if (!tv) return;
            const idx = tv.model.indexOfId(newParentId);
            const r = tv.rowAtIndex(idx);
            if (r >= 0) tv.expand(r);
        }
        // Once a freshly-added node exists in the model, expand its parent and select it.
        function onNodeAdded(newId, parentId) {
            const tv = treeContainer.treeView;
            if (!tv) return;
            if (parentId !== "") {
                const pidx = tv.model.indexOfId(parentId);
                const pr = tv.rowAtIndex(pidx);
                if (pr >= 0) tv.expand(pr);
            }
            controller.selectNode(newId);
        }
    }

    // ---- Context menu ----
    // The controller owns the menu model (built from real add/remove permissions) and
    // decides which dialog an action opens. The panel only forwards the user's choice.
    UTDynamicMenu {
        id: contextMenu
        parent: treeContainer

        property string targetId: ""
        property int    targetType: -1   // -1 = blank/root, 0 = Group, 1 = Camera
        property string directoryToken: ""

        function openFor(id, type, pos, fromKeyboard) {
            directoryToken = root.controller.directoryToken;
            if (!root.controller.isCurrentDirectoryToken(directoryToken)) return;
            targetId = id;
            targetType = type;
            model = root.controller.contextMenuModel(id, type);
            popupAt(pos.x, pos.y, fromKeyboard);
        }

        onItemTriggered: action => {
            if (root.controller.isCurrentDirectoryToken(directoryToken))
                root.controller.handleContextAction(action, targetId, targetType);
        }
    }

    // Status overlay while loading or after a load failure.
    Item {
        anchors {
            left: parent.left
            right: parent.right
            top: header.bottom
            bottom: parent.bottom
        }
        visible: controller.loadState !== CameraMonitorViewController.Ready

        UTBusyIndicator {
            anchors.centerIn: parent
            running: controller.loadState === CameraMonitorViewController.Loading
            visible: running
        }

        UTText {
            anchors.centerIn: parent
            visible: controller.loadState === CameraMonitorViewController.Error
            text: qsTr("Failed to load camera directory")
            fontEnum: UIFontToken.Body_Text
            colorEnum: UIColorToken.Sidebar_Item_Text
        }
    }
}
