#pragma once

#include <utility>

#include <UIEventBus/UIEvent.h>
#include <commonhead/viewmodels/AccountViewModel/IAccountViewModel.h>

class UIOnboardingFeedbackEvent final : public UIManager::UIEvent<UIOnboardingFeedbackEvent>
{
public:
    enum class Target { Startup, Welcome };

    UIOnboardingFeedbackEvent(Target recipient, commonHead::viewModels::AccountSignInResult outcome)
        : UIManager::UIEvent<UIOnboardingFeedbackEvent>(eventType())
        , target(recipient)
        , result(std::move(outcome))
    {
    }

    static QEvent::Type eventType()
    {
        static const auto type = static_cast<QEvent::Type>(QEvent::registerEventType());
        return type;
    }

    const Target target;
    const commonHead::viewModels::AccountSignInResult result;
};
