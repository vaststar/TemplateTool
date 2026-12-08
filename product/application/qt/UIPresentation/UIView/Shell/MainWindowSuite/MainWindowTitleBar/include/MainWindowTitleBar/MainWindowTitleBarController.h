#pragma once

#include <memory>

#include <QObject>
#include <QPointer>
#include <QQuickWindow>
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
    Q_PROPERTY(QString accountDisplayName READ getAccountDisplayName NOTIFY elementUpdated)
    Q_PROPERTY(bool displayNameUpdatePending READ isDisplayNameUpdatePending NOTIFY displayNameUpdatePendingChanged)
    QML_ELEMENT
public:
    explicit MainWindowTitleBarController(QObject *parent = nullptr);
    ~MainWindowTitleBarController() override;
public:
    QString getTitle() const;
    bool isVisible() const;
    QColor getColor() const;
    QString getAccountDisplayName() const;
    bool isDisplayNameUpdatePending() const;
    Q_INVOKABLE void showDisplayNameEditor(QQuickWindow* parentWindow);
    Q_INVOKABLE void updateDisplayName(const QString& displayName);
signals:
    void elementUpdated();
    void displayNameUpdatePendingChanged();
    void displayNameUpdateFinished(bool updated);
protected:
    virtual void init() override;

private:
    void refreshAccountDisplayName();
    void onDisplayNameUpdateFinished(const QString& requestId, bool updated);

    std::shared_ptr<commonHead::viewModels::IAccountViewModel> mAccountViewModel;
    std::shared_ptr<UIViewModelSignalBridge::AccountViewModelEmitter> mAccountViewModelEmitter;
    QPointer<QQuickWindow> mDisplayNameEditor;
    QString mAccountDisplayName;
    QString mDisplayNameUpdateRequestId;
};
