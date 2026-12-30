#pragma once

#include <memory>

#include <QObject>
#include <QtQml>
#include <QColor>

#include <UIViewCore/UIViewController.h>

namespace commonHead::viewModels {
class IAccountViewModel;
}
namespace UIViewModelSignalBridge {
class AccountViewModelEmitter;
}

class MainWindowTitleBarController: public UIViewController
{
    Q_OBJECT
    Q_PROPERTY(QString title READ getTitle NOTIFY elementUpdated)
    Q_PROPERTY(bool visible READ isVisible NOTIFY elementUpdated)
    Q_PROPERTY(QColor color READ getColor NOTIFY elementUpdated)
    Q_PROPERTY(bool guestSession READ isGuestSession NOTIFY accountChanged)
    Q_PROPERTY(bool offlineSession READ isOfflineSession NOTIFY accountChanged)
    Q_PROPERTY(QString accountName READ accountName NOTIFY accountChanged)

    QML_ELEMENT
public:
    explicit MainWindowTitleBarController(QObject* parent = nullptr);
    ~MainWindowTitleBarController() override;

    QString getTitle() const;
    bool isVisible() const;
    QColor getColor() const;
    bool isGuestSession() const;
    bool isOfflineSession() const;
    QString accountName() const;

signals:
    void elementUpdated();
    void accountChanged();

protected:
    void init() override;

private:
    void refreshAccount();

    std::shared_ptr<commonHead::viewModels::IAccountViewModel> mAccountViewModel;
    std::shared_ptr<UIViewModelSignalBridge::AccountViewModelEmitter> mAccountViewModelEmitter;
    QString mAccountName;
    bool mGuestSession = false;
    bool mOfflineSession = false;
};
