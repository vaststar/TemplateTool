#pragma once

#include <memory>

#include <QString>
#include <QtQml/qqmlregistration.h>
#include <UIViewCore/UIViewController.h>

#include <commonhead/viewmodels/AccountViewModel/IAccountViewModel.h>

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
    Q_PROPERTY(bool fromGuest MEMBER mFromGuest)
    Q_PROPERTY(bool restoring READ restoring NOTIFY openingChanged)

public:
    explicit OnboardingController(QObject* parent = nullptr);
    ~OnboardingController() override;

    bool opening() const;
    bool authenticating() const;
    QString message() const;
    bool restoring() const;
    Q_INVOKABLE void signInAsGuest();
    Q_INVOKABLE void submitSignIn(bool registering, const QString& email, const QString& password,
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
    void showSignInError(commonHead::viewModels::AccountSignInError error);
    void finishSignIn(commonHead::viewModels::AccountSignInKind kind,
                      const commonHead::viewModels::AccountSignInResult& result);
    QString signInErrorMessage(commonHead::viewModels::AccountSignInError error) const;
    void setMessage(const QString& message);

    std::shared_ptr<commonHead::viewModels::IAccountViewModel> mAccountViewModel;
    std::shared_ptr<UIViewModelSignalBridge::AccountViewModelEmitter> mAccountViewModelEmitter;
    std::optional<commonHead::viewModels::AccountSignInKind> mPendingSignIn;
    QString mMessage;
    bool mRestoreAtStartup = false;
    bool mFromGuest = false;
};
