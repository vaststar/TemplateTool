import QtQuick
import QtQuick.Layouts
import UTComponent 1.0
import UIResourceLoader 1.0
import UIView 1.0

UTDialog {
    id: root
    objectName: "OnboardingWindow"

    property OnboardingController controller: OnboardingController {}
    property bool creatingProfile: false

    title: qsTr("Sign in")
    visible: false
    flags: Qt.Window | Qt.WindowTitleHint | Qt.WindowCloseButtonHint
    modality: Qt.NonModal
    closeOnEscape: true
    width: 420
    minimumWidth: 360
    minimumHeight: Math.max(126, form.implicitHeight + 48)
    height: minimumHeight

    function closeProfileEditor() {
        creatingProfile = false
        profileDisplayName.clear()
    }

    function selectPreferredProfile() {
        const index = profilePicker.indexOfValue(root.controller.preferredProfileId)
        if (index >= 0)
            profilePicker.currentIndex = index
    }

    Connections {
        target: root.controller

        function onPreferredProfileIdChanged() {
            if (root.controller.preferredProfileId.length > 0) {
                root.closeProfileEditor()
                Qt.callLater(root.selectPreferredProfile)
            }
        }

        function onLoginFormReset() {
            root.closeProfileEditor()
            profilePicker.currentIndex = profilePicker.count > 0 ? 0 : -1
            rememberProfile.checked = false
        }

        function onShowRequested() { root.show() }
        function onHideRequested() { root.hide() }
    }

    ColumnLayout {
        id: signInProgress
        anchors.centerIn: parent
        visible: !root.controller.loginRequired
        spacing: 12

        UTBusyIndicator {
            objectName: "onboardingBusyIndicator"
            Layout.alignment: Qt.AlignHCenter
            running: root.visible && signInProgress.visible
        }

        UTText {
            objectName: "onboardingStatusText"
            Layout.alignment: Qt.AlignHCenter
            text: root.controller.signInStarted ? qsTr("Signing in…") : qsTr("Checking sign-in status…")
        }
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
            enabled: !root.creatingProfile
            model: root.controller.profiles
            textRole: "label"
            textFormat: Text.PlainText
            valueRole: "userId"
        }

        UTCheckBox {
            id: rememberProfile
            objectName: "rememberLocalProfileCheckBox"
            text: qsTr("Remember this profile")
            checked: false
            enabled: !root.creatingProfile && profilePicker.currentIndex >= 0
        }

        UTTextField {
            id: profileDisplayName
            objectName: "profileDisplayNameField"
            Accessible.name: placeholderText
            Layout.fillWidth: true
            visible: root.creatingProfile
            placeholderText: qsTr("Display name (optional)")
            onAccepted: root.controller.createLocalProfile(text)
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
                visible: !root.creatingProfile
                focus: visible && !signIn.enabled
                onClicked: {
                    root.controller.clearMessage()
                    root.creatingProfile = true
                    profileDisplayName.forceActiveFocus()
                }
            }

            UTButton {
                objectName: "cancelCreateProfileButton"
                text: qsTr("Cancel")
                appearance: UTButton.Secondary
                visible: root.creatingProfile
                onClicked: {
                    root.closeProfileEditor()
                    root.controller.clearMessage()
                }
            }

            UTButton {
                objectName: "confirmCreateProfileButton"
                text: qsTr("Create profile")
                visible: root.creatingProfile
                onClicked: root.controller.createLocalProfile(profileDisplayName.text)
            }

            UTButton {
                id: signIn
                objectName: "localLoginButton"
                text: qsTr("Sign in")
                visible: !root.creatingProfile
                enabled: profilePicker.currentIndex >= 0
                focus: visible && enabled
                onClicked: root.controller.login(profilePicker.currentValue, rememberProfile.checked)
            }
        }
    }
}
