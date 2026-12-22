#include <obs-module.h>
#include <obs-frontend-api.h>

#include <QApplication>
#include <QMainWindow>
#include <QPointer>

#include "plugin.hpp"
#include "scenes-dock.hpp"

extern void removeTransitionCallback();

static QPointer<ScenesDock> scenesDock;

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE("Scenes+", "en-US")

bool obs_module_load(void)
{
    blog(LOG_INFO, "[Scenes+] Loaded");

    if (!QApplication::instance()) {
        int argc = 0;
        char **argv = nullptr;
        new QApplication(argc, argv);
    }
    auto *mainWindow = static_cast<QMainWindow *>(obs_frontend_get_main_window());
    scenesDock = new ScenesDock(mainWindow);

    obs_frontend_add_dock_by_id(
        "Scenes+",
        obs_module_text("MultiviewPanelName"),
        scenesDock.data()
    );
    return true;
}

void obs_module_unload(void)
{
    blog(LOG_INFO, "[Scenes+] Unloaded");
    removeTransitionCallback();

    obs_frontend_remove_dock("Scenes+");
    if (scenesDock) {
        delete scenesDock;
        scenesDock = nullptr;
    }
}
