#include <obs-frontend-api.h>
#include <obs-module.h>

#include <cmath>

#include <QAction>
#include <QCheckBox>
#include <QCursor>
#include <QDesktopServices>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMainWindow>
#include <QPushButton>
#include <QScreen>
#include <QSpinBox>
#include <QUrl>
#include <QWidget>
#include <QWidgetAction>

#include "scene-menu.hpp"

static obs_weak_source_t *g_filtersClipboard = nullptr;

static const char kPluginVersion[] = "1.0.0";

SceneMenu::SceneMenu(QWidget *parent)
    : QMenu(parent)
{
}

void SceneMenu::execFor(QListWidget *list, const QPoint &pos)
{
    QListWidgetItem *item = list->itemAt(pos);
    clear();

    QAction *actAdd =
        addAction(QString::fromUtf8(obs_module_text("MenuAddScene")) +
                  QStringLiteral("..."));
    connect(actAdd, &QAction::triggered, this, [this] { addScene(); });
    if (item) {
        m_itemName = item->text();

        addSeparator();
        QAction *dupAction = addAction(obs_module_text("MenuDuplicate"));
        QAction *copyAction = addAction(obs_module_text("MenuCopyFilters"));
        QAction *pasteAction = addAction(obs_module_text("MenuPasteFilters"));
        connect(dupAction, &QAction::triggered, this,
                [this] { duplicateScene(m_itemName); });
        connect(copyAction, &QAction::triggered, this,
                [this] { copyFilters(m_itemName); });
        connect(pasteAction, &QAction::triggered, this,
                [this] { pasteFilters(m_itemName); });
        addSeparator();

        if (!m_tabNames.isEmpty()) {
            QMenu *addTab = addMenu(obs_module_text("MenuAddToTab"));
            for (int i = 0; i < m_tabNames.size(); i++) {
                const bool inTab =
                    m_tabChecker ? m_tabChecker(m_itemName, i + 1) : false;
                const QString color = (i < m_tabColors.size())
                                          ? m_tabColors.at(i)
                                          : QStringLiteral("#808080");

                auto *row = new QWidget;
                auto *hbox = new QHBoxLayout(row);
                hbox->setContentsMargins(8, 1, 8, 1);
                hbox->setSpacing(10);
                row->setToolTip(m_tabNames.at(i));
                auto *check = new QCheckBox(row);
                check->setChecked(inTab);
                check->setToolTip(m_tabNames.at(i));

                auto *swatch = new QPushButton(row);
                swatch->setFixedSize(26, 26);
                swatch->setCursor(Qt::PointingHandCursor);
                swatch->setFocusPolicy(Qt::NoFocus);
                swatch->setToolTip(m_tabNames.at(i));
                swatch->setStyleSheet(QStringLiteral(
                    "QPushButton{background-color:%1; border:none;"
                    " border-radius:4px;}"
                    "QPushButton:hover{border:1px solid #ffffff;}")
                                          .arg(color));
                hbox->addWidget(check);
                hbox->addWidget(swatch);
                hbox->addStretch(1);

                connect(check, &QCheckBox::clicked, row,
                        [this, i](bool) {
                            emit addToTabRequested(i + 1, m_itemName);
                        });
                connect(swatch, &QPushButton::clicked, row,
                        [this, check, i](bool) {
                            check->setChecked(!check->isChecked());
                            emit addToTabRequested(i + 1, m_itemName);
                        });

                auto *wa = new QWidgetAction(addTab);
                wa->setDefaultWidget(row);
                addTab->addAction(wa);
            }
        }

        addSeparator();
        QAction *renameAction = addAction(obs_module_text("MenuRename"));
        renameAction->setShortcut(QKeySequence(Qt::Key_F2));
        connect(renameAction, &QAction::triggered, this,
                [this] { emit renameRequested(m_itemName); });

        QAction *removeAction = addAction(obs_module_text("MenuRemove"));
        removeAction->setShortcut(QKeySequence(Qt::Key_Delete));
        connect(removeAction, &QAction::triggered, this,
                [this] { emit removeRequested(); });
        addSeparator();

        QMenu *order = addMenu(obs_module_text("MenuOrder"));
        connect(order->addAction(obs_module_text("MenuMoveUp")),
                &QAction::triggered, this,
                [this] { emit moveRequested(0); });
        connect(order->addAction(obs_module_text("MenuMoveDown")),
                &QAction::triggered, this,
                [this] { emit moveRequested(1); });
        order->addSeparator();
        connect(order->addAction(obs_module_text("MenuMoveToTop")),
                &QAction::triggered, this,
                [this] { emit moveRequested(2); });
        connect(order->addAction(obs_module_text("MenuMoveToBottom")),
                &QAction::triggered, this,
                [this] { emit moveRequested(3); });
        addSeparator();

        QMenu *projector = addMenu(obs_module_text("MenuProjector"));
        auto *mainWin = static_cast<QObject *>(
            obs_frontend_get_main_window());
        const QList<QScreen *> screens = QGuiApplication::screens();
        for (int i = 0; i < screens.count(); i++) {
            QScreen *screen = screens[i];
            const QRect g = screen->geometry();
            const qreal dpr = screen->devicePixelRatio();
            QString name = screen->name().simplified();
            if (name.isEmpty()) {
                name = QString("%1 %2")
                           .arg(obs_module_text("MenuDisplay"))
                           .arg(i + 1);
            }
            const int w = int(std::round((g.width() * dpr) * 0.5f) * 2);
            const int h = int(std::round((g.height() * dpr) * 0.5f) * 2);
            QAction *mon = projector->addAction(
                QString("%1: %2x%3 @ %4,%5")
                    .arg(name, QString::number(w), QString::number(h),
                         QString::number(g.x()), QString::number(g.y())));
            mon->setProperty("monitor", i);
            connect(mon, SIGNAL(triggered(bool)), mainWin,
                    SLOT(OpenSceneProjector()));
        }
        projector->addSeparator();
        QAction *newWindow =
            projector->addAction(obs_module_text("MenuProjectorWindow"));
        connect(newWindow, SIGNAL(triggered(bool)), mainWin,
                SLOT(OpenSceneWindow()));
        addSeparator();

        QAction *shot = addAction(obs_module_text("MenuScreenshot"));
        connect(shot, &QAction::triggered, this, [this] {
            QMetaObject::invokeMethod(
                static_cast<QObject *>(obs_frontend_get_main_window()),
                "ScreenshotScene", Qt::DirectConnection);
        });
        addSeparator();

        QAction *filtersAction = addAction(obs_module_text("MenuFilters"));
        connect(filtersAction, &QAction::triggered, this, [this] {
            auto *main = static_cast<QMainWindow *>(
                obs_frontend_get_main_window());
            if (QAction *native =
                    main ? main->findChild<QAction *>("actionSceneFilters")
                         : nullptr)
                native->trigger();
        });
        addSeparator();
        QMenu *transition = addMenu(obs_module_text("MenuTransition"));
        obs_source_t *scene =
            obs_get_source_by_name(m_itemName.toUtf8().constData());

        auto applyOverride = [this](const QString &overrideName) {
            if (obs_source_t *s = obs_get_source_by_name(
                    m_itemName.toUtf8().constData())) {
                obs_data_t *data = obs_source_get_private_settings(s);
                obs_data_set_string(data, "transition",
                                    overrideName.toUtf8().constData());
                obs_data_release(data);
                obs_source_release(s);
            }
        };

        QString currentTransition;
        int durationMs = 300;
        if (scene) {
            obs_data_t *data = obs_source_get_private_settings(scene);
            obs_data_set_default_int(data, "transition_duration", 300);
            currentTransition =
                QString::fromUtf8(obs_data_get_string(data, "transition"));
            durationMs = (int)obs_data_get_int(data, "transition_duration");
            obs_data_release(data);
        }

        QAction *noneAction =
            transition->addAction(obs_module_text("MenuNone"));
        noneAction->setCheckable(true);
        noneAction->setChecked(currentTransition.isEmpty());
        connect(noneAction, &QAction::triggered, this,
                [this, transition, noneAction, applyOverride] {
                    applyOverride(QString());
                    for (QAction *a : transition->actions())
                        if (a->isCheckable())
                            a->setChecked(a == noneAction);
                });

        obs_frontend_source_list transitions = {};
        obs_frontend_get_transitions(&transitions);
        for (size_t i = 0; i < transitions.sources.num; i++) {
            const QString name = QString::fromUtf8(
                obs_source_get_name(transitions.sources.array[i]));
            QAction *action = transition->addAction(name);
            action->setCheckable(true);
            action->setChecked(!currentTransition.isEmpty() &&
                               name == currentTransition);
            connect(action, &QAction::triggered, this,
                    [this, transition, name, applyOverride] {
                        applyOverride(name);
                        for (QAction *a : transition->actions())
                            if (a->isCheckable())
                                a->setChecked(a->text() == name);
                    });
        }
        obs_frontend_source_list_free(&transitions);

        transition->addSeparator();
        auto *durationBox = new QSpinBox(transition);
        durationBox->setMinimum(50);
        durationBox->setMaximum(20000);
        durationBox->setSingleStep(50);
        durationBox->setSuffix(" ms");
        durationBox->setValue(durationMs);
        connect(durationBox, &QSpinBox::valueChanged, this, [this](int ms) {
            if (obs_source_t *s =
                    obs_get_source_by_name(m_itemName.toUtf8().constData())) {
                obs_data_t *data = obs_source_get_private_settings(s);
                obs_data_set_int(data, "transition_duration", ms);
                obs_data_release(data);
                obs_source_release(s);
            }
        });
        auto *durationAction = new QWidgetAction(transition);
        durationAction->setDefaultWidget(durationBox);
        transition->addAction(durationAction);

        QAction *mv = addAction(obs_module_text("MenuShowInMultiview"));
        mv->setCheckable(true);
        bool mvShow = true;
        if (scene) {
            obs_data_t *data = obs_source_get_private_settings(scene);
            obs_data_set_default_bool(data, "show_in_multiview", true);
            mvShow = obs_data_get_bool(data, "show_in_multiview");
            obs_data_release(data);
        }
        mv->setChecked(mvShow);
        connect(mv, &QAction::triggered, this, [this] {
            if (obs_source_t *s =
                    obs_get_source_by_name(m_itemName.toUtf8().constData())) {
                obs_data_t *data = obs_source_get_private_settings(s);
                obs_data_set_default_bool(data, "show_in_multiview", true);
                const bool show = obs_data_get_bool(data, "show_in_multiview");
                obs_data_set_bool(data, "show_in_multiview", !show);
                obs_data_release(data);
                obs_source_release(s);
            }

            auto *main =
                static_cast<QObject *>(obs_frontend_get_main_window());
            if (QObject *nativeTree =
                    main ? main->findChild<QObject *>("scenes") : nullptr)
                QMetaObject::invokeMethod(nativeTree, "scenesReordered",
                                          Qt::DirectConnection);
        });

        copyAction->setEnabled(scene && obs_source_filter_count(scene) > 0);
        pasteAction->setEnabled(g_filtersClipboard &&
                                !obs_weak_source_expired(g_filtersClipboard));
        if (scene)
            obs_source_release(scene);
    } else {
        QListWidgetItem *cur = list->currentItem();
        m_itemName = cur ? cur->text() : QString();
    }
    addSeparator();

    QMenu *viewMenu = addMenu(obs_module_text("MenuViewModeSub"));
    static const struct {
        int mode;
        const char *key;
    } kModes[] = {{0, "MenuListMode"},
                  {2, "MenuColumnsMode"},
                  {1, "MenuViewMode"}};
    for (const auto &m : kModes) {
        QAction *modeAction = viewMenu->addAction(obs_module_text(m.key));
        modeAction->setCheckable(true);
        modeAction->setChecked(m.mode == m_viewMode);
        connect(modeAction, &QAction::triggered, this, [this, m] {
            emit viewModeRequested(m.mode);
        });
    }
    addSeparator();

    auto *sigLabel = new QLabel;
    sigLabel->setTextFormat(Qt::RichText);
    sigLabel->setTextInteractionFlags(Qt::LinksAccessibleByMouse);
    sigLabel->setText(QStringLiteral(
        "<a href=\"https://github.com/SimonDelMuseo/"
        "ScenesPlus-plugin-for-OBS/releases\">Scenes+</a>(%1) by "
        "<a href=\"https://simondelmuseo.github.io/estudio33/\">"
        "SimónDelMuseo</a>")
                          .arg(QString::fromUtf8(kPluginVersion)));
    connect(sigLabel, &QLabel::linkActivated, this,
            [this](const QString &url) {
                QDesktopServices::openUrl(QUrl(url));
                close();
            });
    auto *sigRow = new QWidget;
    auto *sigHbox = new QHBoxLayout(sigRow);
    sigHbox->setContentsMargins(8, 1, 8, 1);
    sigHbox->setSpacing(0);
    sigHbox->addWidget(sigLabel);
    sigHbox->addStretch(1);
    auto *sigAction = new QWidgetAction(this);
    sigAction->setDefaultWidget(sigRow);
    addAction(sigAction);
    exec(QCursor::pos());
}

void SceneMenu::addScene()
{
    QStringList before;
    obs_frontend_source_list scenes = {};
    obs_frontend_get_scenes(&scenes);
    for (size_t i = 0; i < scenes.sources.num; i++)
        before << QString::fromUtf8(
            obs_source_get_name(scenes.sources.array[i]));
    obs_frontend_source_list_free(&scenes);

    auto *main = static_cast<QMainWindow *>(obs_frontend_get_main_window());
    QAction *native =
        main ? main->findChild<QAction *>("actionAddScene") : nullptr;
    if (native)
        native->trigger();

    obs_frontend_source_list after = {};
    obs_frontend_get_scenes(&after);
    for (size_t i = 0; i < after.sources.num; i++) {
        const QString name = QString::fromUtf8(
            obs_source_get_name(after.sources.array[i]));
        if (!before.contains(name)) {
            emit addSceneCreated(name, m_itemName);
            break;
        }
    }
    obs_frontend_source_list_free(&after);
}

void SceneMenu::duplicateScene(const QString &sceneName)
{
    obs_source_t *scene =
        obs_get_source_by_name(sceneName.toUtf8().constData());
    if (!scene)
        return;

    QString suggested = sceneName + QStringLiteral(" 2");
    for (int n = 3;; n++) {
        bool taken = false;
        if (obs_source_t *other =
                obs_get_source_by_name(suggested.toUtf8().constData())) {
            taken = true;
            obs_source_release(other);
        }
        if (!taken)
            break;
        suggested = sceneName + QStringLiteral(" ") + QString::number(n);
    }

    bool accepted = false;
    const QString name = QInputDialog::getText(
        this, obs_module_text("MenuDuplicate"), QString(),
        QLineEdit::Normal, suggested, &accepted);
    if (!accepted || name.isEmpty()) {
        obs_source_release(scene);
        return;
    }

    obs_scene_t *dup = obs_scene_duplicate(obs_scene_from_source(scene),
                                           name.toUtf8().constData(),
                                           OBS_SCENE_DUP_REFS);
    obs_source_release(scene);
    if (dup) {
        emit duplicateCreated(sceneName, name);
        obs_scene_release(dup);
    }
}

void SceneMenu::copyFilters(const QString &sceneName)
{
    if (obs_source_t *scene =
            obs_get_source_by_name(sceneName.toUtf8().constData())) {
        if (g_filtersClipboard)
            obs_weak_source_release(g_filtersClipboard);
        g_filtersClipboard = obs_source_get_weak_source(scene);
        obs_source_release(scene);
    }
}

void SceneMenu::pasteFilters(const QString &sceneName)
{
    if (!g_filtersClipboard || obs_weak_source_expired(g_filtersClipboard))
        return;
    obs_source_t *src = obs_weak_source_get_source(g_filtersClipboard);
    if (!src)
        return;

    obs_source_t *dst =
        obs_get_source_by_name(sceneName.toUtf8().constData());
    if (dst) {
        obs_source_copy_filters(dst, src);
        obs_source_release(dst);
    }
    obs_source_release(src);
}
