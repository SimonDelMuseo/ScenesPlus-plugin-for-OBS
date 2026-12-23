#pragma once

#include <QFrame>
#include <QLineEdit>
#include <QPoint>
#include <QString>
#include <QStringList>
#include <QVector>

class ButtonBarPreview;
class QLabel;
class QContextMenuEvent;
class QEvent;
class QMouseEvent;
class QPushButton;
class ScenePreview;
struct obs_source;

class QPropertyAnimation;

class SceneCard : public QFrame
{
    Q_OBJECT
    Q_PROPERTY(int cardHeight READ cardHeight WRITE setCardHeight)

public:
    enum class SceneRole { None, Program, Preview };
    explicit SceneCard(obs_source *scene, const QString &sceneName,
                       QWidget *parent = nullptr);
    ~SceneCard() override;

    void updateCardSize();
    int cardHeight() const;
    void setCardHeight(int h);
    void setSceneRole(SceneRole role);
    void setTabColors(const QStringList &colors);
    void setTabMembership(const QVector<bool> &membership);
    QString uuid() const;
    void beginRename(const QString &text);
    void endRename();
    void setName(const QString &name);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dragMoveEvent(QDragMoveEvent *event) override;
    void dragLeaveEvent(QDragLeaveEvent *event) override;
    void dropEvent(QDropEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

signals:
    void clicked();
    void editRequested();
    void contextRequested(const QPoint &globalPos);
    void cardResized();
    void dragRequested(const QPoint &globalPos);
    void dropRequested(const QPoint &globalPos);
    void renameTextEntered(const QString &text);
    void renameCanceled();
    void tabToggleRequested(int tabIndex);

private:
    void maybeStartDrag(const QPoint &globalPos);
    void toggleCollapsed();
    void animateToHeight(int target);
    void applyCollapseIcon();
    void stackLabelsAbove();

    obs_source *source = nullptr;
    QLabel *nameLabel = nullptr;
    QLineEdit *renameEdit = nullptr;
    QPalette m_editBasePalette;
    bool m_canceling = false;
    bool m_finishing = false;
    QColor roleColor() const;
    void applyEditStyle();
    QPushButton *collapseButton = nullptr;
    ScenePreview *preview = nullptr;
    ButtonBarPreview *buttonBar = nullptr;
    SceneRole m_role = SceneRole::None;
    QPropertyAnimation *m_sizeAnim = nullptr;
    QPoint m_pressPos;
    bool m_dragging = false;
};
