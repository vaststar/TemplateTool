#include <UIView/UIViewShell.h>

#include <cstdlib>

#include <QCoreApplication>
#include <QQuickWindow>

#include <UIEvents/UIAccountSessionEvents.h>
#include <UIFabrication/IUIViewFactory.h>
#include <UIQmlUtilities/QmlWindowPropertyResolver.h>
#include <UIViewModelSignalBridge/emitters/AccountViewModelEmitter.h>
#include <UIWindowUtilities/WindowGeometry.h>
#include <commonhead/viewmodels/ViewModelFactory/IViewModelFactory.h>

#include "LoggerDefine.h"
#include "Onboarding/UIOnboardingFeedbackEvent.h"

namespace {
const QString kOnboardingQml = QStringLiteral("UIView/Onboarding/qml/OnboardingView.qml");
const QString kMainQml = QStringLiteral("UIView/MainWindowSuite/MainWindow/qml/MainWindow.qml");
}

UIViewShell::UIViewShell(QObject* parent) : UIViewController(parent) {}
UIViewShell::~UIViewShell() = default;

void UIViewShell::init()
{
    const auto factory = getViewModelFactory();
    mAccountViewModel = factory ? factory->createAccountViewModelInstance() : nullptr;
    if (!mAccountViewModel)
    {
        UIVIEW_LOG_ERROR("Unable to initialize the account ViewModel");
        QCoreApplication::exit(EXIT_FAILURE);
        return;
    }
    listenUIEvents<UIAccountSignInRequestedEvent, UIUserSessionCloseRequestedEvent>();

    mAccountEmitter = UIViewModelSignalBridge::AccountViewModelEmitter::create();
    connect(mAccountEmitter.get(), &UIViewModelSignalBridge::AccountViewModelEmitter::startupSignInStarted,
            this, [this] {
                mStartupProgressShown = showOnboarding(OnboardingEntry::Startup);
            }, Qt::QueuedConnection);
    connect(mAccountEmitter.get(), &UIViewModelSignalBridge::AccountViewModelEmitter::signInFinished,
            this, [this](commonHead::viewModels::AccountSignInKind kind,
                         const commonHead::viewModels::AccountSignInResult& result) {
                if (kind != commonHead::viewModels::AccountSignInKind::Startup)
                {
                    return;
                }
                if (mStartupProgressShown)
                {
                    sendUIEvent<UIOnboardingFeedbackEvent>(UIOnboardingFeedbackEvent::Target::Startup, result);
                }
                else if (result.status != commonHead::viewModels::AccountSignInStatus::SignedIn &&
                         showOnboarding(OnboardingEntry::Welcome) && result.error)
                {
                    sendUIEvent<UIOnboardingFeedbackEvent>(UIOnboardingFeedbackEvent::Target::Welcome, result);
                }
            }, Qt::QueuedConnection);
    connect(mAccountEmitter.get(), &UIViewModelSignalBridge::AccountViewModelEmitter::accountSessionChanged,
            this, [this](commonHead::viewModels::AccountSessionChange change) {
                if (change == commonHead::viewModels::AccountSessionChange::SignedIn)
                {
                    showMainWindow();
                    return;
                }

                if (showOnboarding(OnboardingEntry::Welcome) &&
                    change == commonHead::viewModels::AccountSessionChange::SignInRequired)
                {
                    sendUIEvent<UIOnboardingFeedbackEvent>(UIOnboardingFeedbackEvent::Target::Welcome,
                        commonHead::viewModels::AccountSignInResult{
                            commonHead::viewModels::AccountSignInStatus::Failed,
                            commonHead::viewModels::AccountSignInError::SignInRequired});
                }
                sendUIEvent<UIUserSessionCloseFinishedEvent>(UIUserSessionCloseFinishedEvent::Result::Closed);
            }, Qt::QueuedConnection);
    connect(mAccountEmitter.get(), &UIViewModelSignalBridge::AccountViewModelEmitter::signOutFinished,
            this, [this](commonHead::viewModels::AccountSignOutResult result) {
                if (result != commonHead::viewModels::AccountSignOutResult::SignedOut)
                {
                    sendUIEvent<UIUserSessionCloseFinishedEvent>(
                        result == commonHead::viewModels::AccountSignOutResult::Busy
                            ? UIUserSessionCloseFinishedEvent::Result::Busy
                            : UIUserSessionCloseFinishedEvent::Result::Failed);
                }
            }, Qt::QueuedConnection);
    mAccountViewModel->registerCallback(mAccountEmitter);
    mAccountViewModel->initViewModel();
    mAccountViewModel->signInLastAccount();
}

bool UIViewShell::event(QEvent* event)
{
    if (event->type() == UIAccountSignInRequestedEvent::eventType())
    {
        const auto account = mAccountViewModel->currentAccount();
        if (account && account->guest)
        {
            showOnboarding(OnboardingEntry::GuestSignIn);
        }
        return true;
    }
    if (event->type() == UIUserSessionCloseRequestedEvent::eventType())
    {
        mAccountViewModel->signOut();
        return true;
    }
    return UIViewController::event(event);
}

bool UIViewShell::showOnboarding(OnboardingEntry entry)
{
    const QVariantMap properties{
        {QStringLiteral("restoreAtStartup"), entry == OnboardingEntry::Startup},
        {QStringLiteral("fromGuest"), entry == OnboardingEntry::GuestSignIn},
    };
    auto window = getViewFactory()->createQmlWindow(kOnboardingQml, properties);
    auto* controller = UIUtilities::QmlWindowPropertyResolver::resolveObjectAs<UIViewController>(window, "controller");
    if (!controller)
    {
        UIVIEW_LOG_ERROR("Unable to initialize the onboarding view");
        delete window.data();
        QCoreApplication::exit(EXIT_FAILURE);
        return false;
    }

    setupController(controller);
    UIUtilities::WindowGeometry::clampIntoScreen(window.data());
    UIUtilities::WindowGeometry::centerOnScreen(window.data());
    window->show();
    return true;
}

void UIViewShell::showMainWindow()
{
    if (mMainWindowOpen)
    {
        return;
    }
    auto window = getViewFactory()->createQmlWindow(kMainQml);
    auto* controller = UIUtilities::QmlWindowPropertyResolver::resolveObjectAs<UIViewController>(window, "controller");
    if (!controller)
    {
        UIVIEW_LOG_ERROR("Unable to initialize the main window");
        delete window.data();
        QCoreApplication::exit(EXIT_FAILURE);
        return;
    }

    mMainWindowOpen = true;
    connect(window.data(), &QObject::destroyed, this, [this] { mMainWindowOpen = false; });
    setupController(controller);
    UIUtilities::WindowGeometry::clampIntoScreen(window.data());
    UIUtilities::WindowGeometry::centerOnScreen(window.data());
    window->show();
}
