#pragma once

#include <memory>

#include <QMetaType>
#include <QObject>
#include <UIViewModelSignalBridge/UIViewModelSignalBridgeExport.h>
#include <commonhead/viewmodels/AccountViewModel/IAccountViewModel.h>

Q_DECLARE_METATYPE(commonHead::viewModels::UserDataOpenResult)
Q_DECLARE_METATYPE(commonHead::viewModels::RemoteSignInResult)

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

    void onUserSessionChanged() override
    {
        emit signals_onUserSessionChanged();
    }

signals:
    void signals_onUserSessionChanged();
    void signals_onRemoteSignInFinished(commonHead::viewModels::RemoteSignInResult result);
    void signals_onUserDataOpenFinished(commonHead::viewModels::UserDataOpenResult result);
};

} // namespace UIViewModelSignalBridge
