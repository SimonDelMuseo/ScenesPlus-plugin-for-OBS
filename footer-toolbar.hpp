#pragma once

#include <QToolBar>

class ScenesToolbar : public QToolBar
{
    Q_OBJECT

public:
    explicit ScenesToolbar(QWidget *parent = nullptr);
    QAction *moveUpAction() const { return ownMoveUp; }
    QAction *moveDownAction() const { return ownMoveDown; }

    void copyActionsDynamicProperties();
    void refreshStyling();
private:
    void handleAddScene();

    QAction *ownMoveUp = nullptr;
    QAction *ownMoveDown = nullptr;
    QAction *m_nativeAdd = nullptr;
signals:
    void addSceneCreated(const QString &newName);
};
