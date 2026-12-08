#include "MainWindowTitleBar/MainWindowTitleBarController.h"

#include <optional>

#include <QThread>
#include <QUuid>

#include <AppContext/AppContext.h>
#include <UIFabrication/IUIViewFactory.h>
#include <UIManager/IUIManagerProvider.h>
#include <UIResourceLoaderManager/IUIResourceLoaderManager.h>
#include <UIViewModelSignalBridge/emitters/AccountViewModelEmitter.h>
#include <UIWindowUtilities/WindowGeometry.h>
#include <commonhead/viewmodels/AccountViewModel/IAccountViewModel.h>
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
    const auto factory = getViewModelFactory();
    mAccountViewModel = factory ? factory->createAccountViewModelInstance() : nullptr;
    if (mAccountViewModel)
    {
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
        connect(mAccountViewModelEmitter.get(), &AccountViewModelEmitter::signals_onDisplayNameUpdateFinished,
                this, &MainWindowTitleBarController::onDisplayNameUpdateFinished, Qt::QueuedConnection);
        mAccountViewModel->registerCallback(mAccountViewModelEmitter);
        mAccountViewModel->initViewModel();
    }

    refreshAccountDisplayName();
    emit elementUpdated();
}

void MainWindowTitleBarController::refreshAccountDisplayName()
{
    const auto userId = mAccountViewModel ? mAccountViewModel->currentAccount() : std::nullopt;
    const auto account = userId ? mAccountViewModel->getAccount(*userId) : std::nullopt;
    mAccountDisplayName = account && account->displayName
        ? QString::fromStdString(*account->displayName).trimmed() : QString{};
}

bool MainWindowTitleBarController::isDisplayNameUpdatePending() const
{
    return !mDisplayNameUpdateRequestId.isEmpty();
}

void MainWindowTitleBarController::showDisplayNameEditor(QQuickWindow* parentWindow)
{
    const auto factory = getViewFactory();
    if (!factory || !parentWindow || mDisplayNameEditor || isDisplayNameUpdatePending())
    {
        return;
    }

    mDisplayNameEditor = factory->createQmlWindow(
        QStringLiteral("UIView/Account/qml/AccountDisplayNameDialog.qml"),
        {{QStringLiteral("controller"), QVariant::fromValue<QObject*>(this)}});
    if (mDisplayNameEditor)
    {
        mDisplayNameEditor->QObject::setParent(parentWindow);
        mDisplayNameEditor->setTransientParent(parentWindow);
        UIUtilities::WindowGeometry::centerOnParentWhenShown(mDisplayNameEditor.data(), parentWindow);
        mDisplayNameEditor->show();
    }
}

void MainWindowTitleBarController::updateDisplayName(const QString& displayName)
{
    if (isDisplayNameUpdatePending())
    {
        return;
    }
    if (!mAccountViewModel)
    {
        emit displayNameUpdateFinished(false);
        return;
    }

    const auto name = displayName.trimmed();
    mDisplayNameUpdateRequestId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    emit displayNameUpdatePendingChanged();
    mAccountViewModel->updateCurrentDisplayName(name.isEmpty() ? std::nullopt : std::optional{name.toStdString()},
        mDisplayNameUpdateRequestId.toStdString());
}

void MainWindowTitleBarController::onDisplayNameUpdateFinished(const QString& requestId, bool updated)
{
    if (mDisplayNameUpdateRequestId.isEmpty() || mDisplayNameUpdateRequestId != requestId)
    {
        return;
    }

    if (updated)
    {
        refreshAccountDisplayName();
        emit elementUpdated();
    }
    mDisplayNameUpdateRequestId.clear();
    emit displayNameUpdatePendingChanged();
    if (updated && mDisplayNameEditor)
    {
        mDisplayNameEditor->close();
    }
    emit displayNameUpdateFinished(updated);
}

QString MainWindowTitleBarController::getAccountDisplayName() const
{
    return mAccountDisplayName;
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
