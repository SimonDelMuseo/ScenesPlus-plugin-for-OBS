#pragma once

#include <QMenu>

#include <functional>

class QListWidget;

class SceneMenu : public QMenu
{
    Q_OBJECT
public:
    explicit SceneMenu(QWidget *parent = nullptr);

    void execFor(QListWidget *list, const QPoint &pos);
    void setViewMode(int mode) { m_viewMode = mode; }
    void setTabNames(const QStringList &names) { m_tabNames = names; }
    void setTabColors(const QStringList &colors) { m_tabColors = colors; }

    void setTabChecker(std::function<bool(const QString &, int)> fn)
    {
        m_tabChecker = std::move(fn);
    }

signals:
    void duplicateCreated(const QString &original, const QString &newName);
    void renameRequested(const QString &sceneName);
    void removeRequested();
    void moveRequested(int mode);
    void viewModeRequested(int mode);
    void addToTabRequested(int tabIndex, const QString &sceneName);
    void addSceneCreated(const QString &newName, const QString &afterName);

private:
    void addScene();
    void duplicateScene(const QString &sceneName);
    void copyFilters(const QString &sceneName);
    void pasteFilters(const QString &sceneName);

    QString m_itemName;
    int m_viewMode = 0;
    QStringList m_tabNames;
    QStringList m_tabColors;
    std::function<bool(const QString &, int)> m_tabChecker;
};
