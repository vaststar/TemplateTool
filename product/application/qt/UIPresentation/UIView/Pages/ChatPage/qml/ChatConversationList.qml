import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import UIView 1.0
import UTComponent 1.0
import UIResourceLoader 1.0

Rectangle {
    id: root
    required property ChatPageController controller
    signal inviteRequested()

    color: UTComponentUtil.getPlainUIColor(UIColorToken.Content_Section_Background, UIColorState.Normal)

    ColumnLayout {
        anchors.fill: parent
        anchors.topMargin: 12
        anchors.bottomMargin: 12
        spacing: 8

        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 12
            Layout.rightMargin: 12

            UTText {
                Layout.fillWidth: true
                text: qsTr("Chat")
                fontEnum: UIFontToken.Section_Title
                colorEnum: UIColorToken.Content_Heading
            }

            UTButton {
                appearance: UTButton.Secondary
                radius: 6
                text: qsTr("New group")
                enabled: root.controller.ready
                onClicked: root.controller.openGroupEditor("", "", root.Window.window)
            }
        }

        UTButton {
            Layout.leftMargin: 12
            Layout.rightMargin: 12
            appearance: UTButton.Ghost
            fontColorEnum: UIColorToken.Link_Text
            text: qsTr("Accept chat invitation")
            enabled: root.controller.ready
            onClicked: root.inviteRequested()
        }

        UTTreeView {
            id: conversationTree
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.leftMargin: 6
            Layout.rightMargin: 6
            model: root.controller.conversationTreeModel

            property var collapsedGroupIds: new Set()
            property var currentBeforeReset: null
            property bool restoringExpansion: false
            readonly property int idRole: Qt.UserRole + 1
            readonly property int nameRole: Qt.UserRole + 2
            readonly property int groupRole: Qt.UserRole + 3

            treeView.boundsBehavior: Flickable.StopAtBounds
            treeView.rowSpacing: 4
            treeView.columnWidthProvider: () => Math.max(1, treeView.width
                - (verticalScrollBar.visible ? verticalScrollBar.width + 4 : 0))
            treeView.ScrollBar.vertical: UTScrollBar {
                id: verticalScrollBar
                onVisibleChanged: Qt.callLater(conversationTree.treeView.forceLayout)
            }

            function activate(index) {
                if (!index.valid)
                    return
                if (model.data(index, groupRole))
                    treeView.toggleExpanded(treeView.rowAtIndex(index))
                else
                    root.controller.selectConversation(model.data(index, idRole))
            }

            function rememberExpansion(row, expanded) {
                if (restoringExpansion)
                    return
                const index = treeView.index(row, 0)
                if (!index.valid || !model.data(index, groupRole))
                    return
                const id = model.data(index, idRole)
                if (expanded)
                    collapsedGroupIds.delete(id)
                else
                    collapsedGroupIds.add(id)
            }

            function restoreExpansion() {
                if (!model)
                    return
                const previous = currentBeforeReset
                currentBeforeReset = null
                let currentGroup
                restoringExpansion = true
                for (let i = 0; i < model.rowCount(); ++i) {
                    const index = model.index(i, 0)
                    const row = treeView.rowAtIndex(index)
                    if (row < 0)
                        continue
                    const id = model.data(index, idRole)
                    if (previous && previous.isGroup && previous.id === id)
                        currentGroup = index
                    if (collapsedGroupIds.has(id))
                        treeView.collapse(row)
                    else
                        treeView.expand(row)
                }
                restoringExpansion = false
                if (previous && treeView.activeFocus) {
                    const index = previous.isGroup ? currentGroup : root.controller.conversationTreeIndex(previous.id)
                    if (index && index.valid && treeView.rowAtIndex(index) >= 0)
                        treeView.selectionModel.setCurrentIndex(index, ItemSelectionModel.NoUpdate)
                }
            }

            function reveal(conversationId) {
                const index = root.controller.conversationTreeIndex(conversationId)
                if (!index.valid)
                    return
                const parent = model.parent(index)
                if (parent.valid)
                    collapsedGroupIds.delete(model.data(parent, idRole))
                treeView.expandToIndex(index)
                treeView.positionViewAtIndex(index, TableView.Contain)
            }

            Component.onCompleted: Qt.callLater(restoreExpansion)
            treeView.onExpanded: row => rememberExpansion(row, true)
            treeView.onCollapsed: row => rememberExpansion(row, false)
            onItemInvoked: index => activate(index)
            onContextRequested: (index, pos, fromKeyboard) => {
                if (index.valid && model.data(index, groupRole))
                    groupMenu.openFor(model.data(index, idRole), model.data(index, nameRole), pos, fromKeyboard)
            }

            Connections {
                target: conversationTree.model
                function onModelAboutToBeReset() {
                    const index = conversationTree.treeView.selectionModel.currentIndex
                    if (conversationTree.treeView.activeFocus && index.valid) {
                        conversationTree.currentBeforeReset = {
                            id: conversationTree.model.data(index, conversationTree.idRole),
                            isGroup: conversationTree.model.data(index, conversationTree.groupRole)
                        }
                    }
                }
                function onModelReset() {
                    Qt.callLater(conversationTree.restoreExpansion)
                }
            }

            Connections {
                target: root.controller
                function onConversationRevealRequested(conversationId) {
                    Qt.callLater(conversationTree.reveal, conversationId)
                }
            }

            delegate: UTTreeViewDelegate {
                id: rowDelegate
                Accessible.name: model.displayName
                Accessible.expandable: model.isGroup && hasChildren
                Accessible.expanded: expanded
                backgroundColorEnum: UIColorToken.Content_Nav_Item_Background
                backgroundRadius: 7
                leftMargin: 6
                spacing: 4
                leftPadding: leftMargin + depth * indentation
                             + (model.isGroup && indicator ? indicator.width + spacing : 0)
                rightPadding: model.isGroup ? 4 : 12
                text: model.displayName
                highlighted: !model.isGroup && model.id === root.controller.conversation.id
                onClicked: conversationTree.activate(treeView.index(row, 0))

                contentItem: RowLayout {
                    spacing: 8

                    UTText {
                        visible: model.isGroup
                        Layout.fillWidth: true
                        text: model.displayName
                        textFormat: Text.PlainText
                        fontEnum: UIFontToken.Body_Text_Medium
                        colorEnum: UIColorToken.Content_Secondary_Text
                        elide: Text.ElideRight
                    }

                    UTButton {
                        id: groupOptionsButton
                        visible: model.isGroup && model.id.length > 0
                        appearance: UTButton.Ghost
                        focusPolicy: Qt.NoFocus
                        Accessible.name: qsTr("Group options")
                        text: "⋯"
                        onClicked: {
                            const pos = mapToItem(conversationTree, 0, height)
                            groupMenu.openFor(model.id, model.displayName, pos, false)
                        }
                    }

                    Rectangle {
                        visible: !model.isGroup
                        Layout.preferredWidth: 32
                        Layout.preferredHeight: 32
                        radius: 16
                        color: UTComponentUtil.getPlainUIColor(UIColorToken.Avatar_Person_Background, UIColorState.Normal)
                        UTText {
                            anchors.centerIn: parent
                            text: model.displayName.slice(0, 1).toUpperCase()
                            textFormat: Text.PlainText
                            colorEnum: UIColorToken.Avatar_Text
                        }
                    }

                    ColumnLayout {
                        visible: !model.isGroup
                        Layout.fillWidth: true
                        spacing: 2
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            UTText {
                                Layout.fillWidth: true
                                text: model.displayName
                                textFormat: Text.PlainText
                                fontEnum: UIFontToken.Body_Text_Medium
                                elide: Text.ElideRight
                            }
                            UTText {
                                text: model.time
                                visible: text.length > 0
                                fontEnum: UIFontToken.Caption_Text
                                colorEnum: UIColorToken.Content_Secondary_Text
                            }
                        }
                        UTText {
                            Layout.fillWidth: true
                            text: model.preview
                            textFormat: Text.PlainText
                            fontEnum: UIFontToken.Caption_Text
                            colorEnum: UIColorToken.Content_Secondary_Text
                            elide: Text.ElideRight
                        }
                    }
                }
            }
        }
    }

    UTDynamicMenu {
        id: groupMenu
        parent: conversationTree
        property string groupId
        property string groupName

        function openFor(id, name, pos, fromKeyboard) {
            if (!id)
                return
            groupId = id
            groupName = name
            popupAt(pos.x, pos.y, fromKeyboard)
        }

        model: [{text: qsTr("Rename group"), action: "rename"},
                {text: qsTr("Delete group"), action: "delete"}]
        onItemTriggered: action => {
            if (action === "rename") {
                root.controller.openGroupEditor(groupId, groupName, root.Window.window)
            } else if (action === "delete") {
                root.controller.openGroupDeleteDialog(groupId, groupName, root.Window.window)
            }
        }
    }
}
