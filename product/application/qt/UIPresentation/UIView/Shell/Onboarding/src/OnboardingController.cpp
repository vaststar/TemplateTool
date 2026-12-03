#include "Onboarding/OnboardingController.h"

#include <cstdlib>
#include <utility>

#include <QCoreApplication>
#include <QThread>
#include <QTimer>

#include <UIEvents/UIAccountSessionEvents.h>
#include <UIViewModelSignalBridge/emitters/AccountViewModelEmitter.h>
#include <commonhead/viewmodels/AccountViewModel/IAccountViewModel.h>
#include <commonhead/viewmodels/ViewModelFactory/IViewModelFactory.h>

#include "LoggerDefine.h"

OnboardingController::OnboardingController(QObject* parent)
    : UIViewController(parent)
{
}

OnboardingController::~OnboardingController() = default;

bool OnboardingController::loginRequired() const
{
    return mLoginStage == LoginStage::Manual;
}

bool OnboardingController::autoLoginStarted() const
{
    return mLoginStage == LoginStage::SigningIn;
}

QStringList OnboardingController::profileIds() const
{
    return mProfileIds;
}

QString OnboardingController::preferredProfileId() const
{
    return mPreferredProfileId;
}

QString OnboardingController::message() const
{
    return mMessage;
}

void OnboardingController::init()
{
    listenUIEvents<UIAccountSignOutRequestedEvent>();
    const auto factory = getViewModelFactory();
    mAccountViewModel = factory ? factory->createAccountViewModelInstance() : nullptr;
    if (!mAccountViewModel)
    {
        UIVIEW_LOG_ERROR("Unable to initialize local sign-in");
        QCoreApplication::exit(EXIT_FAILURE);
        return;
    }

    using UIViewModelSignalBridge::AccountViewModelEmitter;
    mAccountViewModelEmitter = std::shared_ptr<AccountViewModelEmitter>(
        new AccountViewModelEmitter, [](AccountViewModelEmitter* emitter) {
            if (emitter->thread() == QThread::currentThread())
            {
                delete emitter;
            }
            else
            {
                emitter->deleteLater();
            }
        });
    connect(mAccountViewModelEmitter.get(), &AccountViewModelEmitter::signals_onAutoLoginEvent,
            this, &OnboardingController::onAutoLoginEvent, Qt::QueuedConnection);
    mAccountViewModel->registerCallback(mAccountViewModelEmitter);
    mAccountViewModel->initViewModel();
    mAwaitingAutoLogin = true;
    mAccountViewModel->tryAutoLogin();
}

bool OnboardingController::event(QEvent* event)
{
    if (event->type() != UIAccountSignOutRequestedEvent::eventType())
    {
        return UIViewController::event(event);
    }

    if (!mSignedIn)
    {
        return true;
    }

    using commonHead::viewModels::AccountLogoutResult;
    using Result = UIAccountSignOutFinishedEvent::Result;
    const auto result = mAccountViewModel->logout();
    if (result != AccountLogoutResult::SignedOut)
    {
        UIVIEW_LOG_WARN("Could not sign out, result: " << static_cast<int>(result));
        sendUIEvent<UIAccountSignOutFinishedEvent>(
            result == AccountLogoutResult::Busy ? Result::Busy : Result::Failed);
        return true;
    }

    mSignedIn = false;
    setMessage({});
    showLoginForm();
    emit loginFormReset();
    emit showRequested();
    sendUIEvent<UIAccountSignOutFinishedEvent>(Result::SignedOut);
    return true;
}

void OnboardingController::onAutoLoginEvent(commonHead::viewModels::AccountAutoLoginEvent event)
{
    using commonHead::viewModels::AccountAutoLoginEvent;
    if (!mAwaitingAutoLogin)
    {
        return;
    }
    if (event == AccountAutoLoginEvent::Started)
    {
        setLoginStage(LoginStage::SigningIn);
        return;
    }
    mAwaitingAutoLogin = false;
    if (event == AccountAutoLoginEvent::SignedIn)
    {
        UIVIEW_LOG_INFO("Startup auto-login succeeded");
        finishSignIn();
        return;
    }
    if (event != AccountAutoLoginEvent::NoRememberedAccount)
    {
        const auto* reason = event == AccountAutoLoginEvent::Busy
            ? "account service is busy" : "could not restore the session";
        UIVIEW_LOG_WARN("Startup auto-login failed: " << reason);
        setMessage(tr("Automatic sign-in failed. Sign in to continue."));
    }

    showLoginForm();
}

void OnboardingController::setLoginStage(LoginStage stage)
{
    if (mLoginStage != stage)
    {
        mLoginStage = stage;
        emit loginStageChanged();
    }
}

void OnboardingController::setMessage(const QString& message)
{
    if (mMessage != message)
    {
        mMessage = message;
        emit messageChanged();
    }
}

void OnboardingController::showLoginForm()
{
    refreshLoginProfiles();
    setLoginStage(LoginStage::Manual);
    UIVIEW_LOG_INFO("Local sign-in window shown");
}

void OnboardingController::finishSignIn()
{
    mSignedIn = true;
    QTimer::singleShot(0, this, [this]() {
        // Show the main window before hiding Onboarding.
        sendUIEvent<UIAccountSignedInEvent>();
        if (mSignedIn)
        {
            emit hideRequested();
        }
    });
}

void OnboardingController::refreshLoginProfiles(const QString& preferredProfileId)
{
    QStringList profiles;
    for (const auto& profileId : mAccountViewModel->listLocalProfiles())
    {
        profiles.push_back(QString::fromStdString(profileId));
    }
    if (mProfileIds != profiles)
    {
        mProfileIds = std::move(profiles);
        emit profileIdsChanged();
    }
    if (mPreferredProfileId != preferredProfileId)
    {
        mPreferredProfileId = preferredProfileId;
        emit preferredProfileIdChanged();
    }
}

void OnboardingController::createLocalProfile()
{
    if (!mAccountViewModel || mSignedIn)
    {
        return;
    }
    const auto profileId = mAccountViewModel->createLocalProfile();
    if (!profileId)
    {
        setMessage(tr("Could not create a local profile."));
        return;
    }

    refreshLoginProfiles(QString::fromStdString(*profileId));
    setMessage({});
}

void OnboardingController::login(const QString& profileId, bool remember)
{
    if (!mAccountViewModel || mSignedIn || profileId.isEmpty())
    {
        return;
    }

    using commonHead::viewModels::AccountLoginResult;
    const auto result = mAccountViewModel->loginLocalProfile(profileId.toStdString(), remember);
    if (result != AccountLoginResult::SignedIn && result != AccountLoginResult::SignedInRememberFailed)
    {
        setMessage(tr("Could not sign in. Try again."));
        return;
    }
    if (result == AccountLoginResult::SignedInRememberFailed)
    {
        UIVIEW_LOG_WARN("Signed in, but could not save the remember setting");
    }

    UIVIEW_LOG_INFO("Local sign-in succeeded");
    finishSignIn();
}
