#pragma once

#include <QFrame>
#include <QList>
#include <QStringList>

#include "dock-nav.hpp"

class ScenesToolbar;
class DockNav;
class ListPanel;
class MultiviewPanel;
class QAnimationGroup;
class QParallelAnimationGroup;
class QPropertyAnimation;
class QStackedWidget;
class QToolButton;

struct SceneTabData {
    QString name;
    QString color;
    QStringList sceneUuids;
};

class ScenesDock : public QFrame
{
    Q_OBJECT

public:
    explicit ScenesDock(QWidget *parent = nullptr);
    ~ScenesDock() override;
    ScenesToolbar *toolbar() const { return m_toolbar; }

    void rebuildSceneList(bool keepPreviousOrder = true);
    void markScenesLoaded();
    void selectFromState();
    void setPendingRename(const QString &from, const QString &to);
    void notifySceneListChanged();
    void setViewMode(DockNav::ViewMode mode);

    void refreshNavToggleIcon();
    void releaseObsStateForShutdown();
    void releaseObsStateForCollectionChange();
    void refreshNavIcons();

    int activeTab() const { return m_activeTab; }
    int tabCount() const;
    QString tabName(int index) const;
    QString tabColor(int index) const;
    bool tabContainsUuid(int tab, const QString &uuid) const;

private:
    void updateMoveActions();
    void moveBothPanels(int delta);
    void onSceneDuplicated(const QString &original,
                           const QString &newName);
    bool placeDuplicated();
    void saveOrder();
    void loadOrder();
    void saveViewMode();
    void loadViewMode();
    void onSceneRenamed(const QString &from, const QString &to);

    void loadTabs();
    void saveTabs();
    void cleanDeadTabScenes();
    bool tabHasScenes(int index) const;
    QStringList resolveTabNames(const QStringList &freshNames) const;
    void addSceneToTab(int tabIndex, const QString &sceneName);
    void onAddSceneCreated(const QString &newName,
                           const QString &afterName);
    void refreshNavTabStates();
    void handleRemoveSelected();
    void toggleNav();
    void animatePanelSwitch(QWidget *incoming,
                            bool enterFromBelow);
    void animateFlowChange(bool toColumns,
                           bool enterFromBelow);

    ScenesToolbar *m_toolbar = nullptr;
    DockNav *m_nav = nullptr;
    QToolButton *m_navToggle = nullptr;
    bool m_navVisible = true;
    QPropertyAnimation *m_navAnim = nullptr;
    bool m_shuttingDown = false;
    QAnimationGroup *m_panelAnim = nullptr;
    QWidget *m_panelFlightOut = nullptr;
    QStackedWidget *m_stack = nullptr;
    ListPanel *m_listPanel = nullptr;
    MultiviewPanel *m_multiviewPanel = nullptr;
    DockNav::ViewMode m_viewMode = DockNav::ViewMode::List;
bool m_syncingPanels = false;
    QString m_pendingSelectName;
    QString m_pendingInsertAfter;
    QString m_renameFrom;
    QString m_renameTo;
    QStringList m_savedOrder;

    QList<SceneTabData> m_tabs;
    int m_activeTab = 0;
    bool m_obsScenesLoaded = false;
};
