#include <obs-frontend-api.h>
#include <obs-module.h>

#include <cstring>

#include <QAction>
#include <QIcon>
#include <QMainWindow>
#include <QStyle>
#include <QTimer>
#include <QToolButton>

#include "footer-toolbar.hpp"

static const char *kToolbarItems[] = {
    "actionAddScene",
    "actionRemoveScene",
    nullptr,
    "actionSceneFilters",
    nullptr,
    "own:moveUp",
    "own:moveDown",
};

static const char *FallbackClass(const char *name)
{
    if (!strcmp(name, "actionSceneUp"))
        return "icon-up";
    if (!strcmp(name, "actionSceneDown"))
        return "icon-down";
    return "";
}

static QIcon ThemeIcon(const char *name)
{
    const char *file =
        !strcmp(name, "actionSceneUp") ? "up.svg" : "down.svg";
    const char *dir =
        obs_frontend_is_theme_dark() ? "theme:Dark/" : "theme:Light/";
    return QIcon(QString(dir) + file);
}

static QAction *MakeVisualClone(const char *name, QAction *nativeTemplate,
                                QWidget *parent)
{
    QAction *a = new QAction(parent);
    if (nativeTemplate) {
        a->setText(nativeTemplate->text());
        a->setToolTip(nativeTemplate->toolTip());
        for (const QByteArray &prop : nativeTemplate->dynamicPropertyNames())
            a->setProperty(prop.constData(),
                           nativeTemplate->property(prop.constData()));
    } else {
        a->setProperty("class", FallbackClass(name));
    }
    a->setIcon(ThemeIcon(name));
    return a;
}

ScenesToolbar::ScenesToolbar(QWidget *parent)
    : QToolBar(parent)
{
    setIconSize(QSize(16, 16));
    setFloatable(false);
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);

    auto *main = static_cast<QMainWindow *>(obs_frontend_get_main_window());
    for (const char *name : kToolbarItems) {
        if (!name) {
            addSeparator();
            continue;
        }

        if (strcmp(name, "own:moveUp") == 0) {
            ownMoveUp = MakeVisualClone(
                name, main ? main->findChild<QAction *>("actionSceneUp")
                           : nullptr,
                this);
            addAction(ownMoveUp);
            continue;
        }
        if (strcmp(name, "own:moveDown") == 0) {
            ownMoveDown = MakeVisualClone(
                name, main ? main->findChild<QAction *>("actionSceneDown")
                           : nullptr,
                this);
            addAction(ownMoveDown);
            continue;
        }

        if (strcmp(name, "actionAddScene") == 0) {
            QAction *native =
                main ? main->findChild<QAction *>(name) : nullptr;
            if (native) {
                QAction *clone = new QAction(this);
                clone->setText(native->text());
                clone->setToolTip(native->toolTip());
                for (const QByteArray &prop :
                     native->dynamicPropertyNames())
                    clone->setProperty(prop.constData(),
                                        native->property(prop.constData()));
                clone->setIcon(native->icon());
                addAction(clone);
                m_nativeAdd = native;
                connect(clone, &QAction::triggered, this,
                        &ScenesToolbar::handleAddScene);
            }
            continue;
        }

        QAction *native = main ? main->findChild<QAction *>(name) : nullptr;
        if (native)
            addAction(native);
    }
    copyActionsDynamicProperties();
    QTimer::singleShot(0, this, &ScenesToolbar::copyActionsDynamicProperties);
}

void ScenesToolbar::handleAddScene()
{
    if (!m_nativeAdd)
        return;

    QStringList before;
    obs_frontend_source_list scenes = {};
    obs_frontend_get_scenes(&scenes);
    for (size_t i = 0; i < scenes.sources.num; i++)
        before << QString::fromUtf8(
            obs_source_get_name(scenes.sources.array[i]));
    obs_frontend_source_list_free(&scenes);
    m_nativeAdd->trigger();

    obs_frontend_source_list after = {};
    obs_frontend_get_scenes(&after);
    for (size_t i = 0; i < after.sources.num; i++) {
        const QString n = QString::fromUtf8(
            obs_source_get_name(after.sources.array[i]));
        if (!before.contains(n)) {
            emit addSceneCreated(n);
            break;
        }
    }
    obs_frontend_source_list_free(&after);
}

void ScenesToolbar::copyActionsDynamicProperties()
{
    for (QAction *x : actions()) {
        QWidget *widget = widgetForAction(x);
        if (!widget)
            continue;
        for (QByteArray &y : x->dynamicPropertyNames())
            widget->setProperty(y.constData(), x->property(y.constData()));
    }
}

void ScenesToolbar::refreshStyling()
{
    for (QAction *action : actions()) {
        QWidget *widget = widgetForAction(action);
        if (!widget)
            continue;
        widget->style()->unpolish(widget);
        widget->style()->polish(widget);
    }
}
