#include "CameraMonitorView/CameraMonitorViewController.h"

#include <utility>

#include <QQuickWindow>
#include <QUuid>

#include <commonhead/viewmodels/CameraDirectoryViewModel/ICameraDirectoryViewModel.h>
#include <commonhead/viewmodels/MediaCameraViewModel/CameraSource.h>
#include <commonhead/viewmodels/ViewModelFactory/IViewModelFactory.h>
#include <AppContext/AppContext.h>
#include <UIFabrication/IUIViewFactory.h>
#include <UIQmlUtilities/QmlWindowPropertyResolver.h>

#include "MediaCameraView/MediaCameraViewController.h"
#include "LoggerDefine.h"
#include "UIWindowUtilities/WindowGeometry.h"
#include <UIViewModelSignalBridge/emitters/CameraDirectoryViewModelEmitter.h>

namespace {
// QML resource paths used by this controller.
const QString kCameraEditDialogQml   = QStringLiteral("UIView/CameraMonitorView/qml/CameraEditDialog.qml");
const QString kCameraDeleteDialogQml = QStringLiteral("UIView/CameraMonitorView/qml/CameraDeleteDialog.qml");
const QString kMediaCameraViewQml    = QStringLiteral("UIView/MediaCameraView/qml/MediaCameraView.qml");
}

CameraMonitorViewController::CameraMonitorViewController(QObject* parent)
    : UIViewController(parent)
    , mCameraDirectoryEmitter(std::make_shared<UIViewModelSignalBridge::CameraDirectoryViewModelEmitter>())
    , mMonitorToken(QUuid::createUuid().toString(QUuid::WithoutBraces))
{
    UIVIEW_LOG_DEBUG("CameraMonitorViewController constructed, address: " << this);
}

CameraMonitorViewController::~CameraMonitorViewController()
{
    closeDirectoryWindows();
    UIVIEW_LOG_DEBUG("CameraMonitorViewController destroying, address: " << this);
}

QAbstractItemModel* CameraMonitorViewController::getCameraTreeModel() const  { return mCameraTreeModel; }
QString CameraMonitorViewController::getCurrentCameraId() const              { return mCurrentCameraId; }
QString CameraMonitorViewController::getCurrentCameraName() const            { return mCurrentCameraName; }
CameraMonitorViewController::LoadState CameraMonitorViewController::getLoadState() const { return mLoadState; }

QString CameraMonitorViewController::getDirectoryToken() const { return mDirectoryToken; }

bool CameraMonitorViewController::isCurrentDirectoryToken(const QString& token) const
{
    return !token.isEmpty() && token == mDirectoryToken && mLoadState == Ready &&
           mCameraDirectoryViewModel && mCameraDirectoryViewModel->isCameraDirectoryReady() &&
           mCameraDirectoryViewModel->getDirectoryGeneration() == mDirectoryGeneration;
}

QString CameraMonitorViewController::cameraNodeForDragData(const QString& data) const
{
    // A drag belongs to the monitor and directory that created it.
    const auto separator = data.indexOf(QLatin1Char('\n'));
    return separator >= 0 && isCurrentDirectoryToken(data.left(separator))
        ? data.mid(separator + 1) : QString{};
}

void CameraMonitorViewController::setDirectoryToken(const QString& token)
{
    if (mDirectoryToken != token)
    {
        mDirectoryToken = token;
        emit directoryTokenChanged();
    }
}

void CameraMonitorViewController::trackDirectoryWindow(QQuickWindow* window, MediaCameraViewController* preview)
{
    std::erase_if(mDirectoryWindows, [](const auto& entry) { return entry.window.isNull(); });
    mDirectoryWindows.push_back({window, preview});
}

void CameraMonitorViewController::closeDirectoryWindows()
{
    const auto windows = std::exchange(mDirectoryWindows, {});
    for (const auto& entry : windows)
    {
        if (entry.preview)
        {
            entry.preview->closeCamera();
        }
        if (entry.window)
        {
            entry.window->close();
        }
    }
}

void CameraMonitorViewController::setLoadState(LoadState s)
{
    if (mLoadState == s) return;
    mLoadState = s;
    emit loadStateChanged();
}

void CameraMonitorViewController::init()
{
    auto ctx = getAppContext();
    if (!ctx)
    {
        UIVIEW_LOG_WARN("no AppContext");
        setLoadState(Error);
        return;
    }

    mCameraDirectoryViewModel = getViewModelFactory()->createCameraDirectoryViewModelInstance();
    if (!mCameraDirectoryViewModel)
    {
        UIVIEW_LOG_ERROR("failed to create CameraDirectoryViewModel");
        setLoadState(Error);
        return;
    }

    // Create the tree model before QML binds to it.
    mCameraTreeModel = new CameraDirectoryItemModel(this);
    emit cameraTreeModelChanged();

    using Emitter = UIViewModelSignalBridge::CameraDirectoryViewModelEmitter;
    auto* e = mCameraDirectoryEmitter.get();
    QObject::connect(e, &Emitter::signals_onCameraDirectoryReady,       this, &CameraMonitorViewController::onCameraDirectoryReady);
    QObject::connect(e, &Emitter::signals_onCameraDirectoryInvalidated, this, &CameraMonitorViewController::onCameraDirectoryInvalidated);
    QObject::connect(e, &Emitter::signals_onCameraDirectoryLoadFailed,  this, &CameraMonitorViewController::onCameraDirectoryLoadFailed);
    QObject::connect(e, &Emitter::signals_onCurrentCameraChanged,       this, &CameraMonitorViewController::onCurrentCameraChanged);
    QObject::connect(e, &Emitter::signals_onCameraGroupsAdded,       this, &CameraMonitorViewController::onCameraGroupsAdded);
    QObject::connect(e, &Emitter::signals_onCameraGroupsUpdated,     this, &CameraMonitorViewController::onCameraGroupsUpdated);
    QObject::connect(e, &Emitter::signals_onCameraGroupsRemoved,     this, &CameraMonitorViewController::onCameraGroupsRemoved);
    QObject::connect(e, &Emitter::signals_onCamerasAdded,            this, &CameraMonitorViewController::onCamerasAdded);
    QObject::connect(e, &Emitter::signals_onCamerasUpdated,          this, &CameraMonitorViewController::onCamerasUpdated);
    QObject::connect(e, &Emitter::signals_onCamerasRemoved,          this, &CameraMonitorViewController::onCamerasRemoved);
    QObject::connect(e, &Emitter::signals_onCameraRelationsAdded,    this, &CameraMonitorViewController::onCameraRelationsAdded);
    QObject::connect(e, &Emitter::signals_onCameraRelationsUpdated,  this, &CameraMonitorViewController::onCameraRelationsUpdated);
    QObject::connect(e, &Emitter::signals_onCameraRelationsRemoved,  this, &CameraMonitorViewController::onCameraRelationsRemoved);

    mCameraDirectoryViewModel->registerCallback(mCameraDirectoryEmitter);
    mCameraDirectoryViewModel->initViewModel();

}

void CameraMonitorViewController::selectNode(const QString& nodeId)
{
    if (!isCurrentDirectoryToken(mDirectoryToken))
    {
        return;
    }
    mCameraDirectoryViewModel->selectCamera(nodeId.toStdString());
}

bool CameraMonitorViewController::canDropOnNode(const QString& srcId, const QString& targetParentId) const
{
    if (!isCurrentDirectoryToken(mDirectoryToken))
    {
        return false;
    }
    return mCameraDirectoryViewModel->canMoveCameraNode(srcId.toStdString(), targetParentId.toStdString());
}

void CameraMonitorViewController::moveCameraNode(const QString& srcId, const QString& targetParentId)
{
    if (!isCurrentDirectoryToken(mDirectoryToken))
    {
        return;
    }
    mHasPendingMove    = true;
    mPendingMoveParent = targetParentId;
    mCameraDirectoryViewModel->moveCameraNode(srcId.toStdString(), targetParentId.toStdString());
}

// ---- Context menu + CRUD ----

bool CameraMonitorViewController::canAddUnder(const QString& parentId, int nodeType) const
{
    if (!isCurrentDirectoryToken(mDirectoryToken))
    {
        return false;
    }
    using commonHead::viewModels::model::CameraDirectoryNodeType;
    const auto type = (nodeType == 1) ? CameraDirectoryNodeType::Camera : CameraDirectoryNodeType::Group;
    return mCameraDirectoryViewModel->canAddCameraNode(parentId.toStdString(), type);
}

bool CameraMonitorViewController::canRemove(const QString& nodeId) const
{
    if (!isCurrentDirectoryToken(mDirectoryToken))
    {
        return false;
    }
    return mCameraDirectoryViewModel->canRemoveCameraNode(nodeId.toStdString());
}

QString CameraMonitorViewController::nodeName(const QString& nodeId) const
{
    if (nodeId.isEmpty() || !mCameraDirectoryViewModel)
    {
        return {};
    }
    if (auto tree = mCameraDirectoryViewModel->getCameraTree())
    {
        if (auto node = tree->findNodeById(nodeId.toStdString()))
        {
            return QString::fromStdString(node->getNodeData().displayName);
        }
    }
    return {};
}

QVariantList CameraMonitorViewController::contextMenuModel(const QString& nodeId, int nodeType) const
{
    QVariantList items;
    const bool isRoot  = nodeId.isEmpty();
    const bool isGroup = (nodeType == 0);

    // New nodes may be created on blank space or under a group.
    if (isRoot || isGroup)
    {
        if (canAddUnder(nodeId, 0))
        {
            items.append(QVariantMap{{QStringLiteral("text"), tr("Add group")},
                                     {QStringLiteral("action"), QStringLiteral("add_group")}});
        }
        if (canAddUnder(nodeId, 1))
        {
            items.append(QVariantMap{{QStringLiteral("text"), tr("Add camera")},
                                     {QStringLiteral("action"), QStringLiteral("add_camera")}});
        }
    }
    if (!isRoot)
    {
        if (!items.isEmpty())
        {
            items.append(QVariantMap{{QStringLiteral("separator"), true}});
        }
        items.append(QVariantMap{{QStringLiteral("text"), tr("Rename")},
                                 {QStringLiteral("action"), QStringLiteral("edit")}});
        if (canRemove(nodeId))
        {
            items.append(QVariantMap{{QStringLiteral("text"), tr("Delete")},
                                     {QStringLiteral("action"), QStringLiteral("delete")}});
        }
    }
    return items;
}

void CameraMonitorViewController::handleContextAction(const QString& action, const QString& nodeId, int nodeType)
{
    if (!isCurrentDirectoryToken(mDirectoryToken))
    {
        return;
    }
    if (action == QLatin1String("add_group"))
    {
        openEditDialog(QStringLiteral("add_group"), nodeId, QString{}, 0, QString{});
    }
    else if (action == QLatin1String("add_camera"))
    {
        openEditDialog(QStringLiteral("add_camera"), nodeId, QString{}, 1, QString{});
    }
    else if (action == QLatin1String("edit"))
    {
        openEditDialog(QStringLiteral("edit"), QString{}, nodeId, nodeType, nodeName(nodeId));
    }
    else if (action == QLatin1String("delete"))
    {
        openDeleteDialog(nodeId);
    }
}

void CameraMonitorViewController::openEditDialog(const QString& mode, const QString& parentId,
                                                 const QString& editId, int nodeType, const QString& initialName)
{
    auto ctx = getAppContext();
    if (!ctx)
    {
        return;
    }
    const auto token = mDirectoryToken;
    auto win = getViewFactory()->createQmlWindow(
        kCameraEditDialogQml,
        {
            { QStringLiteral("controller"),  QVariant::fromValue<QObject*>(this) },
            { QStringLiteral("directoryToken"), token },
            { QStringLiteral("mode"),        mode },
            { QStringLiteral("parentId"),    parentId },
            { QStringLiteral("editId"),      editId },
            { QStringLiteral("nodeType"),    nodeType },
            { QStringLiteral("initialName"), initialName },
        });
    if (!win)
    {
        return;
    }
    if (!isCurrentDirectoryToken(token))
    {
        win->close();
        return;
    }
    trackDirectoryWindow(win);
    UIUtilities::WindowGeometry::centerOnParentWhenShown(win);
    win->show();
}

void CameraMonitorViewController::openDeleteDialog(const QString& nodeId)
{
    auto ctx = getAppContext();
    if (!ctx)
    {
        return;
    }
    const auto token = mDirectoryToken;
    auto win = getViewFactory()->createQmlWindow(
        kCameraDeleteDialogQml,
        {
            { QStringLiteral("controller"), QVariant::fromValue<QObject*>(this) },
            { QStringLiteral("directoryToken"), token },
            { QStringLiteral("targetId"),   nodeId },
        });
    if (!win)
    {
        return;
    }
    if (!isCurrentDirectoryToken(token))
    {
        win->close();
        return;
    }
    trackDirectoryWindow(win);
    UIUtilities::WindowGeometry::centerOnParentWhenShown(win);
    win->show();
}

void CameraMonitorViewController::addGroup(const QString& parentId, const QVariantMap& fields)
{
    if (!isCurrentDirectoryToken(mDirectoryToken))
    {
        return;
    }
    const QString name = fields.value(QStringLiteral("displayName")).toString().trimmed();
    if (name.isEmpty() || !canAddUnder(parentId, 0))
    {
        return;
    }
    const QString newId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    mPendingAddId     = newId;
    mPendingAddParent = parentId;
    mCameraDirectoryViewModel->addCameraGroup(newId.toStdString(), name.toStdString());
    if (!parentId.isEmpty())
    {
        mCameraDirectoryViewModel->addRelation(parentId.toStdString(), newId.toStdString());
    }
}

void CameraMonitorViewController::addCamera(const QString& parentId, const QVariantMap& fields)
{
    if (!isCurrentDirectoryToken(mDirectoryToken))
    {
        return;
    }
    const QString name = fields.value(QStringLiteral("displayName")).toString().trimmed();
    if (name.isEmpty() || !canAddUnder(parentId, 1))
    {
        return;
    }

    // Build the camera source from the (deliberately minimal) dialog fields.
    using commonHead::viewModels::model::CameraSource;
    using commonHead::viewModels::model::LocalCameraSource;
    using commonHead::viewModels::model::NetworkCameraSource;
    CameraSource source;
    if (fields.value(QStringLiteral("sourceKind")).toString() == QLatin1String("network"))
    {
        NetworkCameraSource net;
        net.url = fields.value(QStringLiteral("url")).toString().trimmed().toStdString();
        source  = net;
    }
    else
    {
        LocalCameraSource local;
        local.index = fields.value(QStringLiteral("index"), 0).toInt();
        source      = local;
    }

    const QString newId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    mPendingAddId     = newId;
    mPendingAddParent = parentId;
    mCameraDirectoryViewModel->addCamera(newId.toStdString(), name.toStdString(), source);
    if (!parentId.isEmpty())
    {
        mCameraDirectoryViewModel->addRelation(parentId.toStdString(), newId.toStdString());
    }
}

void CameraMonitorViewController::updateNode(const QString& nodeId, const QVariantMap& fields)
{
    if (!isCurrentDirectoryToken(mDirectoryToken) || nodeId.isEmpty())
    {
        return;
    }
    const QString name = fields.value(QStringLiteral("displayName")).toString().trimmed();
    if (name.isEmpty())
    {
        return;
    }
    auto tree = mCameraDirectoryViewModel->getCameraTree();
    if (!tree)
    {
        return;
    }
    auto node = tree->findNodeById(nodeId.toStdString());
    if (!node)
    {
        return;
    }
    using commonHead::viewModels::model::CameraDirectoryNodeType;
    if (node->getNodeData().type == CameraDirectoryNodeType::Group)
    {
        mCameraDirectoryViewModel->updateCameraGroup(nodeId.toStdString(), name.toStdString());
    }
    else
    {
        // Rename only: keep the existing source intact.
        auto srcOpt = mCameraDirectoryViewModel->getCameraSource(nodeId.toStdString());
        if (!srcOpt)
        {
            return;
        }
        mCameraDirectoryViewModel->updateCamera(nodeId.toStdString(), name.toStdString(), *srcOpt);
    }
}

void CameraMonitorViewController::removeNode(const QString& nodeId)
{
    if (!isCurrentDirectoryToken(mDirectoryToken) || nodeId.isEmpty())
    {
        return;
    }
    auto tree = mCameraDirectoryViewModel->getCameraTree();
    if (!tree)
    {
        return;
    }
    auto node = tree->findNodeById(nodeId.toStdString());
    if (!node)
    {
        return;
    }
    using commonHead::viewModels::model::CameraDirectoryNodeType;
    if (node->getNodeData().type == CameraDirectoryNodeType::Group)
    {
        mCameraDirectoryViewModel->removeCameraGroups({ nodeId.toStdString() });
    }
    else
    {
        mCameraDirectoryViewModel->removeCameras({ nodeId.toStdString() });
    }
}

void CameraMonitorViewController::maybeEmitNodeAdded(
    const std::vector<commonHead::viewModels::model::CameraDirectoryNodeData>& v)
{
    // Root-level adds surface here (no relation row). Parented adds are handled in
    // onCameraRelationsAdded instead.
    if (mPendingAddId.isEmpty() || !mPendingAddParent.isEmpty())
    {
        return;
    }
    for (const auto& d : v)
    {
        if (QString::fromStdString(d.id) == mPendingAddId)
        {
            const QString id = mPendingAddId;
            mPendingAddId.clear();
            mPendingAddParent.clear();
            emit nodeAdded(id, QString{});
            break;
        }
    }
}

QVariantMap CameraMonitorViewController::cameraSourceForNode(const QString& nodeId, const QString& token) const
{
    QVariantMap result;
    if (!isCurrentDirectoryToken(token) || nodeId.isEmpty())
    {
        return result;
    }
    auto srcOpt = mCameraDirectoryViewModel->getCameraSource(nodeId.toStdString());
    if (!srcOpt || !isCurrentDirectoryToken(token))
    {
        return result;
    }
    std::visit([&result](auto&& s) {
        using T = std::decay_t<decltype(s)>;
        if constexpr (std::is_same_v<T, commonHead::viewModels::model::LocalCameraSource>)
        {
            result.insert(QStringLiteral("kind"),  QStringLiteral("local"));
            result.insert(QStringLiteral("index"), s.index);
        }
        else if constexpr (std::is_same_v<T, commonHead::viewModels::model::NetworkCameraSource>)
        {
            result.insert(QStringLiteral("kind"),          QStringLiteral("network"));
            result.insert(QStringLiteral("url"),           QString::fromStdString(s.url));
            result.insert(QStringLiteral("transport"),     QString::fromStdString(s.transport));
            result.insert(QStringLiteral("openTimeoutMs"), s.openTimeoutMs);
            result.insert(QStringLiteral("readTimeoutMs"), s.readTimeoutMs);
        }
    }, *srcOpt);
    return result;
}

void CameraMonitorViewController::openCameraWindow(const QString& nodeId, const QString& token)
{
    if (!isCurrentDirectoryToken(token) || nodeId.isEmpty())
    {
        return;
    }
    auto srcOpt = mCameraDirectoryViewModel->getCameraSource(nodeId.toStdString());
    if (!srcOpt || !isCurrentDirectoryToken(token))
    {
        UIVIEW_LOG_WARN("openCameraWindow ignored: no source for nodeId=" << nodeId.toStdString());
        return;
    }
    auto ctx = getAppContext();
    if (!ctx)
    {
        UIVIEW_LOG_WARN("openCameraWindow: no AppContext");
        return;
    }
    auto win = getViewFactory()->createQmlItemWindow(
        kMediaCameraViewQml);
    if (!win)
    {
        UIVIEW_LOG_WARN("openCameraWindow: failed to create window");
        return;
    }
    if (!isCurrentDirectoryToken(token))
    {
        win->close();
        return;
    }
    auto* mc = UIUtilities::QmlWindowPropertyResolver::resolveObjectAs<MediaCameraViewController>(
        win.data(), "controller");
    trackDirectoryWindow(win, mc);
    if (!mc)
    {
        UIVIEW_LOG_WARN("openCameraWindow: window has no MediaCameraViewController");
        win->show();
        return;
    }
    setupController(mc);
    if (!win)
    {
        return;
    }
    if (!isCurrentDirectoryToken(token))
    {
        win->close();
        return;
    }
    std::visit([mc](auto&& s) {
        using T = std::decay_t<decltype(s)>;
        if constexpr (std::is_same_v<T, commonHead::viewModels::model::LocalCameraSource>)
        {
            mc->openLocalCamera(s.index);
        }
        else if constexpr (std::is_same_v<T, commonHead::viewModels::model::NetworkCameraSource>)
        {
            mc->openNetworkCamera(QString::fromStdString(s.url),
                                  QString::fromStdString(s.transport),
                                  s.openTimeoutMs,
                                  s.readTimeoutMs);
        }
    }, *srcOpt);
    UIUtilities::WindowGeometry::centerOnParentWhenShown(win.data());
    win->show();
}

void CameraMonitorViewController::onCurrentCameraChanged(const QString& nodeId)
{
    QString displayName;
    if (!nodeId.isEmpty())
    {
        if (!isCurrentDirectoryToken(mDirectoryToken))
        {
            return;
        }
        if (auto tree = mCameraDirectoryViewModel->getCameraTree())
        {
            if (auto node = tree->findNodeById(nodeId.toStdString()))
            {
                displayName = QString::fromStdString(node->getNodeData().displayName);
            }
        }
    }
    if (mCurrentCameraId == nodeId && mCurrentCameraName == displayName)
    {
        return;
    }
    mCurrentCameraId   = nodeId;
    mCurrentCameraName = displayName;
    UIVIEW_LOG_DEBUG("onCurrentCameraChanged: " << nodeId.toStdString());
    emit currentCameraChanged();
}

// ---- Forwarding slots ----

void CameraMonitorViewController::onCameraDirectoryReady()
{
    if (!mCameraTreeModel || !mCameraDirectoryViewModel || !mCameraDirectoryViewModel->isCameraDirectoryReady())
    {
        return;
    }

    const auto generation = mCameraDirectoryViewModel->getDirectoryGeneration();
    const auto tree = mCameraDirectoryViewModel->getCameraTree();
    if (!tree || generation != mCameraDirectoryViewModel->getDirectoryGeneration())
    {
        return;
    }

    mDirectoryGeneration = generation;
    mCameraTreeModel->resetFromTree(tree);
    setDirectoryToken(mMonitorToken + QLatin1Char('/') + QString::number(static_cast<qulonglong>(generation)));
    setLoadState(Ready);
}

void CameraMonitorViewController::onCameraDirectoryInvalidated()
{
    setDirectoryToken({});
    setLoadState(Unavailable);
    if (mCameraTreeModel)
    {
        mCameraTreeModel->resetFromTree({});
    }
    onCurrentCameraChanged({});
    mHasPendingMove = false;
    mPendingMoveParent.clear();
    mPendingAddId.clear();
    mPendingAddParent.clear();
    emit directoryInvalidated();
    closeDirectoryWindows();
}

void CameraMonitorViewController::onCameraDirectoryLoadFailed(commonHead::viewModels::model::CameraDirectoryLoadError error)
{
    UIVIEW_LOG_ERROR("onCameraDirectoryLoadFailed received, error:" << static_cast<int>(error));
    setLoadState(Error);
}

void CameraMonitorViewController::onCameraGroupsAdded(const std::vector<commonHead::viewModels::model::CameraDirectoryNodeData>& v)
{ if (mCameraTreeModel) mCameraTreeModel->insertNodes(v); maybeEmitNodeAdded(v); }

void CameraMonitorViewController::onCameraGroupsUpdated(const std::vector<commonHead::viewModels::model::CameraDirectoryNodeData>& v)
{ if (mCameraTreeModel) mCameraTreeModel->updateNodes(v); }

void CameraMonitorViewController::onCameraGroupsRemoved(const std::vector<std::string>& v)
{ if (mCameraTreeModel) mCameraTreeModel->removeNodes(v); }

void CameraMonitorViewController::onCamerasAdded(const std::vector<commonHead::viewModels::model::CameraDirectoryNodeData>& v)
{ if (mCameraTreeModel) mCameraTreeModel->insertNodes(v); maybeEmitNodeAdded(v); }

void CameraMonitorViewController::onCamerasUpdated(const std::vector<commonHead::viewModels::model::CameraDirectoryNodeData>& v)
{ if (mCameraTreeModel) mCameraTreeModel->updateNodes(v); }

void CameraMonitorViewController::onCamerasRemoved(const std::vector<std::string>& v)
{ if (mCameraTreeModel) mCameraTreeModel->removeNodes(v); }

void CameraMonitorViewController::onCameraRelationsAdded(const std::vector<commonHead::viewModels::model::CameraDirectoryRelationData>& v)
{
    if (!mCameraTreeModel) return;
    std::vector<std::pair<std::string, std::string>> pairs;
    pairs.reserve(v.size());
    for (const auto& r : v) pairs.emplace_back(r.parentId, r.childId);
    mCameraTreeModel->setParents(pairs);
    // Parented adds materialise once the relation row arrives.
    if (!mPendingAddId.isEmpty() && !mPendingAddParent.isEmpty())
    {
        for (const auto& r : v)
        {
            if (QString::fromStdString(r.childId) == mPendingAddId)
            {
                const QString id     = mPendingAddId;
                const QString parent = mPendingAddParent;
                mPendingAddId.clear();
                mPendingAddParent.clear();
                emit nodeAdded(id, parent);
                break;
            }
        }
    }
}

void CameraMonitorViewController::onCameraRelationsUpdated(const std::vector<commonHead::viewModels::model::CameraDirectoryRelationData>& v)
{
    if (!mCameraTreeModel) return;
    std::vector<std::pair<std::string, std::string>> pairs;
    pairs.reserve(v.size());
    for (const auto& r : v) pairs.emplace_back(r.parentId, r.childId);
    mCameraTreeModel->setParents(pairs);
    if (mHasPendingMove)
    {
        const QString p = mPendingMoveParent;
        mHasPendingMove = false;
        mPendingMoveParent.clear();
        emit nodeMoved(p);
    }
}

void CameraMonitorViewController::onCameraRelationsRemoved(const std::vector<std::string>& v)
{ if (mCameraTreeModel) mCameraTreeModel->clearParents(v); }
