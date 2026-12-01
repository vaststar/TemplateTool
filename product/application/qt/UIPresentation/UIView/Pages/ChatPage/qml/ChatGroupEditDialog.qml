import QtQuick
import QtQuick.Layouts
import UIView 1.0
import UTComponent 1.0
import UIResourceLoader 1.0

UTDialog {
    id: dialog
    required property ChatPageController controller
    required property string groupId
    required property string initialName
    property bool attempted: false

    title: groupId.length ? qsTr("Rename group") : qsTr("New group")
    visible: false
    closeOnEscape: true
    width: 340
    minimumWidth: 300
    height: minimumHeight
    minimumHeight: contentColumn.implicitHeight + 32

    function save() {
        if (!nameField.text.trim().length)
            return
        attempted = true
        const saved = groupId.length ? controller.renameGroup(groupId, nameField.text)
                                     : controller.createGroup(nameField.text)
        if (saved)
            close()
    }

    ColumnLayout {
        id: contentColumn
        anchors.fill: parent
        anchors.margins: 16
        spacing: 12

        UTTextField {
            id: nameField
            Layout.fillWidth: true
            Accessible.name: placeholderText
            placeholderText: qsTr("Group name")
            maximumLength: 64
            focus: true
            text: dialog.initialName
            Component.onCompleted: selectAll()
            onTextEdited: dialog.attempted = false
            onAccepted: dialog.save()
        }

        UTText {
            Layout.fillWidth: true
            visible: dialog.attempted && dialog.controller.error.length > 0
            text: dialog.controller.error
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            colorEnum: UIColorToken.Status_Error_Text
        }

        RowLayout {
            Layout.alignment: Qt.AlignRight

            UTButton {
                appearance: UTButton.Secondary
                text: qsTr("Cancel")
                onClicked: dialog.close()
            }

            UTButton {
                text: dialog.groupId.length ? qsTr("Save") : qsTr("Create")
                enabled: nameField.text.trim().length > 0
                onClicked: dialog.save()
            }
        }
    }
}
