#include "Onboarding/OnboardingController.h"

#include <cstdlib>

#include <QCoreApplication>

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

bool OnboardingController::opening() const
{
    return mPendingOperation != PendingOperation::None;
}

bool OnboardingController::authenticating() const
{
    return mPendingOperation == PendingOperation::SignIn;
}

bool OnboardingController::restoring() const
{
    return mPendingOperation == PendingOperation::Restore;
}

QString OnboardingController::message() const
{
    return mMessage;
}

void OnboardingController::init()
{
    const auto factory = getViewModelFactory();
    mAccountViewModel = factory ? factory->createAccountViewModelInstance() : nullptr;
    if (!mAccountViewModel)
    {
        UIVIEW_LOG_ERROR("Unable to initialize guest entry");
        QCoreApplication::exit(EXIT_FAILURE);
        return;
    }

    using UIViewModelSignalBridge::AccountViewModelEmitter;
    mAccountViewModelEmitter = AccountViewModelEmitter::create();
    connect(mAccountViewModelEmitter.get(), &AccountViewModelEmitter::signals_onUserDataOpenFinished,
            this, &OnboardingController::onUserDataOpenFinished, Qt::QueuedConnection);
    connect(mAccountViewModelEmitter.get(), &AccountViewModelEmitter::signals_onRemoteSignInFinished,
            this, &OnboardingController::onRemoteSignInFinished, Qt::QueuedConnection);
    if (mRestoreAtStartup)
    {
        mPendingOperation = PendingOperation::Restore;
        listenUIEvents<UIStartupSessionFinishedEvent>();
        emit openingChanged();
    }
}

bool OnboardingController::event(QEvent* event)
{
    if (event->type() == UIStartupSessionFinishedEvent::eventType())
    {
        if (restoring())
        {
            onUserDataOpenFinished(static_cast<UIStartupSessionFinishedEvent*>(event)->result);
        }
        return true;
    }
    return UIViewController::event(event);
}

void OnboardingController::enterGuest()
{
    if (!mAccountViewModel || opening())
    {
        return;
    }
    setMessage({});
    mOpenMainWindowOnSuccess = !mAccountViewModel->currentUserDataId();
    mPendingOperation = PendingOperation::EnterGuest;
    emit openingChanged();
    mAccountViewModel->enterGuest([emitter = mAccountViewModelEmitter](auto result) {
        emit emitter->signals_onUserDataOpenFinished(result);
    });
}

void OnboardingController::submitRemoteSignIn(bool registering, const QString& email, const QString& password,
                                               const QString& displayName)
{
    if (!mAccountViewModel || opening())
    {
        return;
    }

    setMessage({});
    mOpenMainWindowOnSuccess = !mAccountViewModel->currentUserDataId();
    mPendingOperation = PendingOperation::SignIn;
    emit openingChanged();
    const auto complete = [emitter = mAccountViewModelEmitter](auto result) {
        emit emitter->signals_onRemoteSignInFinished(result);
    };
    if (registering)
    {
        mAccountViewModel->registerAndSignIn(email.trimmed().toStdString(), password.toStdString(),
                                             displayName.trimmed().toStdString(), complete);
    }
    else
    {
        mAccountViewModel->signIn(email.trimmed().toStdString(), password.toStdString(), complete);
    }
}

void OnboardingController::clearMessage()
{
    setMessage({});
}

void OnboardingController::onUserDataOpenFinished(commonHead::viewModels::UserDataOpenResult result)
{
    using commonHead::viewModels::UserDataOpenResult;
    const bool wasRestoring = restoring();
    mPendingOperation = PendingOperation::None;
    emit openingChanged();
    if (result == UserDataOpenResult::Opened && mAccountViewModel->currentUserDataId())
    {
        if (wasRestoring)
        {
            emit closeRequested();
        }
        else
        {
            finishOpening();
        }
    }
    else if (result == UserDataOpenResult::SignInRequired)
    {
        setMessage(tr("Please sign in again to restore your account."));
    }
    else if (result == UserDataOpenResult::VerificationFailed)
    {
        setMessage(tr("Could not verify your account. Please sign in again."));
    }
    else if (result != UserDataOpenResult::NothingToRestore)
    {
        if (result == UserDataOpenResult::Busy)
        {
            setMessage(tr("The app is busy. Try again."));
        }
        else
        {
            setMessage(wasRestoring ? tr("Could not restore your local data.") : tr("Could not open your local data."));
        }
    }
}

void OnboardingController::onRemoteSignInFinished(commonHead::viewModels::RemoteSignInResult result)
{
    using Result = commonHead::viewModels::RemoteSignInResult;
    mPendingOperation = PendingOperation::None;
    emit openingChanged();
    switch (result)
    {
    case Result::SignedIn:
        finishOpening();
        return;
    case Result::Busy: setMessage(tr("The app is busy. Try again.")); break;
    case Result::AlreadySignedIn: setMessage(tr("Sign out before signing in to another account.")); break;
    case Result::InvalidInput: setMessage(tr("Check the email and password and try again.")); break;
    case Result::InvalidCredentials: setMessage(tr("The email or password is incorrect.")); break;
    case Result::EmailTaken:
        emit signInRequired();
        setMessage(tr("This email already has an account. Sign in to continue."));
        break;
    case Result::AccountDisabled: setMessage(tr("This account is disabled.")); break;
    case Result::RateLimited: setMessage(tr("Too many attempts. Try again later.")); break;
    case Result::ServerUnavailable: setMessage(tr("Could not connect to the account service.")); break;
    case Result::LocalDataUnavailable: setMessage(tr("Could not open the account's local data.")); break;
    case Result::RegisteredSignInRequired:
        emit signInRequired();
        setMessage(tr("Account created. Sign in to continue."));
        break;
    case Result::Failed: setMessage(tr("Could not complete the account request. Try again.")); break;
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

void OnboardingController::finishOpening()
{
    if (mOpenMainWindowOnSuccess)
    {
        sendUIEvent<UIUserSessionOpenedEvent>();
    }
    emit closeRequested();
}
