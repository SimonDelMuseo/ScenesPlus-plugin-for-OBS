#pragma once

#include <QList>
#include <QString>
#include <QWidget>

class QPaintEvent;
class QPushButton;
class QResizeEvent;
class QTimer;
class DockEllipsis;

class DockNav : public QWidget
{
    Q_OBJECT
public:
    enum class ViewMode { List = 0, Multiview = 1, Columns = 2 };
    explicit DockNav(QWidget *parent = nullptr);

    static constexpr int kWidth = 36;
    void setActiveTab(int index);
    void setTabName(int index, const QString &name);
    void setTabColor(int index, const QString &color);

    void setViewMode(ViewMode mode);
    void setColumnsEnabled(bool enabled);
    void setTabHasScenes(int index, bool hasScenes);
    void refreshModeIcons();

signals:
    void tabClicked(int index);
    void viewModeClicked(ViewMode mode);
protected:
    void resizeEvent(QResizeEvent *event) override;

private:
    QPushButton *makeTabButton(int index);
    QPushButton *makeModeButton(const QString &tip, ViewMode mode);
    void applyTabStyle(QPushButton *button, int index);
    void updateVisibleTabs();
    void showTabPopup();
    void paintEllipsis();

    QList<QPushButton *> m_tabButtons;
    QList<QString> m_tabNames;
    QList<QString> m_tabColors;
    QList<bool> m_tabHasScenes;
    QPushButton *m_listBtn = nullptr;
    QPushButton *m_multiBtn = nullptr;
    QPushButton *m_columnsBtn = nullptr;
    DockEllipsis *m_moreBtn = nullptr;
    int m_visibleTabs = 6;
    int m_currentTab = 0;
    QTimer *m_blinkTimer = nullptr;
    bool m_blinkOn = false;
};
