#include "UIEvents/UIAccountSessionEvents.h"

QEvent::Type UIStartupSessionFinishedEvent::eventType()
{
    static const auto type = static_cast<QEvent::Type>(QEvent::registerEventType());
    return type;
}

UIStartupSessionFinishedEvent::UIStartupSessionFinishedEvent(commonHead::viewModels::UserDataOpenResult outcome)
    : UIManager::UIEvent<UIStartupSessionFinishedEvent>(eventType())
    , result(outcome)
{
}

QEvent::Type UIUserSessionOpenedEvent::eventType()
{
    static const auto type = static_cast<QEvent::Type>(QEvent::registerEventType());
    return type;
}

UIUserSessionOpenedEvent::UIUserSessionOpenedEvent()
    : UIManager::UIEvent<UIUserSessionOpenedEvent>(eventType())
{
}

QEvent::Type UIUserSessionCloseRequestedEvent::eventType()
{
    static const auto type = static_cast<QEvent::Type>(QEvent::registerEventType());
    return type;
}

UIUserSessionCloseRequestedEvent::UIUserSessionCloseRequestedEvent()
    : UIManager::UIEvent<UIUserSessionCloseRequestedEvent>(eventType())
{
}

QEvent::Type UIUserSessionCloseFinishedEvent::eventType()
{
    static const auto type = static_cast<QEvent::Type>(QEvent::registerEventType());
    return type;
}

UIUserSessionCloseFinishedEvent::UIUserSessionCloseFinishedEvent(Result outcome)
    : UIManager::UIEvent<UIUserSessionCloseFinishedEvent>(eventType())
    , result(outcome)
{
}

QEvent::Type UIRemoteSignInRequestedEvent::eventType()
{
    static const auto type = static_cast<QEvent::Type>(QEvent::registerEventType());
    return type;
}

UIRemoteSignInRequestedEvent::UIRemoteSignInRequestedEvent()
    : UIManager::UIEvent<UIRemoteSignInRequestedEvent>(eventType())
{
}
