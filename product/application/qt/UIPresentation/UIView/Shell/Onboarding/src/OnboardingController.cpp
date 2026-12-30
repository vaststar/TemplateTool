#include "Onboarding/OnboardingController.h"

#include <cstdlib>

#include <QCoreApplication>

#include <UIViewModelSignalBridge/emitters/AccountViewModelEmitter.h>
#include <commonhead/viewmodels/AccountViewModel/IAccountViewModel.h>
#include <commonhead/viewmodels/ViewModelFactory/IViewModelFactory.h>

#include "LoggerDefine.h"
#include "Onboarding/UIOnboardingFeedbackEvent.h"

OnboardingController::OnboardingController(QObject* parent)
    : UIViewController(parent)
{
}

OnboardingController::~OnboardingController() = default;

bool OnboardingController::opening() const
{
    return mPendingSignIn.has_value();
}

bool OnboardingController::authenticating() const
{
    return mPendingSignIn == commonHead::viewModels::AccountSignInKind::Password ||
           mPendingSignIn == commonHead::viewModels::AccountSignInKind::Registration;
}

bool OnboardingController::restoring() const
{
    return mPendingSignIn == commonHead::viewModels::AccountSignInKind::Startup;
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
        UIVIEW_LOG_ERROR("Unable to initialize the account form");
        QCoreApplication::exit(EXIT_FAILURE);
        return;
    }
    mAccountViewModelEmitter = UIViewModelSignalBridge::AccountViewModelEmitter::create();
    connect(mAccountViewModelEmitter.get(), &UIViewModelSignalBridge::AccountViewModelEmitter::signInFinished,
            this, [this](commonHead::viewModels::AccountSignInKind kind,
                         const commonHead::viewModels::AccountSignInResult& result) {
                if (kind != commonHead::viewModels::AccountSignInKind::Startup)
                {
                    finishSignIn(kind, result);
                }
            }, Qt::QueuedConnection);
    mAccountViewModel->registerCallback(mAccountViewModelEmitter);
    mAccountViewModel->initViewModel();
    if (!mFromGuest)
    {
        listenUIEvents<UIOnboardingFeedbackEvent>();
    }
    if (mRestoreAtStartup)
    {
        mPendingSignIn = commonHead::viewModels::AccountSignInKind::Startup;
        emit openingChanged();
    }
}

bool OnboardingController::event(QEvent* event)
{
    if (event->type() != UIOnboardingFeedbackEvent::eventType())
    {
        return UIViewController::event(event);
    }

    const auto& feedback = *static_cast<UIOnboardingFeedbackEvent*>(event);
    if (feedback.target == UIOnboardingFeedbackEvent::Target::Startup)
    {
        finishSignIn(commonHead::viewModels::AccountSignInKind::Startup, feedback.result);
    }
    else if (!mRestoreAtStartup && !opening() && feedback.result.error)
    {
        showSignInError(*feedback.result.error);
    }
    return true;
}

void OnboardingController::signInAsGuest()
{
    if (!mAccountViewModel || opening())
    {
        return;
    }
    setMessage({});
    mPendingSignIn = commonHead::viewModels::AccountSignInKind::Guest;
    emit openingChanged();
    mAccountViewModel->signInAsGuest();
}

void OnboardingController::submitSignIn(bool registering, const QString& email, const QString& password,
                                        const QString& displayName)
{
    if (!mAccountViewModel || opening())
    {
        return;
    }
    setMessage({});
    mPendingSignIn = registering ? commonHead::viewModels::AccountSignInKind::Registration
                                  : commonHead::viewModels::AccountSignInKind::Password;
    emit openingChanged();
    if (registering)
    {
        mAccountViewModel->registerAndSignIn(email.trimmed().toStdString(), password.toStdString(),
                                             displayName.trimmed().toStdString());
    }
    else
    {
        mAccountViewModel->signIn(email.trimmed().toStdString(), password.toStdString());
    }
}

void OnboardingController::clearMessage()
{
    setMessage({});
}

void OnboardingController::finishSignIn(commonHead::viewModels::AccountSignInKind kind,
                                            const commonHead::viewModels::AccountSignInResult& result)
{
    if (mPendingSignIn != kind)
    {
        return;
    }
    mPendingSignIn.reset();
    emit openingChanged();
    if (result.status == commonHead::viewModels::AccountSignInStatus::SignedIn)
    {
        emit closeRequested();
        return;
    }
    if (result.status == commonHead::viewModels::AccountSignInStatus::AccountCreated && result.error)
    {
        emit signInRequired();
        setMessage(tr("Account created. Sign in to continue.") + QLatin1Char('\n') + signInErrorMessage(*result.error));
    }
    else if (result.error)
    {
        showSignInError(*result.error);
    }
}

void OnboardingController::showSignInError(commonHead::viewModels::AccountSignInError error)
{
    if (error == commonHead::viewModels::AccountSignInError::EmailTaken ||
        error == commonHead::viewModels::AccountSignInError::SignInRequired ||
        (mRestoreAtStartup && error == commonHead::viewModels::AccountSignInError::AccountDisabled))
    {
        emit signInRequired();
    }
    setMessage(signInErrorMessage(error));
}

QString OnboardingController::signInErrorMessage(commonHead::viewModels::AccountSignInError error) const
{
    switch (error)
    {
    case commonHead::viewModels::AccountSignInError::Busy: return tr("The app is busy. Try again.");
    case commonHead::viewModels::AccountSignInError::AlreadySignedIn: return tr("Sign out before signing in to another account.");
    case commonHead::viewModels::AccountSignInError::InvalidInput: return tr("Check the email and password and try again.");
    case commonHead::viewModels::AccountSignInError::InvalidCredentials: return tr("The email or password is incorrect.");
    case commonHead::viewModels::AccountSignInError::EmailTaken: return tr("This email already has an account. Sign in to continue.");
    case commonHead::viewModels::AccountSignInError::AccountDisabled: return tr("This account is disabled.");
    case commonHead::viewModels::AccountSignInError::RateLimited: return tr("Too many attempts. Try again later.");
    case commonHead::viewModels::AccountSignInError::ServerUnavailable: return tr("Could not connect to the account service.");
    case commonHead::viewModels::AccountSignInError::LocalDataUnavailable: return tr("Could not open the account's local data.");
    case commonHead::viewModels::AccountSignInError::SignInRequired: return tr("Please sign in again to restore your account.");
    case commonHead::viewModels::AccountSignInError::VerificationFailed: return tr("Could not verify your account. Please sign in again.");
    default: return tr("Could not complete the account request. Try again.");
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
