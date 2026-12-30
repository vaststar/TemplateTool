#pragma once

#include <memory>

#include <QMetaType>
#include <QObject>
#include <UIViewModelSignalBridge/UIViewModelSignalBridgeExport.h>
#include <commonhead/viewmodels/AccountViewModel/IAccountViewModel.h>

Q_DECLARE_METATYPE(commonHead::viewModels::AccountSessionChange)
Q_DECLARE_METATYPE(commonHead::viewModels::AccountSignInKind)
Q_DECLARE_METATYPE(commonHead::viewModels::AccountSignInResult)
Q_DECLARE_METATYPE(commonHead::viewModels::AccountSignOutResult)

namespace UIViewModelSignalBridge {

class UIViewModelSignalBridge_EXPORT AccountViewModelEmitter
    : public QObject
    , public commonHead::viewModels::IAccountViewModelCallback
{
    Q_OBJECT

public:
    explicit AccountViewModelEmitter(QObject* parent = nullptr) : QObject(parent) {}

    [[nodiscard]] static std::shared_ptr<AccountViewModelEmitter> create()
    {
        return std::shared_ptr<AccountViewModelEmitter>(
            new AccountViewModelEmitter, [](AccountViewModelEmitter* emitter) { emitter->deleteLater(); });
    }

    void onStartupSignInStarted() override
    {
        emit startupSignInStarted();
    }

    void onSignInFinished(commonHead::viewModels::AccountSignInKind kind,
                          const commonHead::viewModels::AccountSignInResult& result) override
    {
        emit signInFinished(kind, result);
    }

    void onSignOutFinished(commonHead::viewModels::AccountSignOutResult result) override
    {
        emit signOutFinished(result);
    }

    void onAccountSessionChanged(commonHead::viewModels::AccountSessionChange change) override
    {
        emit accountSessionChanged(change);
    }

signals:
    void startupSignInStarted();
    void signInFinished(commonHead::viewModels::AccountSignInKind kind, commonHead::viewModels::AccountSignInResult result);
    void signOutFinished(commonHead::viewModels::AccountSignOutResult result);
    void accountSessionChanged(commonHead::viewModels::AccountSessionChange change);
};

} // namespace UIViewModelSignalBridge
