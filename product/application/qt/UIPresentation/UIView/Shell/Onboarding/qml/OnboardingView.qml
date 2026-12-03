import QtQuick
import QtQuick.Layouts
import UTComponent 1.0
import UIResourceLoader 1.0
import UIView 1.0

UTDialog {
    id: root
    objectName: "OnboardingWindow"

    property OnboardingController controller: OnboardingController {}

    title: qsTr("Sign in")
    visible: false
    flags: Qt.Window | Qt.WindowTitleHint | Qt.WindowCloseButtonHint
    modality: Qt.NonModal
    closeOnEscape: true
    width: 420
    minimumWidth: 360
    minimumHeight: Math.max(126, form.implicitHeight + 48)
    height: minimumHeight

    function selectPreferredProfile() {
        const index = profilePicker.find(root.controller.preferredProfileId)
        if (index >= 0)
            profilePicker.currentIndex = index
    }

    Connections {
        target: root.controller

        function onPreferredProfileIdChanged() {
            if (root.controller.preferredProfileId.length > 0)
                Qt.callLater(root.selectPreferredProfile)
        }

        function onLoginFormReset() {
            profilePicker.currentIndex = profilePicker.count > 0 ? 0 : -1
            rememberProfile.checked = false
        }

        function onShowRequested() { root.show() }
        function onHideRequested() { root.hide() }
    }

    UTText {
        anchors.centerIn: parent
        visible: !root.controller.loginRequired
        text: root.controller.autoLoginStarted ? qsTr("Signing in…") : qsTr("Checking sign-in status…")
    }

    ColumnLayout {
        id: form
        visible: root.controller.loginRequired
        anchors.fill: parent
        anchors.margins: 24
        spacing: 14

        UTText {
            id: profileLabel
            Layout.fillWidth: true
            text: profilePicker.count > 0 ? qsTr("Local profile") : qsTr("Create a local profile to continue.")
            wrapMode: Text.WordWrap
        }

        UTComboBox {
            id: profilePicker
            objectName: "localProfilePicker"
            Accessible.name: profileLabel.text
            Layout.fillWidth: true
            visible: count > 0
            model: root.controller.profileIds
        }

        UTCheckBox {
            id: rememberProfile
            objectName: "rememberLocalProfileCheckBox"
            text: qsTr("Remember this profile")
            checked: false
            enabled: profilePicker.currentIndex >= 0
        }

        UTText {
            Layout.fillWidth: true
            visible: root.controller.message.length > 0
            text: root.controller.message
            wrapMode: Text.WordWrap
            colorEnum: UIColorToken.Content_Secondary_Text
        }

        RowLayout {
            Layout.alignment: Qt.AlignRight
            spacing: 8

            UTButton {
                objectName: "createLocalProfileButton"
                text: qsTr("Create profile")
                appearance: UTButton.Secondary
                focus: !signIn.enabled
                onClicked: root.controller.createLocalProfile()
            }

            UTButton {
                id: signIn
                objectName: "localLoginButton"
                text: qsTr("Sign in")
                enabled: profilePicker.currentIndex >= 0
                focus: enabled
                onClicked: root.controller.login(profilePicker.currentText, rememberProfile.checked)
            }
        }
    }
}
