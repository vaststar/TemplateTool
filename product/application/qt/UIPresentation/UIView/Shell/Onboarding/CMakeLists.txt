UIViewAppendBuildInputs(
    SOURCES
        include/Onboarding/OnboardingController.h
        src/OnboardingController.cpp
    QML_ALIAS_PREFIX Onboarding
    QML_FILES
        qml/OnboardingView.qml
    PRIVATE_INCLUDE_DIRS
        include
        include/Onboarding
    PRIVATE_DEPENDENCIES
        AccountViewModelApi
)
