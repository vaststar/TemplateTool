#include <QApplication>
#include <QHostAddress>
#include <QOperatingSystemVersion>
#include <QPointer>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>
#include <QUuid>
#include <QVariant>
#include <QWidget>

#include <appVersion.h>
#include <commonhead/viewmodels/SideBarViewModel/SideBarModel.h>
#include <sqlite3.h>
#include <ucf/utilities/FilePathUtils/FilePathUtils.h>
#include <ucf/utilities/SystemUtils/SystemUtils.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <memory>
#include <stdexcept>

#include <Main/Main.h>

namespace {

using ucf::utilities::FilePathUtils;
using ucf::utilities::SystemUtils;

const auto kAppId = QStringLiteral("test.account-isolation");
const auto kAppName = QStringLiteral("Account Isolation Test");
const auto kDataA = QUuid::createUuid().toString(QUuid::WithoutBraces);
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

std::filesystem::path packageRoot()
{
    return dataRoot() / "shared" / "mini_app" / "packages" / kAppId.toStdString();
}

void writePackageFile(const char* name, const QByteArray& data)
{
    std::ofstream file(packageRoot() / name, std::ios::binary);
    require(static_cast<bool>(file.write(data.constData(), data.size())), "Cannot write test mini-app");
}

void executeSql(const std::filesystem::path& path, const QByteArray& sql)
{
    std::filesystem::create_directories(path.parent_path());
    sqlite3* handle = nullptr;
    const int result = sqlite3_open(FilePathUtils::utf8FromPath(path).c_str(), &handle);
    const std::unique_ptr<sqlite3, decltype(&sqlite3_close)> database(handle, &sqlite3_close);
    require(result == SQLITE_OK, "Cannot open test SQLite");
    require(sqlite3_exec(database.get(), sql.constData(), nullptr, nullptr, nullptr) == SQLITE_OK,
            "Cannot seed test user data");
}

std::filesystem::path startupDatabase()
{
    return dataRoot() / "shared" / "shared_database.db";
}

void seedRegisteredAccount()
{
    executeSql(startupDatabase(), QStringLiteral(
        "CREATE TABLE AccountStartup(Slot INTEGER PRIMARY KEY, LastAccountId TEXT);"
        "INSERT INTO AccountStartup VALUES(1, '%1');").arg(kDataA).toUtf8());
    executeSql(dataRoot() / "users" / kDataA.toStdString() / "data.db", QStringLiteral(
        "CREATE TABLE Account(AccountId TEXT PRIMARY KEY NOT NULL, DisplayName TEXT NOT NULL, RefreshToken TEXT);"
        "INSERT INTO Account VALUES('%1', 'Account A', 'test-refresh');").arg(kDataA).toUtf8());
}

class StorageProbe
{
public:
    StorageProbe()
    {
        QObject::connect(&mServer, &QTcpServer::newConnection, &mServer, [this] {
            while (auto* socket = mServer.nextPendingConnection())
            {
                const auto read = [this, socket] {
                    if (!socket->peek(socket->bytesAvailable()).contains("\r\n\r\n"))
                    {
                        return;
                    }
                    socket->disconnect(SIGNAL(readyRead()), socket, nullptr);
                    const auto request = socket->readAll().split('\n').front().split(' ');
                    if (request.size() >= 2)
                    {
                        handleRequest(*socket, QUrl::fromEncoded(request[1]));
                    }
                };
                QObject::connect(socket, &QTcpSocket::readyRead, socket, read);
                QObject::connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
                read();
            }
        });
        require(mServer.listen(QHostAddress::LocalHost), "Cannot listen on an isolated loopback HTTP port");
    }

    quint16 port() const { return mServer.serverPort(); }

    void begin(QByteArray marker = {})
    {
        mMarker = std::move(marker);
        reports.clear();
    }

    QList<QUrlQuery> reports;
    bool stallNextLoad = false;
    bool loadWasStalled = false;
    QPointer<QTcpSocket> stalledSocket;

    void releaseLoad()
    {
        if (stalledSocket && stalledSocket->state() == QAbstractSocket::ConnectedState)
        {
            writeResponse(*stalledSocket, document());
        }
    }

private:
    QByteArray document() const
    {
        return QByteArrayLiteral(R"(<meta charset="utf-8"><script>
            const cookie = document.cookie;
            const data = localStorage.getItem('account') || '';
            const marker = '%1';
            if (marker) {
                document.cookie = 'profile=' + marker + '; Max-Age=86400; Path=/; SameSite=Lax';
                localStorage.setItem('account', marker);
            }
            fetch('/report?cookie=' + encodeURIComponent(cookie) + '&data=' + encodeURIComponent(data));
        </script>)").replace("%1", mMarker);
    }

    static void writeResponse(QTcpSocket& socket, const QByteArray& body)
    {
        socket.write("HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\n"
                     "Cache-Control: no-store\r\nConnection: close\r\nContent-Length: "
                     + QByteArray::number(body.size()) + "\r\n\r\n" + body);
        socket.disconnectFromHost();
    }

    void handleRequest(QTcpSocket& socket, const QUrl& url)
    {
        if (url.path() == u"/report")
        {
            reports.append(QUrlQuery(url));
            writeResponse(socket, {});
        }
        else if (url.path() == u"/probe" && stallNextLoad)
        {
            stallNextLoad = false;
            loadWasStalled = true;
            stalledSocket = &socket;
        }
        else
        {
            writeResponse(socket, url.path() == u"/probe" ? document() : QByteArray{});
        }
    }

    QTcpServer mServer;
    QByteArray mMarker;
};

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

QWidget* miniAppWindow()
{
    for (auto* window : QApplication::topLevelWidgets())
    {
        if (window->windowTitle() == kAppName && window->isVisible())
        {
            return window;
        }
    }
    return nullptr;
}

template <typename Predicate>
QQuickItem* findItem(QQuickItem* current, const Predicate& predicate)
{
    if (predicate(current))
    {
        return current;
    }
    for (auto* child : current->childItems())
    {
        if (auto* found = findItem(child, predicate))
        {
            return found;
        }
    }
    return nullptr;
}

QQuickItem* namedItem(QQuickWindow& window, const QString& name)
{
    if (auto* item = window.findChild<QQuickItem*>(name))
    {
        return item;
    }
    return findItem(window.contentItem(), [&](auto* item) { return item->objectName() == name; });
}

QObject* findController(QQuickWindow& window, const char* method)
{
    QObject* controller = nullptr;
    findItem(window.contentItem(), [&](auto* item) {
        auto* candidate = item->property("controller").template value<QObject*>();
        if (candidate && candidate->metaObject()->indexOfMethod(method) >= 0)
        {
            controller = candidate;
        }
        return controller != nullptr;
    });
    return controller;
}

void click(QQuickItem* item)
{
    require(item && item->window() && item->isEnabled(), "Expected an enabled Qt control");
    const auto point = item->mapToScene(QPointF(item->width() / 2, item->height() / 2));
    QTest::mouseClick(item->window(), Qt::LeftButton, {}, point.toPoint());
}

void launchMiniApp(QQuickWindow& main)
{
    using commonHead::viewModels::model::PageId;
    auto* sidebar = findController(main, "navigateTo(int)");
    require(sidebar && QMetaObject::invokeMethod(sidebar, "navigateTo", static_cast<int>(PageId::MiniApps)),
            "Cannot navigate to the mini-app page");
    QObject* miniApps = nullptr;
    require(QTest::qWaitFor([&] { return (miniApps = findController(main, "launchMiniApp(QString)")); }, 5'000),
            "Cannot find the mini-app page controller");
    require(QMetaObject::invokeMethod(miniApps, "launchMiniApp", kAppId), "Cannot request the installed mini-app");
    require(QTest::qWaitFor([] { return miniAppWindow(); }, 5'000), "The mini-app window did not open");
}

void closeSession(QQuickWindow& main, QWidget* miniApp)
{
    require(miniApp && miniApp->isVisible(), "Expected a running mini-app before logout");
    QPointer oldMain(&main);
    QPointer oldMiniApp(miniApp);
    click(namedItem(main, QStringLiteral("accountAvatarButton")));
    auto* action = namedItem(main, QStringLiteral("closeSessionAction"));
    require(action && QTest::qWaitFor([action] { return action->isVisible(); }, 5'000), "Sign out is unavailable");
    click(action);
    require(QTest::qWaitFor([&] { return oldMain.isNull() && oldMiniApp.isNull() && visibleWindow(u"OnboardingWindow"); },
                           5'000),
            "Logout did not close the mini-app and return to Onboarding");
}

QQuickWindow& enterGuest()
{
    auto* onboarding = visibleWindow(u"OnboardingWindow");
    require(onboarding, "Cannot find Onboarding");
    click(namedItem(*onboarding, QStringLiteral("enterGuestButton")));
    require(QTest::qWaitFor([] { return visibleWindow(u"MainWindow") && !visibleWindow(u"OnboardingWindow"); }, 8'000),
            "Guest entry did not reach MainWindow");
    return *visibleWindow(u"MainWindow");
}

void expectStorage(const StorageProbe& server, const QString& marker)
{
    require(QTest::qWaitFor([&] { return server.reports.size() == 1; }, 12'000),
            "The mini-app did not send its storage report");
    const auto& report = server.reports.front();
    const auto cookie = marker.isEmpty() ? QString{} : QStringLiteral("profile=") + marker;
    require(report.queryItemValue(QStringLiteral("cookie")) == cookie, "Wrong account's cookie in the mini-app");
    require(report.queryItemValue(QStringLiteral("data")) == marker, "Wrong account's localStorage in the mini-app");
}

void runScenario()
{
    StorageProbe server;
    writePackageFile("index.html", QByteArrayLiteral("<script>location.replace('http://127.0.0.1:%1/probe')</script>")
                                        .replace("%1", QByteArray::number(server.port())));
    require(QTest::qWaitFor([] { return visibleWindow(u"MainWindow") && !visibleWindow(u"OnboardingWindow"); }, 8'000),
            "Remembered A did not reach MainWindow");

    auto& firstMain = *visibleWindow(u"MainWindow");
    server.begin("A");
    launchMiniApp(firstMain);
    expectStorage(server, {});
    qInfo("A started with empty Cookie and localStorage and wrote its markers");
    QPointer loadedWindow(miniAppWindow());
    require(loadedWindow && loadedWindow->close(), "Cannot close the completed mini-app");
    require(QTest::qWaitFor([&] { return loadedWindow.isNull(); }, 5'000), "Completed mini-app still exists");
    server.begin();
    launchMiniApp(firstMain);
    expectStorage(server, QStringLiteral("A"));
    closeSession(firstMain, miniAppWindow());

    auto& guest = enterGuest();
    server.begin("Guest");
    launchMiniApp(guest);
    expectStorage(server, {});
    qInfo("Guest ran the same package with an empty Cookie and localStorage");
    closeSession(guest, miniAppWindow());

    auto& resumedGuest = enterGuest();
    server.begin();
    launchMiniApp(resumedGuest);
    expectStorage(server, QStringLiteral("Guest"));
    qInfo("Guest re-entry restored its own Cookie and localStorage");
    loadedWindow = miniAppWindow();
    require(loadedWindow && loadedWindow->close(), "Cannot close the completed mini-app");
    require(QTest::qWaitFor([&] { return loadedWindow.isNull(); }, 5'000), "Completed mini-app still exists");
    server.begin();
    server.stallNextLoad = true;
    launchMiniApp(resumedGuest);
    require(QTest::qWaitFor([&] { return server.loadWasStalled; }, 12'000), "Mini-app did not reach the stalled load");
    closeSession(resumedGuest, miniAppWindow());
    server.releaseLoad();
    QTest::qWait(350);
    require(!miniAppWindow() && server.reports.empty(), "The stale load ran after logout");
    qInfo("Logout closed the loading mini-app and discarded the unfinished load");

    testPassed = true;
    visibleWindow(u"OnboardingWindow")->close();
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
    if (QOperatingSystemVersion::current().majorVersion() < 14)
    {
        qInfo("Persistent WKWebView profiles require macOS 14");
        return 77;
    }
    try
    {
        const QTemporaryDir storage(QStringLiteral("/private/tmp/tt-miniapp-test-XXXXXX"));
        require(storage.isValid(), "Cannot create isolated app storage");
        const auto home = storage.path().toLocal8Bit();
        for (const char* variable : {"HOME", "CFFIXED_USER_HOME", "TMPDIR", "TEMP", "TMP"})
        {
            require(qputenv(variable, home), "Cannot configure isolated app storage");
        }
        qputenv("QT_QPA_PLATFORM", "cocoa");
        std::filesystem::create_directories(packageRoot());
        writePackageFile("manifest.json",
                         R"({"id":"test.account-isolation","name":"Account Isolation Test","version":"1","entry":"index.html"})");
        writePackageFile("index.html", "<title>Account isolation test</title>");
        qputenv("TEMPLATETOOL_SERVER_URL", "https://localhost:1");
        qputenv("NO_PROXY", "localhost,127.0.0.1");
        qputenv("no_proxy", "localhost,127.0.0.1");
        seedRegisteredAccount();

        require(Main{}.runMain(argc, argv) == 0 && testPassed,
                "The production app did not finish the mini-app isolation test");
        return 0;
    }
    catch (const std::exception& error)
    {
        qCritical("%s", error.what());
        return 1;
    }
}
