#pragma once

#include <memory>

#include <QString>
#include <QStringList>
#include <QtQml/qqmlregistration.h>

#include <UIViewCore/UIViewController.h>

namespace commonHead::viewModels
{
enum class AccountAutoLoginEvent;
class IAccountViewModel;
}

namespace UIViewModelSignalBridge
{
class AccountViewModelEmitter;
}

class OnboardingController : public UIViewController
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool loginRequired READ loginRequired NOTIFY loginStageChanged)
    Q_PROPERTY(bool autoLoginStarted READ autoLoginStarted NOTIFY loginStageChanged)
    Q_PROPERTY(QStringList profileIds READ profileIds NOTIFY profileIdsChanged)
    Q_PROPERTY(QString preferredProfileId READ preferredProfileId NOTIFY preferredProfileIdChanged)
    Q_PROPERTY(QString message READ message NOTIFY messageChanged)

public:
    explicit OnboardingController(QObject* parent = nullptr);
    ~OnboardingController() override;

    bool loginRequired() const;
    bool autoLoginStarted() const;
    QStringList profileIds() const;
    QString preferredProfileId() const;
    QString message() const;

    Q_INVOKABLE void createLocalProfile();
    Q_INVOKABLE void login(const QString& profileId, bool remember);

signals:
    void loginStageChanged();
    void profileIdsChanged();
    void preferredProfileIdChanged();
    void messageChanged();
    void loginFormReset();
    void showRequested();
    void hideRequested();

protected:
    void init() override;
    bool event(QEvent* event) override;

private:
    enum class LoginStage { Checking, SigningIn, Manual };

    void onAutoLoginEvent(commonHead::viewModels::AccountAutoLoginEvent event);
    void setLoginStage(LoginStage stage);
    void setMessage(const QString& message);
    void showLoginForm();
    void finishSignIn();
    void refreshLoginProfiles(const QString& preferredProfileId = {});

    std::shared_ptr<commonHead::viewModels::IAccountViewModel> mAccountViewModel;
    std::shared_ptr<UIViewModelSignalBridge::AccountViewModelEmitter> mAccountViewModelEmitter;
    LoginStage mLoginStage = LoginStage::Checking;
    QStringList mProfileIds;
    QString mPreferredProfileId;
    QString mMessage;
    bool mAwaitingAutoLogin = false;
    bool mSignedIn = false;
};
