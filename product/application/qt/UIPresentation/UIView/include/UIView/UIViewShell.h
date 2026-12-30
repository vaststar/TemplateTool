#pragma once

#include <memory>

#include <UIView/UIViewExport.h>
#include <UIViewCore/UIViewController.h>

namespace commonHead::viewModels {
class IAccountViewModel;
}

namespace UIViewModelSignalBridge {
class AccountViewModelEmitter;
}

class UIView_EXPORT UIViewShell final : public UIViewController
{
public:
    explicit UIViewShell(QObject* parent = nullptr);
    ~UIViewShell() override;

protected:
    void init() override;
    bool event(QEvent* event) override;

private:
    enum class OnboardingEntry { Startup, Welcome, GuestSignIn };

    bool showOnboarding(OnboardingEntry entry);
    void showMainWindow();

    std::shared_ptr<commonHead::viewModels::IAccountViewModel> mAccountViewModel;
    std::shared_ptr<UIViewModelSignalBridge::AccountViewModelEmitter> mAccountEmitter;
    bool mStartupProgressShown = false;
    bool mMainWindowOpen = false;
};
