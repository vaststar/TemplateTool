#include "MiniAppInstanceController.h"

#include <utility>

#include <QThread>

#include <AppContext/AppContext.h>
#include <commonhead/viewmodels/ViewModelFactory/IViewModelFactory.h>
#include <commonhead/viewmodels/MiniAppRuntimeViewModel/IMiniAppRuntimeViewModel.h>

#include <UIViewModelSignalBridge/emitters/MiniAppRuntimeViewModelEmitter.h>

#include "LoggerDefine.h"

namespace MiniAppsPage {

MiniAppInstanceController::MiniAppInstanceController(QString appId, QObject* parent)
    : UIViewController(parent)
    , mEmitter(new UIViewModelSignalBridge::MiniAppRuntimeViewModelEmitter, [](auto* emitter) {
        if (emitter->thread() == QThread::currentThread())
        {
            delete emitter;
        }
        else
        {
            emitter->deleteLater();
        }
    })
    , mAppId(std::move(appId))
{
    UIVIEW_LOG_DEBUG("MiniAppInstanceController constructed, address: " << this
                     << ", appId: " << mAppId.toStdString());
}

MiniAppInstanceController::~MiniAppInstanceController()
{
    UIVIEW_LOG_DEBUG("MiniAppInstanceController destroying, address: " << this
                     << ", appId: " << mAppId.toStdString());
    stop();
}

void MiniAppInstanceController::stop()
{
    if (mViewModel)
    {
        mViewModel->stop();
    }
}

std::uintptr_t MiniAppInstanceController::nativeHostHandle() const
{
    return mViewModel ? mViewModel->nativeHostHandle() : 0;
}

bool MiniAppInstanceController::isRuntimeCurrent() const
{
    return mViewModel && mViewModel->isRuntimeCurrent();
}

void MiniAppInstanceController::init()
{
    auto ctx = getAppContext();
    if (!ctx)
    {
        UIVIEW_LOG_WARN("MiniAppInstanceController::init appContext is null, id="
                        << mAppId.toStdString());
        return;
    }

    // The view model owns the agent and resolves package/permissions from the id.
    mViewModel = getViewModelFactory()->createMiniAppRuntimeViewModelInstance();
    if (!mViewModel)
    {
        UIVIEW_LOG_WARN("MiniAppInstanceController::init failed to create view model, id="
                        << mAppId.toStdString());
        return;
    }

    // Relay the runtime's load events as this controller's own signals so the
    // host window can observe them without touching the emitter.
    using Emitter = UIViewModelSignalBridge::MiniAppRuntimeViewModelEmitter;
    QObject::connect(mEmitter.get(), &Emitter::signals_onLoadFinished, this, [this](bool success) {
        if (isRuntimeCurrent())
        {
            emit loadFinished(success);
        }
    }, Qt::QueuedConnection);
    QObject::connect(mEmitter.get(), &Emitter::signals_onLoadFailed, this, [this](int code, const QString& message) {
        if (isRuntimeCurrent())
        {
            emit loadFailed(code, message);
        }
    }, Qt::QueuedConnection);
    QObject::connect(mEmitter.get(), &Emitter::signals_onRuntimeInvalidated, this, [this] {
        if (!isRuntimeCurrent())
        {
            emit runtimeInvalidated();
        }
    }, Qt::QueuedConnection);

    // Register before start() so we do not miss lifecycle events fired during
    // initialization.
    mViewModel->registerCallback(mEmitter);
    mViewModel->initViewModel();
    // Start first: the runtime only exposes its native web-view window after start().
    mViewModel->start(mAppId.toStdString());
    if (!isRuntimeCurrent())
    {
        emit runtimeInvalidated();
        return;
    }
    UIVIEW_LOG_INFO("MiniAppInstanceController runtime started, id=" << mAppId.toStdString());

    emit runtimeStarted();
}

} // namespace MiniAppsPage
