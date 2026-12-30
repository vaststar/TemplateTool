import QtQuick
import QtQuick.Layouts
import UTComponent 1.0
import UIResourceLoader 1.0
import UIView 1.0

UTDialog {
    id: root
    objectName: "OnboardingWindow"

    property OnboardingController controller: OnboardingController {
        restoreAtStartup: root.restoreAtStartup
        fromGuest: root.fromGuest
    }
    enum Form { Menu, SignIn, Register }
    property bool restoreAtStartup: false
    property bool fromGuest: false
    property int form: fromGuest ? OnboardingView.SignIn : OnboardingView.Menu
    readonly property bool registering: form === OnboardingView.Register

    title: controller.restoring ? qsTr("Restoring session") : registering ? qsTr("Register") : form === OnboardingView.SignIn ? qsTr("Sign in") : qsTr("Welcome")
    visible: false
    flags: Qt.Window | Qt.WindowTitleHint | Qt.WindowCloseButtonHint
    modality: fromGuest ? Qt.ApplicationModal : Qt.NonModal
    closeOnEscape: true
    width: 420
    minimumWidth: 360
    minimumHeight: Math.max(126, content.implicitHeight + 48)
    height: minimumHeight

    function showForm(selection) {
        root.form = selection
        passwordField.clear()
        root.controller.clearMessage()
    }

    Connections {
        target: root.controller
        function onCloseRequested() { root.close() }
        function onSignInRequired() { root.showForm(OnboardingView.SignIn) }
    }

    ColumnLayout {
        id: content
        anchors.fill: parent
        anchors.margins: 24
        spacing: 14

        UTBusyIndicator {
            Layout.alignment: Qt.AlignHCenter
            visible: root.controller.opening
            running: visible && root.visible
        }

        UTText {
            Layout.fillWidth: true
            visible: root.controller.opening
            text: root.controller.restoring ? qsTr("Restoring your previous session…")
                : root.controller.authenticating ? qsTr("Contacting the account service…") : qsTr("Opening local data…")
            horizontalAlignment: Text.AlignHCenter
        }

        UTText {
            objectName: "userDataOpenError"
            Layout.fillWidth: true
            visible: !root.controller.opening && root.controller.message.length > 0
            text: root.controller.message
            wrapMode: Text.WordWrap
            colorEnum: UIColorToken.Content_Secondary_Text
        }

        ColumnLayout {
            visible: !root.controller.opening && root.form === OnboardingView.Menu
            Layout.alignment: Qt.AlignRight
            spacing: 8

            UTButton {
                objectName: "enterGuestButton"
                Layout.fillWidth: true
                text: qsTr("Continue without signing in")
                visible: !root.fromGuest
                focus: visible
                onClicked: root.controller.signInAsGuest()
            }

            UTButton {
                objectName: "returnToActiveSessionButton"
                Layout.fillWidth: true
                text: qsTr("Return to the app")
                visible: root.fromGuest
                onClicked: root.close()
            }

            UTButton {
                objectName: "showSignInButton"
                Layout.fillWidth: true
                text: qsTr("Sign in")
                onClicked: root.showForm(OnboardingView.SignIn)
            }

            UTButton {
                objectName: "showRegisterButton"
                Layout.fillWidth: true
                text: qsTr("Register")
                onClicked: root.showForm(OnboardingView.Register)
            }
        }

        ColumnLayout {
            visible: !root.controller.opening && root.form !== OnboardingView.Menu
            Layout.fillWidth: true
            spacing: 8

            UTTextField {
                id: emailField
                objectName: "accountEmailField"
                Layout.fillWidth: true
                placeholderText: qsTr("Email")
                Accessible.name: placeholderText
                inputMethodHints: Qt.ImhEmailCharactersOnly | Qt.ImhNoAutoUppercase
                onAccepted: passwordField.forceActiveFocus()
            }

            UTTextField {
                id: passwordField
                objectName: "accountPasswordField"
                Layout.fillWidth: true
                placeholderText: qsTr("Password")
                Accessible.name: placeholderText
                echoMode: TextInput.Password
                onAccepted: submitButton.submit()
            }

            UTTextField {
                id: displayNameField
                Layout.fillWidth: true
                visible: root.registering
                placeholderText: qsTr("Display name (optional)")
                Accessible.name: placeholderText
                onAccepted: submitButton.submit()
            }

            RowLayout {
                Layout.alignment: Qt.AlignRight
                spacing: 8

                UTButton {
                    objectName: "accountFormBackButton"
                    text: qsTr("Back")
                    appearance: UTButton.Secondary
                    onClicked: root.showForm(OnboardingView.Menu)
                }

                UTButton {
                    id: submitButton
                    objectName: "submitAccountButton"
                    text: root.registering ? qsTr("Register") : qsTr("Sign in")
                    enabled: emailField.text.trim().length > 0 && passwordField.text.length > 0

                    function submit() {
                        if (enabled) {
                            root.controller.submitSignIn(root.registering, emailField.text, passwordField.text,
                                                                 displayNameField.text)
                            passwordField.clear()
                        }
                    }

                    onClicked: submit()
                }
            }
        }
    }
}
