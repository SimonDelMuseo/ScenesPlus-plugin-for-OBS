#pragma once

#include <QFrame>
#include <QStringList>

class QListWidget;
class QListWidgetItem;
class SceneMenu;

class ListPanel : public QFrame
{
    Q_OBJECT
public:
    explicit ListPanel(QWidget *parent = nullptr);

    void populate(const QStringList &names);
    QStringList names() const;
    bool contains(const QString &name) const;
    int rowOf(const QString &name) const;
    void moveItemAfter(const QString &name, const QString &afterName);
    void selectByName(const QString &name);
    void renameItem(const QString &from, const QString &to);
    int currentRow() const;
    int count() const;

    void moveSelectedByDelta(int delta);
    void moveSelectedToRow(int to);
    SceneMenu *menu() const { return m_menu; }
    void removeSelected();

signals:
    void selectionChanged();
    void orderChanged();
    void duplicateCreated(const QString &original, const QString &newName);
    void sceneRenamed(const QString &from, const QString &to);
    void removeRequested();

private:
    void onSceneSelected(QListWidgetItem *cur, QListWidgetItem *prev);
    void startRenameEditing();
    void commitRename(QListWidgetItem *item);
    void requestRemove();

    QListWidget *m_list = nullptr;
    SceneMenu *m_menu = nullptr;
    bool m_syncing = false;
    bool m_renaming = false;
    QString m_renameOriginal;
};
