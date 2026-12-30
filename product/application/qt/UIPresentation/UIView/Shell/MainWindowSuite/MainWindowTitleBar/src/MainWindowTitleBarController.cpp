#include "MainWindowTitleBar/MainWindowTitleBarController.h"

#include <UIResourceLoaderManager/IUIResourceLoaderManager.h>
#include <UIViewModelSignalBridge/emitters/AccountViewModelEmitter.h>
#include <commonhead/viewmodels/ViewModelFactory/IViewModelFactory.h>

#include "LoggerDefine.h"

MainWindowTitleBarController::MainWindowTitleBarController(QObject *parent)
    : UIViewController(parent)
{
    UIVIEW_LOG_DEBUG("MainWindowTitleBarController constructed, address: " << this);
}

MainWindowTitleBarController::~MainWindowTitleBarController()
{
    UIVIEW_LOG_DEBUG("MainWindowTitleBarController destroying, address: " << this);
}

void MainWindowTitleBarController::init()
{
    if (const auto factory = getViewModelFactory())
    {
        mAccountViewModel = factory->createAccountViewModelInstance();
    }
    if (mAccountViewModel)
    {
        using UIViewModelSignalBridge::AccountViewModelEmitter;
        mAccountViewModelEmitter = std::shared_ptr<AccountViewModelEmitter>(
            new AccountViewModelEmitter, [](AccountViewModelEmitter* emitter) { emitter->deleteLater(); });
        connect(mAccountViewModelEmitter.get(), &AccountViewModelEmitter::signals_onUserSessionChanged,
                this, &MainWindowTitleBarController::refreshAccount, Qt::QueuedConnection);
        mAccountViewModel->registerCallback(mAccountViewModelEmitter);
        mAccountViewModel->initViewModel();
        refreshAccount();
    }
    emit elementUpdated();
}

void MainWindowTitleBarController::refreshAccount()
{
    const auto account = mAccountViewModel->currentAccount();
    mGuestSession = account && account->isGuest;
    mOfflineSession = account && account->isOffline;
    mAccountName.clear();
    if (account && !account->isGuest)
    {
        mAccountName = QString::fromStdString(account->displayName).trimmed();
        if (mAccountName.isEmpty())
        {
            mAccountName = QString::fromStdString(account->userId);
        }
    }
    emit accountChanged();
}

bool MainWindowTitleBarController::isGuestSession() const
{
    return mGuestSession;
}

bool MainWindowTitleBarController::isOfflineSession() const
{
    return mOfflineSession;
}

QString MainWindowTitleBarController::accountName() const
{
    return mAccountName;
}

QString MainWindowTitleBarController::getTitle() const
{
    return QObject::tr("oo window title bar");
}

bool MainWindowTitleBarController::isVisible() const
{
    return true;
}

QColor MainWindowTitleBarController::getColor() const
{
    if (auto resourceLoaderManager = getResourceLoaderManager())
    {
        return resourceLoaderManager->getUIColor(UIColorToken::ColorToken::Main_Window_Background, UIColorState::ColorState::Normal);
    }
    return QColor(255, 0, 0);
}
