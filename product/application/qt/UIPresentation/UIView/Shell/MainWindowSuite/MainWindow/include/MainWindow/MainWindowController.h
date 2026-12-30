#pragma once

#include <memory>

#include <QString>
#include <QObject>
#include <QRect>
#include <QWindow>
#include <QtQml>

#include <UIViewCore/UIViewController.h>
#include "MainWindow/MainWindowContentPageRegistry.h"

class AppUpgradeController;

namespace commonHead::viewModels {
    class IMainWindowViewModel;
}

namespace UIViewModelSignalBridge{
    class MainWindowViewModelEmitter;
}

class MainWindowController : public UIViewController
{
    Q_OBJECT
    Q_PROPERTY(QString title READ getTitle NOTIFY titleChanged)
    Q_PROPERTY(bool visible READ isVisible NOTIFY visibleChanged)
    Q_PROPERTY(MainWindowContentPageRegistry* pageRegistry READ pageRegistry CONSTANT)
    QML_ELEMENT
public:
    MainWindowController(QObject* parent = nullptr);
    ~MainWindowController();

    QString getTitle() const;
    bool isVisible() const;

    Q_INVOKABLE void componentCompleted();
    Q_INVOKABLE void onWindowClosing();
    Q_INVOKABLE void requestRemoteSignIn();
    Q_INVOKABLE void requestCloseUserSession();
    Q_INVOKABLE bool startSystemResize(QWindow *window, int edges);
    Q_INVOKABLE bool applyNativeCaption(QWindow* window);

    // Returns the geometry fitted into the available screen area; QML applies it.
    Q_INVOKABLE QRect fitToScreen(int x, int y, int width, int height) const;

    MainWindowContentPageRegistry* pageRegistry() const;
signals:
    void titleChanged();
    void visibleChanged();
    void activateWindow();
    void hideWindow();
    void showWindow();
    void minimizeWindow();
    void sessionCloseFinished(const QString& message);
    // Emitted on screen config change; QML re-fits via fitToScreen().
    void screenChanged();
public slots:
    void openCamera();
    void activateMainWindow();
    void packLogs();
    void onLogsPackComplete(bool success, const QString& archivePath);
protected:
    void init() override;
    void onSetupController(UIViewController* controller) override;
    bool event(QEvent* event) override;
private:
    void createUpgradeController();
    void showAboutDialog();
    void quitApplication();
private:
    std::shared_ptr<commonHead::viewModels::IMainWindowViewModel> mMainViewModel;
    std::shared_ptr<UIViewModelSignalBridge::MainWindowViewModelEmitter> mMainViewModelEmitter;
    AppUpgradeController* m_upgradeController = nullptr;
    MainWindowContentPageRegistry* m_pageRegistry = nullptr;
    bool mClosed = false;
};
