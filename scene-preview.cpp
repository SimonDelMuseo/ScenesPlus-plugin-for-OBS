#include <obs-module.h>

extern "C" {
#include <graphics/graphics.h>
}

#include <QHideEvent>
#include <QPaintEvent>
#include <QResizeEvent>
#include <QShowEvent>
#include <QTimer>

#include <algorithm>

#include "scene-preview.hpp"

static const int kPreviewWidth = 208;
static const int kPreviewHeight = 117;

static const int kThrottleMs = 33;

ScenePreview::ScenePreview(obs_source *scene, bool startCollapsed,
                           QWidget *parent)
    : QWidget(parent), collapsed(startCollapsed)
{
    source = obs_source_get_ref(scene);
    setAttribute(Qt::WA_NativeWindow);
    setFixedSize(kPreviewWidth, kPreviewHeight);
    setStyleSheet(QStringLiteral("ScenePreview { background-color: #101010; }"));

    if (source && !startCollapsed)
        obs_source_inc_showing(source);
    if (startCollapsed)
        hide();

    throttleTimer = new QTimer(this);
    connect(throttleTimer, &QTimer::timeout, this, [this]() {
        throttleState = !throttleState;
        if (display)
            obs_display_set_enabled(display, throttleState);
    });
    throttleTimer->start(kThrottleMs);
}

ScenePreview::~ScenePreview()
{
    destroyDisplay();
    if (source) {
        obs_source_dec_showing(source);
        obs_source_release(source);
    }
}

void ScenePreview::setCollapsed(bool value)
{
    if (value == collapsed)
        return;
    collapsed = value;

    if (collapsed) {
        hide();
        if (source)
            obs_source_dec_showing(source);
    } else {
        show();
        if (source)
            obs_source_inc_showing(source);
    }
}

void ScenePreview::setFlowHeightEnabled(bool enabled)
{
    if (enabled) {
        setMinimumHeight(0);
        setMaximumHeight(kPreviewHeight);
    } else {
        setFixedSize(kPreviewWidth, kPreviewHeight);
    }
}

void ScenePreview::createDisplay()
{
    if (display || !isVisible())
        return;
    if (width() <= 0 || height() <= 0)
        return;
    const qreal dpr = devicePixelRatioF();

    gs_init_data info = {};
    info.cx = uint32_t(width() * dpr);
    info.cy = uint32_t(height() * dpr);
    info.format = GS_BGRA;
    info.zsformat = GS_ZS_NONE;
    info.window.hwnd = (void *)winId();

    display = obs_display_create(&info, 0xFF000000);
    if (display) {
        obs_display_add_draw_callback(display, drawPreview, this);
        obs_display_set_enabled(display, throttleState);
        emit displayCreated();
    }
}

void ScenePreview::destroyDisplay()
{
    if (!display)
        return;
    obs_display_remove_draw_callback(display, drawPreview, this);
    obs_display_destroy(display);
    display = nullptr;
}

void ScenePreview::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    createDisplay();
}

void ScenePreview::hideEvent(QHideEvent *event)
{
    QWidget::hideEvent(event);
    destroyDisplay();
}

void ScenePreview::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);
    if (!display)
        createDisplay();
}

void ScenePreview::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    if (display) {
        const qreal dpr = devicePixelRatioF();
        obs_display_resize(display, uint32_t(width() * dpr),
                           uint32_t(height() * dpr));
    }
}

void ScenePreview::drawPreview(void *data, uint32_t cx, uint32_t cy)
{
    auto *self = static_cast<ScenePreview *>(data);
    obs_source_t *src = self->source;
    if (!src)
        return;

    const uint32_t sw = std::max(obs_source_get_width(src), 1u);
    const uint32_t sh = std::max(obs_source_get_height(src), 1u);
    const float scale =
        std::min(float(cx) / float(sw), float(cy) / float(sh));
    const int nw = int(scale * float(sw));
    const int nh = int(scale * float(sh));
    const int x = int((float(cx) - scale * float(sw)) * 0.5f);
    const int y = int((float(cy) - scale * float(sh)) * 0.5f);
    gs_viewport_push();
    gs_projection_push();

    gs_ortho(0.0f, float(sw), 0.0f, float(sh), -100.0f, 100.0f);
    gs_set_viewport(x, y, nw, nh);
    obs_source_video_render(src);
    gs_projection_pop();
    gs_viewport_pop();
}
