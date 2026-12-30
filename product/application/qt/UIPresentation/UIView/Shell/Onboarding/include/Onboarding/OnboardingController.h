#pragma once

#include <memory>

#include <QString>
#include <QtQml/qqmlregistration.h>
#include <UIViewCore/UIViewController.h>

namespace commonHead::viewModels {
enum class UserDataOpenResult;
enum class RemoteSignInResult;
class IAccountViewModel;
}

namespace UIViewModelSignalBridge {
class AccountViewModelEmitter;
}

class OnboardingController : public UIViewController
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool opening READ opening NOTIFY openingChanged)
    Q_PROPERTY(bool authenticating READ authenticating NOTIFY openingChanged)
    Q_PROPERTY(QString message READ message NOTIFY messageChanged)
    Q_PROPERTY(bool restoreAtStartup MEMBER mRestoreAtStartup)
    Q_PROPERTY(bool restoring READ restoring NOTIFY openingChanged)

public:
    explicit OnboardingController(QObject* parent = nullptr);
    ~OnboardingController() override;

    bool opening() const;
    bool authenticating() const;
    QString message() const;
    bool restoring() const;
    Q_INVOKABLE void enterGuest();
    Q_INVOKABLE void submitRemoteSignIn(bool registering, const QString& email, const QString& password,
                                       const QString& displayName);
    Q_INVOKABLE void clearMessage();

signals:
    void openingChanged();
    void signInRequired();
    void messageChanged();
    void closeRequested();

protected:
    void init() override;
    bool event(QEvent* event) override;

private:
    void onUserDataOpenFinished(commonHead::viewModels::UserDataOpenResult result);
    void onRemoteSignInFinished(commonHead::viewModels::RemoteSignInResult result);
    void setMessage(const QString& message);
    void finishOpening();

    std::shared_ptr<commonHead::viewModels::IAccountViewModel> mAccountViewModel;
    std::shared_ptr<UIViewModelSignalBridge::AccountViewModelEmitter> mAccountViewModelEmitter;
    enum class PendingOperation { None, Restore, EnterGuest, SignIn };
    PendingOperation mPendingOperation = PendingOperation::None;
    QString mMessage;
    bool mRestoreAtStartup = false;
    bool mOpenMainWindowOnSuccess = true;
};
