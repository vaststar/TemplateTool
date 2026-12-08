#include <QAbstractItemModel>
#include <QGuiApplication>
#include <QMetaMethod>
#include <QPointer>
#include <QQuickItem>
#include <QQuickView>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QtTest/qtestmouse.h>

#include <appVersion.h>
#include <sqlite3.h>
#include <ucf/utilities/FilePathUtils/FilePathUtils.h>
#include <ucf/utilities/SystemUtils/SystemUtils.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string_view>

#include <Main/Main.h>

namespace {
using ucf::utilities::FilePathUtils;
using ucf::utilities::SystemUtils;

const auto kProfileA = QStringLiteral("11111111-1111-4111-8111-111111111111");
const auto kProfileB = QStringLiteral("22222222-2222-4222-8222-222222222222");
const auto kUnnamedProfile = QStringLiteral("33333333-3333-4333-8333-333333333333");
const auto kSharedDisplayName = QStringLiteral("Shared display name");
const auto kProfileBDisplayName = QStringLiteral("Profile <b>B</b>");
enum class Scenario { Logout, NoRememberedAccount, RestoreFailure };

std::atomic<int> rememberedAccountReads{0};
Scenario scenario = Scenario::Logout;
bool testPassed = false;

void require(bool condition, const char* message)
{
    if (!condition)
    {
        throw std::runtime_error(message);
    }
}

std::filesystem::path dataRoot()
{
    return SystemUtils::getBaseStorageDir() / AppInfo::APP_STORAGE_NAME / "app_data";
}

void executeOnSharedDatabase(const QByteArray& sql)
{
    const auto path = dataRoot() / "shared" / "shared_database.db";
    sqlite3* handle = nullptr;
    const int opened = sqlite3_open(FilePathUtils::utf8FromPath(path).c_str(), &handle);
    const std::unique_ptr<sqlite3, decltype(&sqlite3_close)> database(handle, &sqlite3_close);
    require(opened == SQLITE_OK, "Could not open the test shared database");
    if (sqlite3_exec(database.get(), sql.constData(), nullptr, nullptr, nullptr) != SQLITE_OK)
    {
        throw std::runtime_error(sqlite3_errmsg(database.get()));
    }
}

int traceRememberedAccountRead(unsigned int, void*, void* statement, void*)
{
    const auto* text = sqlite3_sql(static_cast<sqlite3_stmt*>(statement));
    const std::string_view sql = text ? text : "";
    if (sql.starts_with("SELECT ") && sql.find(" FROM RememberedAccount ") != std::string_view::npos)
    {
        ++rememberedAccountReads;
    }
    return 0;
}

int installRememberedAccountReadTrace(sqlite3* database, char**, const sqlite3_api_routines*)
{
    return sqlite3_trace_v2(database, SQLITE_TRACE_STMT, traceRememberedAccountRead, nullptr);
}

bool hasUserDatabase(const QString& profile)
{
    return std::filesystem::exists(dataRoot() / "users" / profile.toStdString() / "user.db");
}

QQuickWindow* visibleWindow(QStringView name)
{
    for (auto* window : QGuiApplication::topLevelWindows())
    {
        if (window->isVisible() && window->objectName() == name)
        {
            return qobject_cast<QQuickWindow*>(window);
        }
    }
    return nullptr;
}

template<typename Predicate>
QQuickItem* findVisualItem(QQuickItem* item, const Predicate& predicate)
{
    if (predicate(item))
    {
        return item;
    }
    for (auto* child : item->childItems())
    {
        if (auto* match = findVisualItem(child, predicate))
        {
            return match;
        }
    }
    return nullptr;
}

QQuickItem* namedItem(QQuickWindow* window, const QString& name)
{
    if (auto* item = window->findChild<QQuickItem*>(name))
    {
        return item;
    }
    return findVisualItem(window->contentItem(), [&](auto* item) { return item->objectName() == name; });
}

void click(QQuickItem* item)
{
    require(item && item->window() && item->isEnabled(), "Expected an enabled QML control");
    const auto pos = item->mapToScene(QPointF(item->width() / 2, item->height() / 2));
    QTest::mouseClick(item->window(), Qt::LeftButton, {}, pos.toPoint());
}

void verifyProfilePickerText(QQuickItem* picker, const QString& name)
{
    const auto findLabel = [&name](QQuickItem* root) {
        return root ? findVisualItem(root, [&name](auto* item) {
            return item->isVisible() && item->property("text").toString() == name;
        }) : nullptr;
    };
    const auto isPlainText = [&name](const QQuickItem* label) {
        bool hasTextFormat = false;
        return label && label->property("text").toString() == name
            && label->property("textFormat").toInt(&hasTextFormat) == Qt::PlainText && hasTextFormat;
    };
    const auto hasPlainTextToolTip = [&isPlainText](const QQuickItem* label) {
        return std::ranges::any_of(label->children(), [&isPlainText](const QObject* child) {
            return isPlainText(child->property("contentItem").value<QQuickItem*>());
        });
    };

    auto* selectedContent = picker->property("contentItem").value<QQuickItem*>();
    const auto* selectedLabel = findLabel(selectedContent);
    require(isPlainText(selectedLabel), "The selected profile label must render the literal name as plain text");
    require(hasPlainTextToolTip(selectedLabel), "The selected profile tooltip must render the literal name as plain text");

    auto* popup = picker->property("popup").value<QObject*>();
    require(popup && QMetaObject::invokeMethod(popup, "open"), "Could not open the local profile picker");
    QQuickItem* delegateLabel = nullptr;
    require(QTest::qWaitFor([&] {
        delegateLabel = findLabel(popup->property("contentItem").value<QQuickItem*>());
        return delegateLabel != nullptr;
    }, 5'000) && isPlainText(delegateLabel), "The profile menu delegate must render the literal name as plain text");
    require(hasPlainTextToolTip(delegateLabel), "The profile menu tooltip must render the literal name as plain text");
    require(QMetaObject::invokeMethod(popup, "close")
                && QTest::qWaitFor([popup] { return !popup->property("visible").toBool(); }, 5'000),
            "Could not close the local profile picker");
}

QQuickItem* openAccountMenu(QQuickWindow* main, const QString& expectedName)
{
    click(namedItem(main, QStringLiteral("accountAvatarButton")));
    auto* action = namedItem(main, QStringLiteral("signOutAction"));
    require(action && QTest::qWaitFor([action] { return action->isVisible() && action->width() > 0; }, 5'000),
            "The avatar did not show the sign-out action");
    const auto* displayName = namedItem(main, QStringLiteral("accountMenuDisplayName"));
    require(displayName && displayName->isVisible() && displayName->property("text").toString() == expectedName,
            "The avatar menu must display the current account");
    bool hasTextFormat = false;
    const int textFormat = displayName->property("textFormat").toInt(&hasTextFormat);
    require(hasTextFormat && textFormat == Qt::PlainText, "The avatar menu must render account names as plain text");
    return action;
}

void clickSignOut(QQuickWindow* main, const QString& expectedName)
{
    click(openAccountMenu(main, expectedName));
}

void verifyDisplayNameEditing(QQuickWindow* main)
{
    const auto clickAction = [](QQuickWindow* window, const QString& name) {
        QPointer action(namedItem(window, name));
        require(action && QTest::qWaitFor([action] {
            return action && action->isVisible() && action->isEnabled() && action->width() > 0 && action->height() > 0;
        }, 5'000), "The account editor action is unavailable");
        click(action);
    };
    const auto openEditor = [&](const QString& name) {
        openAccountMenu(main, name);
        clickAction(main, QStringLiteral("editAccountDisplayNameAction"));
        QPointer<QQuickWindow> editor;
        require(QTest::qWaitFor([&] {
            editor = main->findChild<QQuickWindow*>(QStringLiteral("accountDisplayNameEditor"));
            return editor && editor->isVisible();
        }, 5'000), "The account display name editor did not open as a window");
        require(editor->QObject::parent() == main && editor->transientParent() == main
                    && editor->modality() == Qt::WindowModal,
                "The editor must be window-modal to its owning main window");
        return editor;
    };
    const auto editorClosed = [main](const QPointer<QQuickWindow>& editor) {
        return QTest::qWaitFor([&] { return editor.isNull(); }, 5'000)
            && visibleWindow(u"MainWindow") == main;
    };
    const auto save = [&clickAction](QQuickWindow* editor) {
        clickAction(editor, QStringLiteral("saveAccountDisplayNameButton"));
    };

    auto editor = openEditor(kProfileBDisplayName);
    QPointer field(namedItem(editor, QStringLiteral("accountDisplayNameField")));
    require(field && field->property("text").toString() == kProfileBDisplayName
                && field->setProperty("text", QStringLiteral("Discard this change")),
            "The editor must start with B's saved display name");
    clickAction(editor, QStringLiteral("cancelAccountDisplayNameButton"));
    require(editorClosed(editor), "Cancelling must close only the editor");

    editor = openEditor(kProfileBDisplayName);
    field = namedItem(editor, QStringLiteral("accountDisplayNameField"));
    require(field && field->property("text").toString() == kProfileBDisplayName,
            "Cancelling must preserve B's saved display name");
    const auto newName = QStringLiteral("New display name for B");
    require(field->setProperty("text", newName), "Cannot enter a new display name");

    executeOnSharedDatabase(R"(
        CREATE TRIGGER RejectDisplayNameChange BEFORE UPDATE OF DisplayName ON LocalProfile
        BEGIN
            SELECT RAISE(ABORT, 'Injected display name update failure');
        END;
    )");
    save(editor);
    require(editor && editor->isVisible(), "The editor closed before showing the save failure");
    QPointer error(namedItem(editor, QStringLiteral("accountDisplayNameSaveError")));
    require(error && QTest::qWaitFor([error] {
        return error && error->isVisible() && !error->property("text").toString().isEmpty();
    }, 5'000), "The SQLite display name update failure must be shown in the editor");
    const auto* label = namedItem(main, QStringLiteral("accountMenuDisplayName"));
    require(editor && editor->isVisible() && field && field->property("text").toString() == newName
                && label && label->property("text").toString() == kProfileBDisplayName
                && visibleWindow(u"MainWindow") == main,
            "A failed display name update must retain the input and the previous account label");

    executeOnSharedDatabase("DROP TRIGGER RejectDisplayNameChange");
    save(editor);
    require(editorClosed(editor), "Retrying the display name update must close only the editor");

    editor = openEditor(newName);
    field = namedItem(editor, QStringLiteral("accountDisplayNameField"));
    require(field && field->property("text").toString() == newName
                && field->setProperty("text", QStringLiteral("   ")),
            "Could not clear B's updated display name");
    save(editor);
    require(editorClosed(editor), "Clearing the display name must close only the editor");
    openAccountMenu(main, QCoreApplication::translate("MainWindowTitleBar", "Local account"));
    QTest::keyClick(main, Qt::Key_Escape);
    qInfo("Display name editing preserved the failed input, retried, and cleared the name");
}

bool showsOnboardingProgress(QQuickWindow* window, const char* message)
{
    const auto* spinner = namedItem(window, QStringLiteral("onboardingBusyIndicator"));
    const auto* status = namedItem(window, QStringLiteral("onboardingStatusText"));
    const auto* picker = namedItem(window, QStringLiteral("localProfilePicker"));
    return spinner && spinner->isVisible() && spinner->property("running").toBool()
        && status && status->isVisible()
        && status->property("text").toString() == QCoreApplication::translate("OnboardingView", message)
        && picker && !picker->isVisible();
}

class OnboardingShowObserver final : public QObject
{
public:
    using QObject::QObject;

    void watchLogout(QQuickWindow* main, QObject* previewSlot = nullptr)
    {
        mMain = main;
        mPreviewSlot = previewSlot;
    }

    QPointer<QQuickWindow> firstWindow;
    int shown = 0;
    bool firstShowChecking = false;
    bool startupSigningIn = false;
    bool reusedWindow = true;
    bool manualBeforeMainClose = false;
    bool gridCleared = false;

private:
    bool eventFilter(QObject* object, QEvent* event) override
    {
        auto* window = qobject_cast<QQuickWindow*>(object);
        if (event->type() == QEvent::Show && window && window->objectName() == u"OnboardingWindow")
        {
            const auto* controller = window->property("controller").value<QObject*>();
            if (!controller)
            {
                return false;
            }
            const bool manual = controller->property("loginRequired").toBool();
            if (++shown == 1)
            {
                firstWindow = window;
                firstShowChecking = !manual && !controller->property("signInStarted").toBool()
                    && showsOnboardingProgress(window, "Checking sign-in status…");
                const auto* metaObject = controller->metaObject();
                const int signal = metaObject->indexOfSignal("loginStageChanged()");
                if (signal >= 0)
                {
                    QMetaObject::connect(controller, metaObject->method(signal), this, [this, window, controller] {
                        if (controller->property("signInStarted").toBool())
                        {
                            startupSigningIn = startupSigningIn || showsOnboardingProgress(window, "Signing in…");
                        }
                    }, Qt::DirectConnection);
                }
            }
            else
            {
                reusedWindow = reusedWindow && firstWindow == window;
                manualBeforeMainClose = mMain && mMain->isVisible() && manual;
                gridCleared = mPreviewSlot && mPreviewSlot->property("currentNodeId").toString().isEmpty();
            }
        }
        return false;
    }

    QPointer<QQuickWindow> mMain;
    QPointer<QObject> mPreviewSlot;
};

void runLogoutScenario(OnboardingShowObserver& onboardingOrder)
{
    require(QTest::qWaitFor([] { return visibleWindow(u"MainWindow") && !visibleWindow(u"OnboardingWindow"); }, 8'000),
            "Remembered profile A did not reach MainWindow");
    QPointer mainA(visibleWindow(u"MainWindow"));
    const auto onboarding = onboardingOrder.firstWindow;
    require(onboardingOrder.shown == 1 && onboarding && !onboarding->isVisible(),
            "A's auto-login must hide the original Onboarding window");
    require(onboardingOrder.firstShowChecking && onboardingOrder.startupSigningIn,
            "Startup must show checking and signing-in text with a running spinner before opening MainWindow");
    auto* onboardingController = onboarding->property("controller").value<QObject*>();
    require(onboardingController && onboardingController->property("signInStarted").toBool() && rememberedAccountReads.load() == 1,
            "A's initial Onboarding check must start exactly one remembered account read");
    require(hasUserDatabase(kProfileA) && !hasUserDatabase(kProfileB),
            "Startup must open only A's database");

    QObject* home = nullptr;
    require(QTest::qWaitFor([&] {
        return findVisualItem(mainA->contentItem(), [&](auto* item) {
            auto* controller = item->property("controller").template value<QObject*>();
            if (controller && controller->metaObject()->indexOfMethod("openCameraMonitor()") >= 0)
            {
                home = controller;
                return true;
            }
            return false;
        });
    }, 5'000) && QMetaObject::invokeMethod(home, "openCameraMonitor"), "Could not open the real Camera Monitor");
    QObject* directory = nullptr;
    QPointer<QQuickWindow> monitor;
    require(QTest::qWaitFor([&] {
        for (auto* window : QGuiApplication::topLevelWindows())
        {
            auto* controller = window->property("controller").value<QObject*>();
            if (controller && !controller->property("directoryToken").toString().isEmpty())
            {
                monitor = qobject_cast<QQuickWindow*>(window);
                directory = controller;
                return !monitor.isNull();
            }
        }
        return false;
    }, 5'000), "A's camera directory did not load");

    // Use an absent local device. The production preview views can open and close without hardware.
    const QVariantMap fields{{QStringLiteral("displayName"), QStringLiteral("Account A camera")},
                             {QStringLiteral("index"), 1048}};
    require(QMetaObject::invokeMethod(directory, "addCamera", Q_ARG(QString, QString{}), Q_ARG(QVariantMap, fields)),
            "Could not add a camera to the A directory");
    auto* tree = directory->property("cameraTreeModel").value<QAbstractItemModel*>();
    require(tree && QTest::qWaitFor([tree] { return tree->rowCount() == 1; }, 5'000), "Camera row did not load");
    const int idRole = tree->roleNames().key(QByteArrayLiteral("id"), -1);
    const auto camera = tree->index(0, 0).data(idRole).toString();
    const auto token = directory->property("directoryToken").toString();
    auto* slot = findVisualItem(monitor->contentItem(), [](auto* item) {
        return item->metaObject()->indexOfMethod("assignCamera(QVariant,QVariant)") >= 0;
    });
    QVariant assigned;
    require(!camera.isEmpty() && slot && QMetaObject::invokeMethod(slot, "assignCamera",
                Q_RETURN_ARG(QVariant, assigned), Q_ARG(QVariant, QVariant(camera)), Q_ARG(QVariant, QVariant(token)))
            && assigned.toBool(), "Could not start A's grid preview");
    require(QMetaObject::invokeMethod(directory, "openCameraWindow", Q_ARG(QString, camera), Q_ARG(QString, token)),
            "Could not request A's standalone preview");
    QPointer<QQuickView> preview;
    for (auto* window : QGuiApplication::topLevelWindows())
    {
        if (auto* view = qobject_cast<QQuickView*>(window); view && view->isVisible())
        {
            preview = view;
            break;
        }
    }
    require(preview && slot->property("currentNodeId").toString() == camera, "A's previews did not open");

    onboardingOrder.watchLogout(mainA, slot);
    executeOnSharedDatabase(R"(
        CREATE TRIGGER RejectLogout BEFORE DELETE ON RememberedAccount
        BEGIN SELECT RAISE(ABORT, 'test logout failure'); END;
    )");
    clickSignOut(mainA, kSharedDisplayName);
    require(mainA && mainA->isVisible(), "Failed logout navigated away from A");
    auto* error = mainA->findChild<QObject*>(QStringLiteral("signOutError"));
    require(error && QTest::qWaitFor([error] { return error->property("visible").toBool(); }, 5'000),
            "A real SQLite logout failure did not show a retryable error");
    require(onboardingOrder.shown == 1 && onboarding && !onboarding->isVisible()
                && mainA->isVisible() && preview && preview->isVisible(),
            "Failed logout navigated away or closed A's preview");
    require(QMetaObject::invokeMethod(error, "close"), "Could not dismiss the logout error");
    require(QTest::qWaitFor([error] { return !error->property("visible").toBool(); }, 5'000),
            "Logout error did not close");
    executeOnSharedDatabase("DROP TRIGGER RejectLogout");
    qInfo("SQLite logout failure kept A's main window and preview open");

    clickSignOut(mainA, kSharedDisplayName);
    require(QTest::qWaitFor([&] {
        return visibleWindow(u"OnboardingWindow") && mainA.isNull() && monitor.isNull() && preview.isNull();
    }, 5'000), "Successful retry did not close A's main window, monitor and preview");
    require(onboardingOrder.shown == 2 && onboardingOrder.reusedWindow && onboardingOrder.manualBeforeMainClose
                && onboarding == visibleWindow(u"OnboardingWindow"),
            "The original Onboarding must show in manual mode before A's main window closes");
    require(!onboardingController->property("signInStarted").toBool(), "Reopened Onboarding must show the manual form");
    require(onboardingOrder.gridCleared, "A's grid preview was not cleared before window handoff");
    require(!visibleWindow(u"MainWindow") && !hasUserDatabase(kProfileB),
            "Logout activated another account automatically");
    qInfo("Successful logout showed manual Onboarding first and closed A's previews");

    require(QMetaObject::invokeMethod(onboardingController, "login",
                Q_ARG(QString, QStringLiteral("eeeeeeee-eeee-4eee-8eee-eeeeeeeeeeee")), Q_ARG(bool, false))
                && onboardingController->property("signInStarted").toBool() && !visibleWindow(u"MainWindow"),
            "Manual login must wait for its completion event");
    require(QTest::qWaitFor([&] {
        return onboardingController->property("loginRequired").toBool()
            && !onboardingController->property("message").toString().isEmpty();
    }, 5'000) && !visibleWindow(u"MainWindow"), "Failed manual login must return to the same form");

    auto* picker = namedItem(onboarding, QStringLiteral("localProfilePicker"));
    require(picker && picker->property("count").toInt() == 3, "The account picker must list all three profiles");
    picker->setProperty("currentIndex", 0);
    require(picker->property("currentText").toString() == kSharedDisplayName
                && picker->property("currentValue").toString() == kProfileA,
            "A must display its name and keep its UUID as the selection value");
    picker->setProperty("currentIndex", 2);
    require(picker->property("currentText").toString() == kUnnamedProfile
                && picker->property("currentValue").toString() == kUnnamedProfile,
            "An unnamed account must display its UUID");
    picker->setProperty("currentIndex", 1);
    require(picker->property("currentText").toString() == kSharedDisplayName
                && picker->property("currentValue").toString() == kProfileB,
            "B must share A's display name but keep its own UUID");
    executeOnSharedDatabase(QStringLiteral("UPDATE LocalProfile SET DisplayName = '%1' WHERE UserId = '%2'")
        .arg(kProfileBDisplayName, kProfileB).toUtf8());
    auto* remember = namedItem(onboarding, QStringLiteral("rememberLocalProfileCheckBox"));
    require(remember && !remember->property("checked").toBool(), "Remember must start unchecked");
    click(remember);
    require(remember->property("checked").toBool(), "Could not check Remember for B");
    click(namedItem(onboarding, QStringLiteral("localLoginButton")));
    require(QTest::qWaitFor([] { return visibleWindow(u"MainWindow") && !visibleWindow(u"OnboardingWindow"); }, 5'000)
                && hasUserDatabase(kProfileB),
            "Manual login did not open a new main window with B's database");
    require(onboarding && !onboarding->isVisible(), "B's login must hide the same Onboarding window");
    const auto windows = QGuiApplication::topLevelWindows();
    require(std::ranges::none_of(windows, [](auto* window) {
        return window->isVisible() && qobject_cast<QQuickWindow*>(window)
            && window->objectName() != u"MainWindow";
    }), "B's login reopened an auxiliary window");
    qInfo("B signed in manually and A's previews stayed closed");

    QPointer mainB(visibleWindow(u"MainWindow"));
    onboardingOrder.watchLogout(mainB);
    clickSignOut(mainB, kProfileBDisplayName);
    require(QTest::qWaitFor([&] { return mainB.isNull() && visibleWindow(u"OnboardingWindow"); }, 5'000)
                && onboardingOrder.shown == 3 && onboardingOrder.reusedWindow && onboardingOrder.manualBeforeMainClose,
            "A second logout must re-show the same manual Onboarding");
    require(picker->property("currentValue").toString() == kProfileA && !remember->property("checked").toBool(),
            "Reopening Onboarding must reset the previous selection and Remember checkbox");

    const auto clickProfileAction = [onboarding](const QString& name) {
        auto* action = namedItem(onboarding, name);
        require(action && action->isVisible(), "Expected a visible profile creation button");
        auto* row = action->parentItem();
        // Update the form and its button row before mapping the new button geometry.
        row->parentItem()->ensurePolished();
        row->ensurePolished();
        click(action);
    };
    const auto openProfileEditor = [&] {
        clickProfileAction(QStringLiteral("createLocalProfileButton"));
        auto* field = namedItem(onboarding, QStringLiteral("profileDisplayNameField"));
        require(field && field->isVisible() && field->property("text").toString().isEmpty(),
                "Profile creation must start with an empty display name");
        return field;
    };
    const auto waitForCreatedProfile = [&](int count) {
        QString profileId;
        require(QTest::qWaitFor([&] {
            profileId = onboardingController->property("preferredProfileId").toString();
            return !profileId.isEmpty() && picker->property("count").toInt() == count
                && picker->property("currentValue").toString() == profileId;
        }, 5'000), "The newly created profile must be selected by UUID");
        require(visibleWindow(u"OnboardingWindow") == onboarding && !visibleWindow(u"MainWindow")
                    && !hasUserDatabase(profileId),
                "Creating a profile must leave it signed out with no user database");
        return profileId;
    };

    auto* cancelledField = openProfileEditor();
    cancelledField->setProperty("text", QStringLiteral("Discard this name"));
    clickProfileAction(QStringLiteral("cancelCreateProfileButton"));
    require(!cancelledField->isVisible() && picker->property("count").toInt() == 3
                && picker->property("currentValue").toString() == kProfileA,
            "Cancelling creation must preserve the profiles and selection");

    openProfileEditor()->setProperty("text", QStringLiteral("   "));
    clickProfileAction(QStringLiteral("confirmCreateProfileButton"));
    const auto blankProfile = waitForCreatedProfile(4);
    require(picker->property("currentText").toString() == blankProfile && blankProfile != kUnnamedProfile,
            "Whitespace-only input must create a new unnamed profile with a UUID label");

    const auto nameWithSpaces = QStringLiteral("  %1  ").arg(kSharedDisplayName);
    QPointer nameField(openProfileEditor());
    nameField->setProperty("text", nameWithSpaces);
    executeOnSharedDatabase(R"(
        CREATE TRIGGER RejectProfileCreation BEFORE INSERT ON LocalProfile
        BEGIN
            SELECT RAISE(ABORT, 'Injected profile creation failure');
        END;
    )");
    clickProfileAction(QStringLiteral("confirmCreateProfileButton"));
    require(nameField && nameField->isVisible() && nameField->property("text").toString() == nameWithSpaces
                && !onboardingController->property("message").toString().isEmpty()
                && picker->property("count").toInt() == 4 && picker->property("currentValue").toString() == blankProfile,
            "A failed profile creation must retain the input and previous selection for retry");
    executeOnSharedDatabase(R"(
        DROP TRIGGER RejectProfileCreation;
        CREATE TRIGGER RequireTrimmedDisplayName BEFORE INSERT ON LocalProfile
        WHEN NEW.DisplayName IS NOT NULL AND NEW.DisplayName != trim(NEW.DisplayName)
        BEGIN
            SELECT RAISE(ABORT, 'Display name must be trimmed before storage');
        END;
    )");
    clickProfileAction(QStringLiteral("confirmCreateProfileButton"));
    const auto namedProfile = waitForCreatedProfile(5);
    require(namedProfile != kProfileA && namedProfile != kProfileB && namedProfile != blankProfile
                && picker->property("currentText").toString() == kSharedDisplayName,
            "Creating a display name must trim whitespace and select the new UUID even when names match");

    const auto profiles = onboardingController->property("profiles").toList();
    const auto profileB = std::ranges::find_if(profiles, [](const QVariant& row) {
        return row.toMap().value(QStringLiteral("userId")).toString() == kProfileB;
    });
    require(profileB != profiles.end()
                && picker->setProperty("currentIndex", static_cast<int>(profileB - profiles.begin()))
                && picker->property("currentValue").toString() == kProfileB,
            "Could not select B by UUID after profile creation");
    verifyProfilePickerText(picker, kProfileBDisplayName);
    require(picker->property("currentValue").toString() == kProfileB,
            "Inspecting the profile labels must preserve B's selection");
    click(namedItem(onboarding, QStringLiteral("localLoginButton")));
    require(QTest::qWaitFor([] { return visibleWindow(u"MainWindow") && !visibleWindow(u"OnboardingWindow"); }, 5'000),
            "B could not sign in again after the second logout");
    verifyDisplayNameEditing(visibleWindow(u"MainWindow"));
    qInfo("A second logout reused Onboarding and reset the form");

    testPassed = true;
    QTimer::singleShot(2'000, [] {
        qCritical("Closing B's main window did not quit the app");
        QCoreApplication::exit(1);
    });
    require(visibleWindow(u"MainWindow")->close(), "Could not close B's main window");
}

void runStartupFallback(const OnboardingShowObserver& onboardingOrder)
{
    QQuickWindow* onboarding = nullptr;
    require(QTest::qWaitFor([&] {
        onboarding = visibleWindow(u"OnboardingWindow");
        const auto* picker = onboarding ? namedItem(onboarding, QStringLiteral("localProfilePicker")) : nullptr;
        const auto* signIn = onboarding ? namedItem(onboarding, QStringLiteral("localLoginButton")) : nullptr;
        return picker && picker->isVisible() && signIn && signIn->isVisible() && signIn->isEnabled();
    }, 8'000), "The startup fallback did not show the manual sign-in form");
    require(onboarding == onboardingOrder.firstWindow && onboardingOrder.shown == 1
                && onboardingOrder.firstShowChecking && !visibleWindow(u"MainWindow"),
            "The startup fallback must reuse Onboarding without opening MainWindow");

    const auto* spinner = namedItem(onboarding, QStringLiteral("onboardingBusyIndicator"));
    const auto* status = namedItem(onboarding, QStringLiteral("onboardingStatusText"));
    require(spinner && !spinner->isVisible() && !spinner->property("running").toBool()
                && status && !status->isVisible(),
            "The manual sign-in form must hide and stop the startup spinner");

    const bool restoreFailed = scenario == Scenario::RestoreFailure;
    require(onboardingOrder.startupSigningIn == restoreFailed,
            "Only a remembered account should show the signing-in state");
    const auto* controller = onboarding->property("controller").value<QObject*>();
    const auto failureMessage = QCoreApplication::translate("OnboardingController", "Automatic sign-in failed. Sign in to continue.");
    require(controller && controller->property("message").toString() == (restoreFailed ? failureMessage : QString{}),
            "Only a failed restore should have an automatic sign-in error");
    const auto* errorLabel = findVisualItem(onboarding->contentItem(), [&failureMessage](auto* item) {
        return item->isVisible() && item->property("text").toString() == failureMessage;
    });
    require((errorLabel != nullptr) == restoreFailed, "Only a failed restore should display the error in the form");
    require(!hasUserDatabase(kProfileA) && !hasUserDatabase(kProfileB),
            "Startup fallback must leave the user databases unopened");

    testPassed = true;
    require(onboarding->close(), "Could not close the manual sign-in window");
}

void runWhenApplicationStarts()
{
    auto* app = QCoreApplication::instance();
    auto* observer = new OnboardingShowObserver(app);
    app->installEventFilter(observer);
    QTimer::singleShot(0, observer, [observer] {
        try
        {
            if (scenario == Scenario::Logout)
            {
                runLogoutScenario(*observer);
            }
            else
            {
                runStartupFallback(*observer);
            }
        }
        catch (const std::exception& error)
        {
            qCritical("%s", error.what());
            QCoreApplication::exit(1);
        }
    });
}
}

Q_COREAPP_STARTUP_FUNCTION(runWhenApplicationStarts)

int main(int argc, char* argv[])
{
    try
    {
        const QTemporaryDir storage;
        require(storage.isValid(), "Could not create isolated storage");
        const auto root = storage.path().toLocal8Bit();
        for (const char* variable : {"HOME", "CFFIXED_USER_HOME", "LOCALAPPDATA", "XDG_DATA_HOME",
                                    "XDG_CACHE_HOME", "TMPDIR", "TEMP", "TMP"})
        {
            require(qputenv(variable, root), "Could not isolate app storage");
        }
        qputenv("QT_QPA_PLATFORM", "offscreen");
        qputenv("QT_QUICK_BACKEND", "software");

        std::filesystem::create_directories(dataRoot() / "shared");
        executeOnSharedDatabase(QStringLiteral(R"(
            CREATE TABLE LocalProfile (UserId TEXT PRIMARY KEY NOT NULL, AutoLoginAllowed INTEGER NOT NULL DEFAULT 0,
                DisplayName TEXT, Username TEXT);
            CREATE TABLE RememberedAccount (Slot TEXT PRIMARY KEY NOT NULL, UserId TEXT NOT NULL, AutoLoginEnabled INTEGER NOT NULL);
            INSERT INTO LocalProfile (UserId, AutoLoginAllowed, DisplayName, Username)
                VALUES ('%1', 1, '%4', 'account-a'), ('%2', 0, '%4', NULL), ('%3', 0, NULL, NULL);
            INSERT INTO RememberedAccount VALUES ('last', '%1', 1);
        )").arg(kProfileA, kProfileB, kUnnamedProfile, kSharedDisplayName).toUtf8());

        const auto mode = qgetenv("TT_ONBOARDING_TEST_SCENARIO");
        if (mode == "no-remembered-account")
        {
            scenario = Scenario::NoRememberedAccount;
            executeOnSharedDatabase("DELETE FROM RememberedAccount");
        }
        else if (mode == "restore-failure")
        {
            scenario = Scenario::RestoreFailure;
            executeOnSharedDatabase("UPDATE LocalProfile SET AutoLoginAllowed = 0"
                                    " WHERE UserId = (SELECT UserId FROM RememberedAccount WHERE Slot = 'last')");
        }
        else
        {
            require(mode.isEmpty(), "Unknown Onboarding test scenario");
        }

        // Watch the production SQLite connection, including work that drains during application shutdown.
        const auto installTrace = reinterpret_cast<void (*)()>(installRememberedAccountReadTrace);
        require(sqlite3_auto_extension(installTrace) == SQLITE_OK, "Could not observe remembered account reads");
        const int result = Main{}.runMain(argc, argv);
        sqlite3_cancel_auto_extension(installTrace);
        require(testPassed && result == 0, "The production app did not finish the Onboarding scenario");
        require(rememberedAccountReads.load() == 1, "Reopening Onboarding ran another automatic sign-in query");
        qInfo("Only the initial Onboarding setup queried the remembered account");
        return 0;
    }
    catch (const std::exception& error)
    {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
