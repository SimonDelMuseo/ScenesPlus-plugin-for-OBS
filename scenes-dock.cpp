#include <obs-frontend-api.h>
#include <obs-module.h>

#include <QAction>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLineEdit>
#include <QMainWindow>
#include <QListWidget>
#include <QParallelAnimationGroup>
#include <QPropertyAnimation>
#include <QRegion>
#include <QSequentialAnimationGroup>
#include <QStackedWidget>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include "buttomBar-preview.hpp"
#include "dock-list.hpp"
#include "dock-multiview.hpp"
#include "footer-toolbar.hpp"
#include "scenes-dock.hpp"
#include "scene-menu.hpp"

static QString orderFilePath();
static QString nameToUuid(const QString &name);
static QString pluginDataDir();

static void FrontendEventCallback(obs_frontend_event event, void *data)
{
    auto *self = static_cast<ScenesDock *>(data);
    switch (event) {
    case OBS_FRONTEND_EVENT_SCENE_LIST_CHANGED:
        QMetaObject::invokeMethod(self, [self] { self->rebuildSceneList(); },
                                  Qt::QueuedConnection);
        break;
    case OBS_FRONTEND_EVENT_FINISHED_LOADING:
        QMetaObject::invokeMethod(
            self,
            [self] {
                self->markScenesLoaded();
                self->rebuildSceneList();
            },
            Qt::QueuedConnection);
        break;
    case OBS_FRONTEND_EVENT_SCENE_COLLECTION_CHANGED:
        QMetaObject::invokeMethod(
            self, [self] { self->rebuildSceneList(false); },
            Qt::QueuedConnection);
        break;
    case OBS_FRONTEND_EVENT_SCENE_CHANGED:
    case OBS_FRONTEND_EVENT_PREVIEW_SCENE_CHANGED:
    case OBS_FRONTEND_EVENT_STUDIO_MODE_ENABLED:
    case OBS_FRONTEND_EVENT_STUDIO_MODE_DISABLED:
        self->selectFromState();
        break;
    case OBS_FRONTEND_EVENT_THEME_CHANGED:
        if (self->toolbar())
            self->toolbar()->refreshStyling();
        self->refreshNavIcons();
        break;
    case OBS_FRONTEND_EVENT_SCENE_COLLECTION_CLEANUP:
        self->releaseObsStateForCollectionChange();
        break;
    case OBS_FRONTEND_EVENT_EXIT:
        self->releaseObsStateForShutdown();
        break;
    default:
        break;
    }
}

static void SourceRename(void *data, calldata_t *cbp)
{
    auto *self = static_cast<ScenesDock *>(data);
    const char *prev = nullptr;
    const char *next = nullptr;
    calldata_get_string(cbp, "prev_name", &prev);
    calldata_get_string(cbp, "new_name", &next);
    const QString prevName = QString::fromUtf8(prev ? prev : "");
    const QString newName = QString::fromUtf8(next ? next : "");
    QMetaObject::invokeMethod(
        self,
        [self, prevName, newName] {
            if (!prevName.isEmpty() && prevName != newName)
                self->setPendingRename(prevName, newName);
            self->rebuildSceneList();
        },
        Qt::QueuedConnection);
}

ScenesDock::ScenesDock(QWidget *parent)
    : QFrame(parent)
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(1, 0, 1, 1);
    root->setSpacing(0);
    auto *rowTop = new QHBoxLayout;
    rowTop->setContentsMargins(0, 0, 0, 0);
    rowTop->setSpacing(0);

    m_stack = new QStackedWidget(this);
    m_listPanel = new ListPanel(this);
    m_multiviewPanel = new MultiviewPanel(this);
    m_stack->addWidget(m_listPanel);
    m_stack->addWidget(m_multiviewPanel);
    rowTop->addWidget(m_stack, 1);
    m_nav = new DockNav(this);
    rowTop->addWidget(m_nav, 0);
    root->addLayout(rowTop, 1);

    m_toolbar = new ScenesToolbar(this);
    m_toolbar->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    auto *spacer = new QWidget(this);
    spacer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    m_toolbar->addWidget(spacer);

    m_navToggle = new QToolButton(this);
    m_navToggle->setAutoRaise(true);
    m_navToggle->setFocusPolicy(Qt::NoFocus);
    m_navToggle->setIconSize(QSize(16, 16));
    m_navToggle->setFixedWidth(36);
    connect(m_navToggle, &QToolButton::clicked, this,
            [this] { toggleNav(); });
    m_navToggle->setStyleSheet(QStringLiteral(
        "OBSDock QToolBar QToolButton:hover{background: transparent;"
        " border-color: transparent;}"
        "OBSDock QToolBar QToolButton:focus{background: transparent;"
        " border-color: transparent;}"
        "OBSDock QToolBar QToolButton:pressed{background: transparent;"
        " border-color: transparent;}"
        "OBSDock QToolBar QToolButton:pressed:hover{background:"
        " transparent; border-color: transparent;}"));
    m_toolbar->addWidget(m_navToggle);
    root->addWidget(m_toolbar);

    connect(m_nav, &DockNav::tabClicked, this, [this](int index) {
        if (index == m_activeTab)
            return;
        m_activeTab = index;
        saveTabs();
        m_nav->setActiveTab(index);
        rebuildSceneList();
        selectFromState();
        updateMoveActions();
    });
    connect(m_nav, &DockNav::viewModeClicked, this,
            [this](DockNav::ViewMode mode) { setViewMode(mode); });

    connect(m_listPanel->menu(), &SceneMenu::addToTabRequested, this,
            &ScenesDock::addSceneToTab);
    connect(m_multiviewPanel->menu(), &SceneMenu::addToTabRequested, this,
            &ScenesDock::addSceneToTab);
    connect(m_listPanel->menu(), &SceneMenu::addSceneCreated, this,
            &ScenesDock::onAddSceneCreated);
    connect(m_multiviewPanel->menu(), &SceneMenu::addSceneCreated, this,
            &ScenesDock::onAddSceneCreated);
    connect(m_toolbar, &ScenesToolbar::addSceneCreated, this,
            [this](const QString &newName) {
                const QStringList names = m_listPanel->names();
                const int row = m_listPanel->currentRow();
                const QString after =
                    (row >= 0 && row < names.size()) ? names.at(row)
                                                     : QString();
                onAddSceneCreated(newName, after);
            });

    connect(m_listPanel, &ListPanel::removeRequested, this,
            &ScenesDock::handleRemoveSelected);
    connect(m_multiviewPanel, &MultiviewPanel::removeRequested, this,
            &ScenesDock::handleRemoveSelected);

    if (m_toolbar->moveUpAction()) {
        connect(m_toolbar->moveUpAction(), &QAction::triggered, this,
                [this] { moveBothPanels(-1); });
    }
    if (m_toolbar->moveDownAction()) {
        connect(m_toolbar->moveDownAction(), &QAction::triggered, this,
                [this] { moveBothPanels(1); });
    }

    connect(m_listPanel, &ListPanel::selectionChanged, this,
            &ScenesDock::updateMoveActions);
    connect(m_listPanel, &ListPanel::orderChanged, this, [this] {
        saveOrder();
        updateMoveActions();
        if (m_syncingPanels)
            return;
        m_multiviewPanel->populate(m_listPanel->names());
        selectFromState();
    });
    connect(m_listPanel, &ListPanel::duplicateCreated, this,
            &ScenesDock::onSceneDuplicated);
    connect(m_listPanel, &ListPanel::sceneRenamed, this,
            &ScenesDock::onSceneRenamed);

    connect(m_multiviewPanel, &MultiviewPanel::selectionChanged, this,
            &ScenesDock::updateMoveActions);
    connect(m_multiviewPanel, &MultiviewPanel::orderChanged, this, [this] {
        if (m_syncingPanels)
            return;
        m_listPanel->populate(m_multiviewPanel->names());
        saveOrder();
        updateMoveActions();
        selectFromState();
    });
    connect(m_multiviewPanel, &MultiviewPanel::duplicateCreated, this,
            &ScenesDock::onSceneDuplicated);
    connect(m_multiviewPanel, &MultiviewPanel::sceneRenamed, this,
            &ScenesDock::onSceneRenamed);
    connect(m_multiviewPanel, &MultiviewPanel::tabToggleRequested, this,
            &ScenesDock::addSceneToTab);

    connect(m_listPanel->menu(), &SceneMenu::viewModeRequested, this,
            [this](int mode) { setViewMode(DockNav::ViewMode(mode)); });
    connect(m_multiviewPanel->menu(), &SceneMenu::viewModeRequested, this,
            [this](int mode) { setViewMode(DockNav::ViewMode(mode)); });

    obs_frontend_add_event_callback(FrontendEventCallback, this);
    signal_handler_connect(obs_get_signal_handler(), "source_rename",
                           SourceRename, this);
    loadTabs();
    loadOrder();
    loadViewMode();

    for (int i = 0; i < tabCount(); i++) {
        m_nav->setTabName(i, tabName(i));
        m_nav->setTabColor(i, tabColor(i));
    }
    m_nav->setActiveTab(m_activeTab);
    m_nav->setMaximumWidth(m_navVisible ? DockNav::kWidth : 0);
    refreshNavToggleIcon();

    QStringList tabNames;
    QStringList tabColors;
    for (int i = 1; i < tabCount(); i++) {
        tabNames << tabName(i);
        tabColors << tabColor(i);
    }
    auto tabChecker = [this](const QString &scene, int tab) -> bool {
        if (tab <= 0 || tab > m_tabs.size())
            return false;
        const QString uuid = nameToUuid(scene);
        return !uuid.isEmpty() &&
               m_tabs.at(tab - 1).sceneUuids.contains(uuid);
    };
    for (SceneMenu *menu : {m_listPanel->menu(), m_multiviewPanel->menu()}) {
        menu->setTabNames(tabNames);
        menu->setTabColors(tabColors);
        menu->setTabChecker(tabChecker);
    }

    QStringList cardColors;
    cardColors << QStringLiteral("#6b6f76");
    for (int i = 1; i < tabCount(); i++)
        cardColors << tabColor(i);
    m_multiviewPanel->setTabColors(cardColors);
    m_multiviewPanel->setTabMembership(
        [this](const QString &uuid, int tab) {
            return tabContainsUuid(tab, uuid);
        });
    setViewMode(m_viewMode);
    rebuildSceneList();
}

ScenesDock::~ScenesDock()
{
    signal_handler_disconnect(obs_get_signal_handler(), "source_rename",
                               SourceRename, this);
    obs_frontend_remove_event_callback(FrontendEventCallback, this);
}

void ScenesDock::markScenesLoaded()
{
    m_obsScenesLoaded = true;
}

void ScenesDock::rebuildSceneList(bool keepPreviousOrder)
{
    if (m_shuttingDown)
        return;

    if (!m_renameFrom.isEmpty()) {
        const int i = m_savedOrder.indexOf(m_renameFrom);
        if (i >= 0)
            m_savedOrder[i] = m_renameTo;
        m_renameFrom.clear();
        m_renameTo.clear();
    }
    QStringList previousOrder = m_savedOrder;

    QStringList freshNames;
    obs_frontend_source_list scenes = {};
    obs_frontend_get_scenes(&scenes);
    for (size_t i = 0; i < scenes.sources.num; i++)
        freshNames << QString::fromUtf8(
            obs_source_get_name(scenes.sources.array[i]));
    obs_frontend_source_list_free(&scenes);

    if (m_obsScenesLoaded && !keepPreviousOrder && !previousOrder.isEmpty()) {
        for (const QString &name : previousOrder) {
            if (!freshNames.contains(name)) {
                previousOrder.clear();
                m_savedOrder.clear();
                QFile::remove(orderFilePath());
                break;
            }
        }
    }

    if (!previousOrder.isEmpty()) {
        QStringList ordered;
        for (const QString &name : previousOrder) {
            if (freshNames.contains(name) && !ordered.contains(name))
                ordered << name;
        }
        for (const QString &name : freshNames) {
            if (!ordered.contains(name))
                ordered << name;
        }
        freshNames = ordered;
    }

    if (m_obsScenesLoaded) {
        cleanDeadTabScenes();
        if (m_activeTab > 0 && !tabHasScenes(m_activeTab)) {
            m_activeTab = 0;
            if (m_nav)
                m_nav->setActiveTab(0);
        }
        refreshNavTabStates();
    }
    const QStringList visibleNames = resolveTabNames(freshNames);
    m_listPanel->populate(visibleNames);
    m_multiviewPanel->populate(visibleNames);

    const bool hadPending = !m_pendingSelectName.isEmpty();
    const bool placed = placeDuplicated();
    if (!placed) {
        m_pendingSelectName.clear();
        m_pendingInsertAfter.clear();
    }
    if (!placed || !hadPending)
        selectFromState();
    m_multiviewPanel->updateSceneRoles();
    updateMoveActions();
}

void ScenesDock::selectFromState()
{
    obs_source_t *state = obs_frontend_preview_program_mode_active()
                              ? obs_frontend_get_current_preview_scene()
                              : obs_frontend_get_current_scene();
    if (!state)
        return;
    const QString name = QString::fromUtf8(obs_source_get_name(state));
    obs_source_release(state);

    m_listPanel->selectByName(name);
    m_multiviewPanel->selectByName(name);
    m_multiviewPanel->updateSceneRoles();
}

void ScenesDock::moveBothPanels(int delta)
{
    m_syncingPanels = true;
    m_listPanel->moveSelectedByDelta(delta);
    m_multiviewPanel->moveSelectedByDelta(delta);
    m_syncingPanels = false;
    saveOrder();
    updateMoveActions();
    selectFromState();
}

void ScenesDock::updateMoveActions()
{
    if (!m_toolbar)
        return;
    const int row = m_listPanel->currentRow();
    const bool up = row > 0;
    const bool down = row >= 0 && row < m_listPanel->count() - 1;

    QAction *ua = m_toolbar->moveUpAction();
    QAction *da = m_toolbar->moveDownAction();
    const bool changed =
        (ua && ua->isEnabled() != up) || (da && da->isEnabled() != down);
    if (ua)
        ua->setEnabled(up);
    if (da)
        da->setEnabled(down);
    if (changed)
        m_toolbar->refreshStyling();
}

void ScenesDock::onSceneDuplicated(const QString &original,
                                   const QString &newName)
{
    if (m_activeTab > 0) {
        SceneTabData &tab = m_tabs[m_activeTab - 1];
        const QString newUuid = nameToUuid(newName);
        if (!newUuid.isEmpty() && !tab.sceneUuids.contains(newUuid)) {
            const int pos = tab.sceneUuids.indexOf(nameToUuid(original));
            if (pos >= 0)
                tab.sceneUuids.insert(pos + 1, newUuid);
            else
                tab.sceneUuids.append(newUuid);
            saveTabs();
        }
    }
    m_pendingSelectName = newName;
    m_pendingInsertAfter = original;
    placeDuplicated();
}

bool ScenesDock::placeDuplicated()
{
    if (m_pendingSelectName.isEmpty())
        return true;
    if (!m_listPanel->contains(m_pendingSelectName))
        return false;

    if (!m_pendingInsertAfter.isEmpty()) {
        m_listPanel->moveItemAfter(m_pendingSelectName,
                                   m_pendingInsertAfter);
        m_pendingInsertAfter.clear();
        saveOrder();
    }
    m_listPanel->selectByName(m_pendingSelectName);
    m_multiviewPanel->populate(m_listPanel->names());
    m_multiviewPanel->selectByName(m_pendingSelectName);
    m_pendingSelectName.clear();
    updateMoveActions();
    return true;
}

void ScenesDock::onSceneRenamed(const QString &from, const QString &to)
{
    setPendingRename(from, to);
    m_listPanel->renameItem(from, to);
    const int idx = m_savedOrder.indexOf(from);
    if (idx >= 0)
        m_savedOrder[idx] = to;
    saveOrder();
    notifySceneListChanged();
}

void ScenesDock::setPendingRename(const QString &from, const QString &to)
{
    m_renameFrom = from;
    m_renameTo = to;
}

void ScenesDock::notifySceneListChanged()
{
    QTimer::singleShot(0, this, [] {
        auto *mainWin =
            static_cast<QMainWindow *>(obs_frontend_get_main_window());
        if (!mainWin)
            return;
        obs_source_t *cur =
            obs_frontend_preview_program_mode_active()
                ? obs_frontend_get_current_preview_scene()
                : obs_frontend_get_current_scene();
        if (!cur)
            return;
        const QString text = QString::fromUtf8(obs_source_get_name(cur));
        obs_source_release(cur);
        if (text.isEmpty())
            return;
        auto *notifier = new QLineEdit(text);
        QMetaObject::invokeMethod(mainWin, "SceneNameEdited",
                                  Qt::DirectConnection,
                                  Q_ARG(QWidget *, notifier));
        notifier->deleteLater();
    });
}

static QString pluginDataDir()
{
    static QString cached;
    if (!cached.isEmpty())
        return cached;
    const QString base = qEnvironmentVariable("APPDATA");
    const QString fresh = base + QStringLiteral("/Scenes+");
    const QString legacy = base + QStringLiteral("/E33-Scenes Multiview");
    const bool hasLegacy = QDir(legacy).exists();
    if (hasLegacy && !QDir(fresh).exists())
        QDir().rename(legacy, fresh);
    cached = QDir(fresh).exists() ? fresh : (hasLegacy ? legacy : fresh);
    return cached;
}

static QString orderFilePath()
{
    return pluginDataDir() + QStringLiteral("/list-order.json");
}

void ScenesDock::loadOrder()
{
    QFile f(orderFilePath());
    if (!f.open(QIODevice::ReadOnly))
        return;
    const QJsonArray arr = QJsonDocument::fromJson(f.readAll()).array();
    m_savedOrder.clear();
    for (const QJsonValue &v : arr)
        m_savedOrder << v.toString();
}

void ScenesDock::saveOrder()
{
    if (m_activeTab > 0) {
        SceneTabData &tab = m_tabs[m_activeTab - 1];
        QStringList uuids;
        for (const QString &name : m_listPanel->names()) {
            const QString uuid = nameToUuid(name);
            if (!uuid.isEmpty())
                uuids << uuid;
        }
        tab.sceneUuids = uuids;
        saveTabs();
        return;
    }
    m_savedOrder = m_listPanel->names();
    QDir().mkpath(QFileInfo(orderFilePath()).absolutePath());
    QFile f(orderFilePath());
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return;
    f.write(QJsonDocument(QJsonArray::fromStringList(m_savedOrder))
                .toJson(QJsonDocument::Compact));
}

static int modeButtonPos(DockNav::ViewMode mode)
{
    switch (mode) {
    case DockNav::ViewMode::List:
        return 0;
    case DockNav::ViewMode::Columns:
        return 1;
    case DockNav::ViewMode::Multiview:
        return 2;
    }
    return 0;
}

void ScenesDock::setViewMode(DockNav::ViewMode mode)
{
    const DockNav::ViewMode previous = m_viewMode;
    m_viewMode = mode;
    const bool enterFromBelow =
        modeButtonPos(mode) > modeButtonPos(previous);

    if (m_viewMode == DockNav::ViewMode::List) {
        animatePanelSwitch(m_listPanel, enterFromBelow);
    } else if (previous != mode &&
               previous != DockNav::ViewMode::List &&
               mode != DockNav::ViewMode::List) {
        animateFlowChange(m_viewMode == DockNav::ViewMode::Columns,
                          enterFromBelow);
    } else {
        m_multiviewPanel->setColumnsMode(
            m_viewMode == DockNav::ViewMode::Columns);
        animatePanelSwitch(m_multiviewPanel, enterFromBelow);
    }

    m_listPanel->menu()->setViewMode(int(m_viewMode));
    m_multiviewPanel->menu()->setViewMode(int(m_viewMode));
    m_nav->setViewMode(m_viewMode);
    saveViewMode();
}

void ScenesDock::animatePanelSwitch(QWidget *incoming, bool enterFromBelow)
{
    QWidget *outgoing = m_stack->currentWidget();

    if (!outgoing || outgoing == incoming || !m_stack->isVisible() ||
        m_stack->height() <= 0) {
        m_stack->setCurrentWidget(incoming);
        if (incoming)
            incoming->move(0, 0);
        return;
    }

    if (m_panelAnim) {
        m_panelAnim->disconnect(this);
        m_panelAnim->stop();
        m_panelAnim->deleteLater();
        m_panelAnim = nullptr;
    }
    if (m_panelFlightOut) {
        m_panelFlightOut->hide();
        m_panelFlightOut->move(0, 0);
        m_panelFlightOut = nullptr;
    }
    outgoing->move(0, 0);
    const int h = m_stack->height();
    const int inStart = enterFromBelow ? h : -h;
    const int outEnd = enterFromBelow ? -h : h;

    m_stack->setCurrentWidget(incoming);
    incoming->resize(m_stack->size());
    incoming->move(0, inStart);
    outgoing->show();
    outgoing->raise();
    m_stack->setMask(QRegion(m_stack->rect()));

    m_panelAnim = new QParallelAnimationGroup(this);
    auto *aIn = new QPropertyAnimation(incoming, "pos", m_panelAnim);
    auto *aOut = new QPropertyAnimation(outgoing, "pos", m_panelAnim);
    for (QPropertyAnimation *a : {aIn, aOut}) {
        a->setDuration(250);
        a->setEasingCurve(QEasingCurve::OutSine);
    }
    aIn->setStartValue(QPoint(0, inStart));
    aIn->setEndValue(QPoint(0, 0));
    aOut->setStartValue(QPoint(0, 0));
    aOut->setEndValue(QPoint(0, outEnd));

    m_panelFlightOut = outgoing;
    connect(m_panelAnim, &QParallelAnimationGroup::finished, this,
            [this] {
                m_panelAnim = nullptr;
                if (m_panelFlightOut) {
                    m_panelFlightOut->hide();
                    m_panelFlightOut->move(0, 0);
                    m_panelFlightOut = nullptr;
                }
                QWidget *cur = m_stack->currentWidget();
                if (cur)
                    cur->move(0, 0);
                m_stack->clearMask();
            });
    m_panelAnim->start();
}

void ScenesDock::animateFlowChange(bool toColumns, bool enterFromBelow)
{
    auto *panel = m_multiviewPanel;

    if (!panel || m_stack->currentWidget() != panel ||
        !m_stack->isVisible() || m_stack->height() <= 0) {
        panel->setColumnsMode(toColumns);
        return;
    }

    if (m_panelAnim) {
        m_panelAnim->disconnect(this);
        m_panelAnim->stop();
        m_panelAnim->deleteLater();
        m_panelAnim = nullptr;
    }
    if (m_panelFlightOut) {
        m_panelFlightOut->hide();
        m_panelFlightOut->move(0, 0);
        m_panelFlightOut = nullptr;
    }
    panel->move(0, 0);

    const int h = m_stack->height();
    const int outEnd = enterFromBelow ? -h : h;
    const int inStart = -outEnd;
    m_stack->setMask(QRegion(m_stack->rect()));
    auto *group = new QSequentialAnimationGroup(this);

    auto *aOut = new QPropertyAnimation(panel, "pos");
    aOut->setDuration(125);
    aOut->setEasingCurve(QEasingCurve::OutSine);
    aOut->setStartValue(QPoint(0, 0));
    aOut->setEndValue(QPoint(0, outEnd));

    connect(aOut, &QPropertyAnimation::finished, this,
            [this, toColumns, inStart] {
                m_multiviewPanel->setColumnsMode(toColumns);
                m_multiviewPanel->move(0, inStart);
            });

    auto *aIn = new QPropertyAnimation(panel, "pos");
    aIn->setDuration(125);
    aIn->setEasingCurve(QEasingCurve::OutSine);
    aIn->setStartValue(QPoint(0, inStart));
    aIn->setEndValue(QPoint(0, 0));
    group->addAnimation(aOut);
    group->addAnimation(aIn);

    m_panelAnim = group;
    connect(group, &QSequentialAnimationGroup::finished, this, [this] {
        m_panelAnim = nullptr;
        QWidget *cur = m_stack->currentWidget();
        if (cur)
            cur->move(0, 0);
        m_stack->clearMask();
    });
    group->start();
}

static QString viewModeFilePath()
{
    return pluginDataDir() + QStringLiteral("/view-mode.txt");
}

void ScenesDock::loadViewMode()
{
    QFile f(viewModeFilePath());
    if (!f.open(QIODevice::ReadOnly))
        return;
    const QByteArray v = f.readAll().trimmed();
    if (v == "multiview" || v == "1")
        m_viewMode = DockNav::ViewMode::Multiview;
    else if (v == "columns" || v == "2")
        m_viewMode = DockNav::ViewMode::Columns;
    else
        m_viewMode = DockNav::ViewMode::List;
}

void ScenesDock::saveViewMode()
{
    QDir().mkpath(QFileInfo(viewModeFilePath()).absolutePath());
    QFile f(viewModeFilePath());
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return;
    f.write(QByteArray::number(int(m_viewMode)));
}

static QString tabsFilePath()
{
    return pluginDataDir() + QStringLiteral("/tabs.json");
}

static const char *kTabDefaultName[6]  = {"Pestaña 1", "Pestaña 2", "Pestaña 3",
                                          "Pestaña 4", "Pestaña 5", "Pestaña 6"};

static const char *kTabDefaultColor[6] = {"#d83a3a", "#e8952f", "#e8d02f",
                                          "#38b048", "#2f7fd8", "#8a4fd0"};

static QString resolveUuidName(const QString &uuid)
{
    obs_source_t *src = obs_get_source_by_uuid(uuid.toUtf8().constData());
    if (!src)
        return QString();
    const QString name = QString::fromUtf8(obs_source_get_name(src));
    obs_source_release(src);
    return name;
}

static QString nameToUuid(const QString &name)
{
    obs_source_t *src = obs_get_source_by_name(name.toUtf8().constData());
    if (!src)
        return QString();
    const QString uuid = QString::fromUtf8(obs_source_get_uuid(src));
    obs_source_release(src);
    return uuid;
}

void ScenesDock::loadTabs()
{
    m_tabs.clear();
    for (int i = 0; i < 6; i++) {
        SceneTabData t;
        t.name  = QString::fromUtf8(kTabDefaultName[i]);
        t.color = QString::fromLatin1(kTabDefaultColor[i]);
        m_tabs.append(t);
    }
    QFile f(tabsFilePath());
    if (!f.open(QIODevice::ReadOnly))
        return;
    const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
    m_activeTab = root.value(QStringLiteral("active")).toInt(0);
    if (root.contains(QStringLiteral("nav")))
        m_navVisible = root.value(QStringLiteral("nav")).toBool(true);
    const QJsonArray arr = root.value(QStringLiteral("tabs")).toArray();
    if (arr.size() != 6)
        return;
    for (int i = 0; i < 6; i++) {
        const QJsonObject o = arr.at(i).toObject();
        const QString name =
            o.value(QStringLiteral("name")).toString();
        const QString color =
            o.value(QStringLiteral("color")).toString();
        if (!name.isEmpty())
            m_tabs[i].name = name;
        if (!color.isEmpty())
            m_tabs[i].color = color;
        QStringList uuids;
        const QJsonArray sc = o.value(QStringLiteral("scenes")).toArray();
        for (const QJsonValue &v : sc)
            uuids << v.toString();
        m_tabs[i].sceneUuids = uuids;
    }
}

void ScenesDock::saveTabs()
{
    QDir().mkpath(QFileInfo(tabsFilePath()).absolutePath());
    QJsonArray arr;
    for (const SceneTabData &t : m_tabs) {
        QJsonObject o;
        o.insert(QStringLiteral("name"), t.name);
        o.insert(QStringLiteral("color"), t.color);
        QJsonArray sc;
        for (const QString &uuid : t.sceneUuids)
            sc.append(uuid);
        o.insert(QStringLiteral("scenes"), sc);
        arr.append(o);
    }
    QJsonObject root;
    root.insert(QStringLiteral("active"), m_activeTab);
    root.insert(QStringLiteral("nav"), m_navVisible);
    root.insert(QStringLiteral("tabs"), arr);
    QFile f(tabsFilePath());
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return;
    f.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
}

void ScenesDock::cleanDeadTabScenes()
{
    bool dirty = false;
    for (SceneTabData &t : m_tabs) {
        for (int i = t.sceneUuids.size() - 1; i >= 0; i--) {
            if (resolveUuidName(t.sceneUuids.at(i)).isEmpty()) {
                t.sceneUuids.removeAt(i);
                dirty = true;
            }
        }
    }
    if (dirty)
        saveTabs();
}

QStringList ScenesDock::resolveTabNames(const QStringList &freshNames) const
{
    if (m_activeTab <= 0)
        return freshNames;
    const SceneTabData &t = m_tabs.at(m_activeTab - 1);
    QStringList out;
    for (const QString &uuid : t.sceneUuids) {
        const QString name = resolveUuidName(uuid);
        if (!name.isEmpty() && freshNames.contains(name))
            out << name;
    }
    return out;
}

int ScenesDock::tabCount() const
{
    return int(m_tabs.size()) + 1;
}

QString ScenesDock::tabName(int index) const
{
    if (index <= 0 || index > m_tabs.size())
        return obs_module_text("TabAll");
    return m_tabs.at(index - 1).name;
}

QString ScenesDock::tabColor(int index) const
{
    if (index <= 0 || index > m_tabs.size())
        return QString();
    return m_tabs.at(index - 1).color;
}

bool ScenesDock::tabContainsUuid(int tab, const QString &uuid) const
{
    if (tab <= 0 || tab > m_tabs.size())
        return tab <= 0;
    return m_tabs.at(tab - 1).sceneUuids.contains(uuid);
}

bool ScenesDock::tabHasScenes(int index) const
{
    if (index <= 0)
        return true;
    if (index > m_tabs.size())
        return false;
    for (const QString &uuid : m_tabs.at(index - 1).sceneUuids) {
        obs_source_t *src =
            obs_get_source_by_uuid(uuid.toUtf8().constData());
        if (src) {
            obs_source_release(src);
            return true;
        }
    }
    return false;
}

void ScenesDock::refreshNavTabStates()
{
    if (!m_nav)
        return;
    for (int i = 0; i < tabCount(); i++)
        m_nav->setTabHasScenes(i, tabHasScenes(i));
}

void ScenesDock::releaseObsStateForShutdown()
{
    if (m_shuttingDown)
        return;
    m_shuttingDown = true;
    removeTransitionCallback();
    if (m_multiviewPanel)
        m_multiviewPanel->releaseObsState();
}

void ScenesDock::releaseObsStateForCollectionChange()
{
    if (m_shuttingDown)
        return;
    if (m_multiviewPanel)
        m_multiviewPanel->releaseObsState();
}

void ScenesDock::addSceneToTab(int tabIndex, const QString &sceneName)
{
    if (tabIndex <= 0 || tabIndex > m_tabs.size())
        return;
    const QString uuid = nameToUuid(sceneName);
    if (uuid.isEmpty())
        return;
    SceneTabData &tab = m_tabs[tabIndex - 1];
    if (tab.sceneUuids.contains(uuid)) {
        tab.sceneUuids.removeAll(uuid);
        saveTabs();
        if (tabIndex == m_activeTab) {
            rebuildSceneList();
            selectFromState();
            updateMoveActions();
        }
        m_multiviewPanel->refreshTabIndicators();
        refreshNavTabStates();
        return;
    }
    tab.sceneUuids.append(uuid);
    saveTabs();
    m_multiviewPanel->refreshTabIndicators();
    refreshNavTabStates();
}

void ScenesDock::onAddSceneCreated(const QString &newName,
                                   const QString &afterName)
{
    if (!afterName.isEmpty() && afterName != newName) {
        m_pendingSelectName = newName;
        m_pendingInsertAfter = afterName;
        placeDuplicated();
    }

    if (m_activeTab <= 0)
        return;
    SceneTabData &tab = m_tabs[m_activeTab - 1];
    const QString uuid = nameToUuid(newName);
    if (uuid.isEmpty() || tab.sceneUuids.contains(uuid))
        return;
    tab.sceneUuids.append(uuid);
    saveTabs();
    refreshNavTabStates();
}

void ScenesDock::handleRemoveSelected()
{
    m_listPanel->removeSelected();
}

void ScenesDock::toggleNav()
{
    m_navVisible = !m_navVisible;

    if (m_navAnim) {
        m_navAnim->disconnect(this);
        m_navAnim->stop();
        m_navAnim->deleteLater();
        m_navAnim = nullptr;
    }

    m_navAnim = new QPropertyAnimation(m_nav, "maximumWidth", this);
    m_navAnim->setDuration(250);
    m_navAnim->setEasingCurve(QEasingCurve::OutSine);
    m_navAnim->setStartValue(m_nav->maximumWidth());
    m_navAnim->setEndValue(m_navVisible ? DockNav::kWidth : 0);
    connect(m_navAnim, &QPropertyAnimation::finished, this,
            [this] { m_navAnim = nullptr; });
    m_navAnim->start();
    refreshNavToggleIcon();
    saveTabs();
}

void ScenesDock::refreshNavToggleIcon()
{
    if (!m_navToggle)
        return;
    const bool dark = obs_frontend_is_theme_dark();
    const QString file = QStringLiteral(":/") +
                         (dark ? QStringLiteral("Dark")
                               : QStringLiteral("Light")) +
                         (m_navVisible ? QStringLiteral("Collapse.svg")
                                       : QStringLiteral("Expand.svg"));
    QIcon icon;
    icon.addFile(file, QSize(), QIcon::Normal, QIcon::Off);
    if (icon.isNull()) {
        m_navToggle->setIcon(QIcon());
        m_navToggle->setText(m_navVisible
                                 ? QStringLiteral("\xc2\xbb")
                                 : QStringLiteral("\xc2\xab"));
    } else {
        m_navToggle->setText(QString());
        m_navToggle->setIcon(icon);
    }
    m_navToggle->setToolTip(m_navVisible
                                ? tr("Ocultar panel de pestañas")
                                : tr("Mostrar panel de pestañas"));
}

void ScenesDock::refreshNavIcons()
{
    refreshNavToggleIcon();
    if (m_nav)
        m_nav->refreshModeIcons();
}
