#pragma once

#include <QMetaType>
#include <QObject>
#include <QString>
#include <UIViewModelSignalBridge/UIViewModelSignalBridgeExport.h>
#include <commonhead/viewmodels/AccountViewModel/IAccountViewModel.h>

Q_DECLARE_METATYPE(commonHead::viewModels::AccountAutoLoginEvent)
Q_DECLARE_METATYPE(commonHead::viewModels::AccountLoginResult)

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

    void onLoginFinished(const std::string& requestId, commonHead::viewModels::AccountLoginResult result) override
    {
        emit signals_onLoginFinished(QString::fromStdString(requestId), result);
    }

    void onDisplayNameUpdateFinished(const std::string& requestId, bool updated) override
    {
        emit signals_onDisplayNameUpdateFinished(QString::fromStdString(requestId), updated);
    }

signals:
    void signals_onAccountChanged();
    void signals_onAutoLoginEvent(commonHead::viewModels::AccountAutoLoginEvent event);
    void signals_onLoginFinished(const QString& requestId, commonHead::viewModels::AccountLoginResult result);
    void signals_onDisplayNameUpdateFinished(const QString& requestId, bool updated);
};

} // namespace UIViewModelSignalBridge
