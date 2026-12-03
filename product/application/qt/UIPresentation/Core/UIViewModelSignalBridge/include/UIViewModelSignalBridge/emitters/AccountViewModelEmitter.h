#pragma once

#include <QMetaType>
#include <QObject>
#include <UIViewModelSignalBridge/UIViewModelSignalBridgeExport.h>
#include <commonhead/viewmodels/AccountViewModel/IAccountViewModel.h>

Q_DECLARE_METATYPE(commonHead::viewModels::AccountAutoLoginEvent)

namespace UIViewModelSignalBridge {

class UIViewModelSignalBridge_EXPORT AccountViewModelEmitter
    : public QObject,
      public commonHead::viewModels::IAccountViewModelCallback
{
    Q_OBJECT

public:
    explicit AccountViewModelEmitter(QObject* parent = nullptr) : QObject(parent) {}

    void onAccountChanged() override
    {
        emit signals_onAccountChanged();
    }

    void onAutoLoginEvent(commonHead::viewModels::AccountAutoLoginEvent event) override
    {
        emit signals_onAutoLoginEvent(event);
    }

signals:
    void signals_onAccountChanged();
    void signals_onAutoLoginEvent(commonHead::viewModels::AccountAutoLoginEvent event);
};

} // namespace UIViewModelSignalBridge
