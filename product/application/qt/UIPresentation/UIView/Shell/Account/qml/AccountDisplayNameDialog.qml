import QtQuick
import QtQuick.Layouts
import UTComponent 1.0

UTDialog {
    id: dialog
    objectName: "accountDisplayNameEditor"

    required property var controller
    property bool saveFailed: false
    readonly property bool saving: controller.displayNameUpdatePending

    title: qsTr("Edit display name")
    visible: false
    modality: Qt.WindowModal
    closeOnEscape: !saving
    width: 360
    minimumWidth: 360
    height: form.implicitHeight + 32

    function save() {
        if (!saving) {
            saveFailed = false
            controller.updateDisplayName(displayNameField.text)
        }
    }

    Component.onCompleted: {
        displayNameField.text = controller.accountDisplayName
        displayNameField.forceActiveFocus()
    }

    Connections {
        target: dialog.controller

        function onDisplayNameUpdateFinished(updated) {
            if (dialog.visible && !updated)
                dialog.saveFailed = true
        }
    }

    ColumnLayout {
        id: form
        anchors.fill: parent
        anchors.margins: 16
        spacing: 12

        UTTextField {
            id: displayNameField
            objectName: "accountDisplayNameField"
            Layout.fillWidth: true
            placeholderText: qsTr("Display name (optional)")
            Accessible.name: placeholderText
            readOnly: dialog.saving
            onAccepted: dialog.save()
        }

        UTText {
            objectName: "accountDisplayNameSaveError"
            Layout.fillWidth: true
            visible: dialog.saveFailed
            text: qsTr("Could not save the display name. Try again.")
            textFormat: Text.PlainText
            wrapMode: Text.WordWrap
        }

        RowLayout {
            Layout.alignment: Qt.AlignRight
            spacing: 8

            UTButton {
                objectName: "cancelAccountDisplayNameButton"
                text: qsTr("Cancel")
                appearance: UTButton.Secondary
                enabled: !dialog.saving
                onClicked: dialog.close()
            }

            UTButton {
                objectName: "saveAccountDisplayNameButton"
                text: qsTr("Save")
                enabled: !dialog.saving
                onClicked: dialog.save()
            }
        }
    }
}
