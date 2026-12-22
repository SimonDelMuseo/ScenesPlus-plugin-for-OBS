#pragma once

#include <cstdint>

#include <QWidget>

struct obs_source;
struct obs_display;
class QTimer;

class ScenePreview : public QWidget
{
    Q_OBJECT

public:
    explicit ScenePreview(obs_source *scene, bool startCollapsed,
                          QWidget *parent = nullptr);
    ~ScenePreview() override;

    void setCollapsed(bool collapsed);
    bool isCollapsed() const { return collapsed; }
    void setFlowHeightEnabled(bool enabled);
signals:
    void displayCreated();

protected:
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    void createDisplay();
    void destroyDisplay();
    static void drawPreview(void *data, uint32_t cx, uint32_t cy);
    obs_source *source = nullptr;
    struct obs_display *display = nullptr;

    QTimer *throttleTimer = nullptr;
    bool throttleState = true;
    bool collapsed = false;
};
