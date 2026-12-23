#pragma once

#include <QFrame>
#include <QStringList>
#include <QVector>

#include <functional>

class QListWidget;
class QListWidgetItem;
class CardItemDelegate;
class SceneCard;
class SceneMenu;

class MultiviewPanel : public QFrame
{
    Q_OBJECT
public:
    explicit MultiviewPanel(QWidget *parent = nullptr);

    void populate(const QStringList &names);
    QStringList names() const;
    bool contains(const QString &name) const;
    int rowOf(const QString &name) const;
    void moveItemAfter(const QString &name, const QString &afterName);
    void selectByName(const QString &name);
    int currentRow() const;
    int count() const;
    void updateSceneRoles();
    void setColumnsMode(bool enabled);
    void moveSelectedByDelta(int delta);
    void moveSelectedToRow(int to);
    void setTabColors(const QStringList &colors) { m_tabColors = colors; }

    void setTabMembership(std::function<bool(const QString &, int)> fn);
    void refreshTabIndicators();
    void releaseObsState();
    SceneMenu *menu() const { return m_menu; }

signals:
    void selectionChanged();
    void orderChanged();
    void duplicateCreated(const QString &original, const QString &newName);
    void sceneRenamed(const QString &from, const QString &to);
    void removeRequested();
    void tabToggleRequested(int tabIndex, const QString &sceneName);

private:
    void onSceneSelected(QListWidgetItem *cur, QListWidgetItem *prev);
    void startRenameEditing();
    void commitRename(QListWidgetItem *item);
    void requestRemove();
    void attachCard(QListWidgetItem *item);
    bool eventFilter(QObject *watched, QEvent *event) override;
    QVector<bool> computeMembership(const QString &uuid) const;
    void startItemDrag(QListWidgetItem *item);
    void handleGridDrop(const QPoint &globalPos);

    QListWidget *m_list = nullptr;
    CardItemDelegate *m_delegate = nullptr;
    SceneMenu *m_menu = nullptr;
    bool m_syncing = false;
    bool m_renaming = false;
    QString m_renameOriginal;
    QStringList m_tabColors;
    std::function<bool(const QString &, int)> m_tabMembership;
};
