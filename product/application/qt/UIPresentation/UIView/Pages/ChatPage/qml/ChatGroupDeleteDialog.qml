import QtQuick
import QtQuick.Layouts
import UIView 1.0
import UTComponent 1.0

UTDialog {
    id: dialog
    required property ChatPageController controller
    required property string groupId
    required property string groupName

    title: qsTr("Delete group")
    visible: false
    closeOnEscape: true
    width: 380
    minimumWidth: 320
    height: minimumHeight
    minimumHeight: contentColumn.implicitHeight + 32

    ColumnLayout {
        id: contentColumn
        anchors.fill: parent
        anchors.margins: 16
        spacing: 12

        UTText {
            Layout.fillWidth: true
            text: qsTr("Conversations in “%1” will move to Ungrouped.").arg(dialog.groupName)
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
        }

        RowLayout {
            Layout.alignment: Qt.AlignRight

            UTButton {
                appearance: UTButton.Secondary
                focus: true
                text: qsTr("Cancel")
                onClicked: dialog.close()
            }

            UTButton {
                appearance: UTButton.Destructive
                text: qsTr("Delete group")
                onClicked: {
                    dialog.controller.deleteGroup(dialog.groupId)
                    dialog.close()
                }
            }
        }
    }
}
