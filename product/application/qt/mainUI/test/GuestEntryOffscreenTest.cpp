#include <QAbstractItemModel>
#include <QQuickView>
#include <QGuiApplication>
#include <QPointer>
#include <QQuickItem>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QtTest/qtestmouse.h>

#include <appVersion.h>
#include <sqlite3.h>
#include <ucf/utilities/FilePathUtils/FilePathUtils.h>
#include <ucf/utilities/SystemUtils/SystemUtils.h>

#include <cstdio>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string_view>

#include <Main/Main.h>

namespace {
using ucf::utilities::FilePathUtils;
using ucf::utilities::SystemUtils;


const auto seedDataId = QStringLiteral("11111111-1111-4111-8111-111111111111");
bool passed = false;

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

void executeSql(const std::filesystem::path& path, const QByteArray& sql)
{
    std::filesystem::create_directories(path.parent_path());
    sqlite3* handle = nullptr;
    const auto opened = sqlite3_open(FilePathUtils::utf8FromPath(path).c_str(), &handle);
    const std::unique_ptr<sqlite3, decltype(&sqlite3_close)> db(handle, &sqlite3_close);
    require(opened == SQLITE_OK, "Could not open test SQLite");
    require(sqlite3_exec(db.get(), sql.constData(), nullptr, nullptr, nullptr) == SQLITE_OK,
            "Could not seed test SQLite");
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


std::filesystem::path guestDataDirectory()
{
    const auto parent = dataRoot() / "users";
    require(std::filesystem::is_directory(parent), "Missing guest data root");
    std::filesystem::directory_iterator entries(parent);
    require(entries != std::filesystem::directory_iterator{}, "Missing guest folder");
    const auto path = entries->path();
    require(++entries == std::filesystem::directory_iterator{}, "More than one guest folder was created");
    require(std::filesystem::is_regular_file(path / "data.db"), "Missing guest database");
    return path;
}

void enterGuest()
{
    QQuickItem* action = nullptr;
    require(QTest::qWaitFor([&] {
        if (auto* onboarding = visibleWindow(u"OnboardingWindow"))
        {
            action = namedItem(onboarding, QStringLiteral("enterGuestButton"));
            return action && action->isVisible() && action->isEnabled();
        }
        return false;
    }, 8'000), "Guest entry was unavailable");
    click(action);
}

void waitForMain()
{
    require(QTest::qWaitFor([] {
        return visibleWindow(u"MainWindow") && !visibleWindow(u"OnboardingWindow");
    }, 8'000), "Main window did not open");
}


void openCameraPreviews(QQuickWindow* main, QPointer<QQuickWindow>& monitor, QPointer<QQuickView>& preview)
{
    QObject* home = nullptr;
    require(QTest::qWaitFor([&] {
        return findVisualItem(main->contentItem(), [&](auto* item) {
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
    }, 5'000), "Guest camera directory did not load");

    // Use an absent local device. The production preview views can open and close without hardware.
    const QVariantMap fields{{QStringLiteral("displayName"), QStringLiteral("Guest camera")},
                             {QStringLiteral("index"), 1048}};
    require(QMetaObject::invokeMethod(directory, "addCamera", Q_ARG(QString, QString{}), Q_ARG(QVariantMap, fields)),
            "Could not add a camera to the guest directory");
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
            && assigned.toBool(), "Could not start Guest grid preview");
    require(QMetaObject::invokeMethod(directory, "openCameraWindow", Q_ARG(QString, camera), Q_ARG(QString, token)),
            "Could not request Guest standalone preview");
    for (auto* window : QGuiApplication::topLevelWindows())
    {
        if (auto* view = qobject_cast<QQuickView*>(window); view && view->isVisible())
        {
            preview = view;
            break;
        }
    }
    require(preview && slot->property("currentNodeId").toString() == camera, "Guest previews did not open");
}

void runScenario()
{
    const auto mode = qgetenv("TT_GUEST_TEST_SCENARIO");
    if (mode != "restore")
    {
        require(QTest::qWaitFor([] { return visibleWindow(u"OnboardingWindow"); }, 8'000),
                "Welcome screen did not open");
        require(!visibleWindow(u"MainWindow"), "Main window opened before guest entry");
        require(!std::filesystem::exists(dataRoot() / "users"), "Startup created a guest database");
        auto* welcome = visibleWindow(u"OnboardingWindow");
        for (const auto& action : {QStringLiteral("showRemoteRegisterButton"), QStringLiteral("showRemoteSignInButton")})
        {
            require(QTest::qWaitFor([&] {
                const auto* button = namedItem(welcome, action);
                return button && button->isVisible();
            }, 5'000), "The remote account entry did not appear");
            click(namedItem(welcome, action));
            require(QTest::qWaitFor([&] {
                const auto* field = namedItem(welcome, QStringLiteral("remotePasswordField"));
                return field && field->isVisible() && field->property("text").toString().isEmpty();
            }, 5'000), "The remote form did not open with an empty password");
            click(namedItem(welcome, QStringLiteral("remoteFormBackButton")));
        }
        enterGuest();
    }
    waitForMain();
    const auto data = guestDataDirectory();
    if (mode == "restore")
    {
        require(data.filename() == seedDataId.toStdString(), "The restored data ID changed");
    }

    auto* main = visibleWindow(u"MainWindow");
    QPointer<QQuickWindow> monitor;
    QPointer<QQuickView> preview;
    if (mode == "restore")
    {
        openCameraPreviews(main, monitor, preview);
    }
    if (mode.isEmpty())
    {
        click(namedItem(main, QStringLiteral("accountAvatarButton")));
        const auto* name = namedItem(main, QStringLiteral("accountMenuName"));
        require(name && name->property("text").toString() == QCoreApplication::translate("MainWindowTitleBar", "Guest"),
                "The avatar menu did not show the guest identity");
        auto* signIn = namedItem(main, QStringLiteral("remoteSignInAction"));
        require(signIn && QTest::qWaitFor([&] { return signIn->isVisible(); }, 5'000),
                "Remote sign-in was unavailable from the guest session");
        click(signIn);
        require(QTest::qWaitFor([&] {
            return visibleWindow(u"OnboardingWindow") && visibleWindow(u"MainWindow") == main;
        }, 5'000), "Opening sign-in closed the guest session");
        QPointer<QQuickWindow> welcome = visibleWindow(u"OnboardingWindow");
        welcome->close();
        require(QTest::qWaitFor([&] { return welcome.isNull(); }, 5'000),
                "Closing sign-in retained the welcome window");
        waitForMain();
        require(visibleWindow(u"MainWindow") == main && guestDataDirectory() == data,
                "Closing sign-in changed the active guest session");

        click(namedItem(main, QStringLiteral("accountAvatarButton")));
        signIn = namedItem(main, QStringLiteral("remoteSignInAction"));
        require(signIn && QTest::qWaitFor([&] { return signIn->isVisible(); }, 5'000),
                "Remote sign-in was unavailable after closing the window");
        click(signIn);
        require(QTest::qWaitFor([] { return visibleWindow(u"OnboardingWindow"); }, 5'000),
                "Closing sign-in prevented opening a new welcome window");
        welcome = visibleWindow(u"OnboardingWindow");
        click(namedItem(welcome.data(), QStringLiteral("remoteFormBackButton")));
        click(namedItem(welcome.data(), QStringLiteral("returnToActiveSessionButton")));
        require(QTest::qWaitFor([&] { return welcome.isNull(); }, 5'000),
                "Returning to the guest session retained the welcome window");
        waitForMain();
        require(visibleWindow(u"MainWindow") == main && guestDataDirectory() == data,
                "Returning from sign-in replaced the guest session");
    }
    click(namedItem(main, QStringLiteral("accountAvatarButton")));
    auto* close = namedItem(main, QStringLiteral("closeSessionAction"));
    require(close && QTest::qWaitFor([close] { return close->isVisible() && close->width() > 0; }, 5'000),
            "Exit guest action was unavailable");
    click(close);
    require(QTest::qWaitFor([] {
        return visibleWindow(u"OnboardingWindow") && !visibleWindow(u"MainWindow");
    }, 8'000), "Returning to welcome did not close the main window");
    require(QTest::qWaitFor([&] { return preview.isNull() && monitor.isNull(); }, 5'000),
            "Returning to welcome did not close the camera windows");
    enterGuest();
    waitForMain();
    require(data == guestDataDirectory(), "Guest re-entry created a different data directory");
    passed = true;
    QCoreApplication::quit();
}

void runWhenApplicationStarts()
{
    QTimer::singleShot(0, [] {
        try
        {
            runScenario();
        }
        catch (const std::exception& error)
        {
            qCritical("%s", error.what());
            QCoreApplication::exit(1);
        }
    });
}

} // namespace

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

        const auto mode = qgetenv("TT_GUEST_TEST_SCENARIO");
        if (mode == "restore" || mode == "missing-data")
        {
            executeSql(dataRoot() / "shared" / "shared_database.db", QStringLiteral(
                "CREATE TABLE AccountStartup(Slot INTEGER PRIMARY KEY, GuestDataId TEXT, LastDataId TEXT, RefreshToken TEXT, GatewayOrigin TEXT);"
                "INSERT INTO AccountStartup VALUES(1, '%1', '%1', NULL, NULL);").arg(seedDataId).toUtf8());
            if (mode == "restore")
            {
                executeSql(dataRoot() / "users" / seedDataId.toStdString() / "data.db",
                           "CREATE TABLE TestMarker(id INTEGER);");
            }
        }
        const auto result = Main{}.runMain(argc, argv);
        require(passed && result == 0, "The application did not finish the guest scenario");
        return 0;
    }
    catch (const std::exception& error)
    {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
