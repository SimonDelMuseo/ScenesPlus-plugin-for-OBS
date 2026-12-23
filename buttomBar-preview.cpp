#include <QActionGroup>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QPainter>
#include <QPointer>
#include <QPushButton>
#include <QSpinBox>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWidgetAction>
#include <obs-frontend-api.h>
#include <obs-module.h>
#include <obs-properties.h>
#include <obs.h>
#include <mutex>

#include "buttomBar-preview.hpp"

static const int kBarHeight = 42;
static const int kWidgetHeight = 20;
static const int kFillSize = 20;
static const int kTopMainWidth = 129;
static const int kBottomMainWidth = 149;
static const int kFillCountTop = 4;
static const int kFillCountBottom = 3;

static const char *kTransKey = "scenesplus_transition";
static const char *kDurationKey = "scenesplus_transition_duration";
static const char *kNativeTransKey = "transition";
static const char *kNativeDurationKey = "transition_duration";

static QString g_bufferName;
static int g_bufferDuration = 0;
static bool g_bufferValid = false;

static QString g_restoreName;
static bool g_restorePending = false;
static int g_restoreAttempts = 0;
static int g_restoreDuration = -1;
static QPointer<QTimer> g_restoreTimer;
static std::once_flag g_restoreCallbackOnce;

static const int kRestoreRetryMs = 100;
static const int kRestoreMaxAttempts = 300;
static const int kRestoreWatchdogMarginMs = 3000;

static QString currentTransitionName()
{
    QString out;
    obs_source_t *t = obs_frontend_get_current_transition();
    if (t) {
        out = QString::fromUtf8(obs_source_get_name(t));
        obs_source_release(t);
    }
    return out;
}

static void finishRestore()
{
    g_restorePending = false;
    if (g_restoreDuration >= 0) {
        obs_frontend_set_transition_duration(g_restoreDuration);
        g_restoreDuration = -1;
    }
}

static bool tryRestoreGlobalTransition()
{
    if (!g_restorePending)
        return true;
    const QString name = g_restoreName;
    if (name.isEmpty() || currentTransitionName() == name) {
        finishRestore();
        return true;
    }

    bool found = false;
    obs_frontend_source_list list = {};
    obs_frontend_get_transitions(&list);
    for (size_t i = 0; i < list.sources.num; i++) {
        obs_source_t *t = list.sources.array[i];
        const char *n = obs_source_get_name(t);
        if (n && name == QString::fromUtf8(n)) {
            found = true;
            obs_frontend_set_current_transition(t);
            break;
        }
    }
    obs_frontend_source_list_free(&list);

    if (!found || currentTransitionName() == name) {
        finishRestore();
        return true;
    }
    return false;
}

static void scheduleRestoreRetry()
{
    if (!g_restorePending || !g_restoreTimer)
        return;
    if (g_restoreAttempts >= kRestoreMaxAttempts) {
        finishRestore();
        return;
    }
    g_restoreAttempts++;
    g_restoreTimer->start(kRestoreRetryMs);
}

static void transitionEventCallback(enum obs_frontend_event event, void *)
{
    if (event != OBS_FRONTEND_EVENT_TRANSITION_STOPPED || !g_restorePending)
        return;
    auto *mainWin = static_cast<QObject *>(obs_frontend_get_main_window());
    QMetaObject::invokeMethod(
        mainWin, [] {
            g_restoreAttempts = 0;
            if (tryRestoreGlobalTransition()) {
                if (g_restoreTimer)
                    g_restoreTimer->stop();
            } else {
                scheduleRestoreRetry();
            }
        },
        Qt::QueuedConnection);
}

static void ensureRestoreCallback()
{
    std::call_once(g_restoreCallbackOnce, [] {
        obs_frontend_add_event_callback(transitionEventCallback, nullptr);
        auto *mainWin = static_cast<QObject *>(obs_frontend_get_main_window());
        if (mainWin) {
            g_restoreTimer = new QTimer(mainWin);
            g_restoreTimer->setSingleShot(true);
            QObject::connect(g_restoreTimer, &QTimer::timeout,
                             g_restoreTimer, [] {
                                 if (!tryRestoreGlobalTransition())
                                     scheduleRestoreRetry();
                             });
        }
    });
}

void removeTransitionCallback()
{
    g_restorePending = false;
    g_restoreDuration = -1;
    if (g_restoreTimer)
        g_restoreTimer->stop();
    obs_frontend_remove_event_callback(transitionEventCallback, nullptr);
}

static QString defaultTransitionName()
{
    QString out;
    obs_frontend_source_list list = {};
    obs_frontend_get_transitions(&list);
    for (size_t i = 0; i < list.sources.num; i++) {
        obs_source_t *t = list.sources.array[i];
        const char *id = obs_source_get_id(t);
        if (id && qstrcmp(id, "cut_transition") == 0) {
            out = QString::fromUtf8(obs_source_get_name(t));
            break;
        }
    }
    obs_frontend_source_list_free(&list);
    return out;
}

class SelectorButton : public QToolButton
{
public:
    explicit SelectorButton(QWidget *parent) : QToolButton(parent)
    {
        setStyleSheet(QStringLiteral(
            "QToolButton { padding: 0; }"
            "QToolButton::menu-indicator { subcontrol-origin: border;"
            " subcontrol-position: right bottom; right: 4px;"
            " bottom: 4px; }"));
        QToolButton::setText(QString());
    }

    void setDisplayText(const QString &text)
    {
        m_display = text;
        update();
    }

protected:
    void paintEvent(QPaintEvent *event) override
    {
        QToolButton::paintEvent(event);

        QPainter p(this);
        p.drawText(QRect(4, 0, width() - 16, height()),
                   Qt::AlignLeft | Qt::AlignVCenter, m_display);
    }
private:
    QString m_display;
};

ButtonBarPreview::ButtonBarPreview(QWidget *parent)
    : QWidget(parent)
{
    setFixedHeight(kBarHeight);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);
    root->addStretch(1);

    auto *topRow = new QHBoxLayout;
    topRow->setContentsMargins(0, 0, 0, 0);
    topRow->setSpacing(0);
    m_toProgram = new QPushButton(
        QString::fromUtf8(obs_module_text("ToProgram")), this);
    m_toProgram->setFixedSize(kTopMainWidth, kWidgetHeight);
    m_toProgram->setFocusPolicy(Qt::NoFocus);
    connect(m_toProgram, &QPushButton::clicked, this,
            &ButtonBarPreview::applyAndGoToProgram);
    topRow->addWidget(m_toProgram);
    for (int i = 0; i < kFillCountTop; i++) {
        m_fillTop[i] = new QPushButton(this);
        m_fillTop[i]->setFixedSize(kFillSize, kFillSize);
        m_fillTop[i]->setFocusPolicy(Qt::NoFocus);
        m_fillTop[i]->setCursor(Qt::PointingHandCursor);
        const int tabIndex = i;
        connect(m_fillTop[i], &QPushButton::clicked, this,
                [this, tabIndex] {
                    if (tabIndex > 0)
                        emit tabToggleRequested(tabIndex);
                });
        topRow->addWidget(m_fillTop[i]);
    }
    root->addLayout(topRow);

    auto *bottomRow = new QHBoxLayout;
    bottomRow->setContentsMargins(0, 0, 0, 0);
    bottomRow->setSpacing(0);
    m_selector = new SelectorButton(this);
    m_selector->setFixedSize(kBottomMainWidth, kWidgetHeight);
    m_selector->setFocusPolicy(Qt::NoFocus);
    m_selector->setPopupMode(QToolButton::InstantPopup);
    m_selector->setToolButtonStyle(Qt::ToolButtonTextOnly);
    auto *selectorMenu = new QMenu(m_selector);
    m_selector->setMenu(selectorMenu);
    connect(selectorMenu, &QMenu::aboutToShow, this,
            &ButtonBarPreview::buildSelectorMenu);
    bottomRow->addWidget(m_selector);
    for (int i = 0; i < kFillCountBottom; i++) {
        m_fillBottom[i] = new QPushButton(this);
        m_fillBottom[i]->setFixedSize(kFillSize, kFillSize);
        m_fillBottom[i]->setFocusPolicy(Qt::NoFocus);
        m_fillBottom[i]->setCursor(Qt::PointingHandCursor);
        const int tabIndex = kFillCountTop + i;
        connect(m_fillBottom[i], &QPushButton::clicked, this,
                [this, tabIndex] { emit tabToggleRequested(tabIndex); });
        bottomRow->addWidget(m_fillBottom[i]);
    }
    root->addLayout(bottomRow);

    root->addStretch(1);
}

ButtonBarPreview::~ButtonBarPreview()
{
    if (m_scene)
        obs_source_release(m_scene);
}

void ButtonBarPreview::setScene(obs_source *scene)
{
    if (m_scene == scene)
        return;
    if (m_scene)
        obs_source_release(m_scene);
    m_scene = scene ? (obs_source *)obs_source_get_ref(scene) : nullptr;
    if (m_scene) {
        obs_data_t *s = obs_source_get_private_settings(m_scene);
        const char *nat = obs_data_get_string(s, kNativeTransKey);
        const QString cut = defaultTransitionName();
        const bool cutResidue =
            nat && !cut.isEmpty() && cut == QString::fromUtf8(nat);
        if (!obs_data_has_user_value(s, kTransKey) && nat && *nat &&
            !cutResidue)
            obs_data_set_string(s, kTransKey, nat);
        if (!obs_data_has_user_value(s, kDurationKey) &&
            obs_data_has_user_value(s, kNativeDurationKey)) {
            const int nd = (int)obs_data_get_int(s, kNativeDurationKey);
            if (nd > 0)
                obs_data_set_string(
                    s, kDurationKey,
                    QString::number(nd).toUtf8().constData());
        }
        if (cutResidue)
            obs_data_erase(s, kNativeTransKey);
        obs_data_release(s);
    }
    ensureRestoreCallback();
    refreshSelectorText();
}

QString ButtonBarPreview::loadTransitionKey(const char *key) const
{
    if (!m_scene)
        return {};
    obs_data_t *settings = obs_source_get_private_settings(m_scene);
    const char *v = obs_data_get_string(settings, key);
    QString out = v ? QString::fromUtf8(v) : QString();
    obs_data_release(settings);
    return out;
}

void ButtonBarPreview::saveTransitionKey(const char *key,
                                         const QString &value)
{
    if (!m_scene)
        return;
    obs_data_t *settings = obs_source_get_private_settings(m_scene);
    const QByteArray utf8 = value.toUtf8();
    obs_data_set_string(settings, key, utf8.constData());
    if (qstrcmp(key, kTransKey) == 0)
        obs_data_set_string(settings, kNativeTransKey, utf8.constData());
    else if (qstrcmp(key, kDurationKey) == 0)
        obs_data_set_int(settings, kNativeDurationKey, value.toInt());
    obs_data_release(settings);
}

obs_source *ButtonBarPreview::selectedTransition() const
{
    const QString name = loadTransitionKey(kTransKey);
    if (name.isEmpty())
        return nullptr;

    obs_source *found = nullptr;
    obs_frontend_source_list list = {};
    obs_frontend_get_transitions(&list);
    for (size_t i = 0; i < list.sources.num; i++) {
        obs_source_t *t = list.sources.array[i];
        const char *n = obs_source_get_name(t);
        if (n && name == QString::fromUtf8(n)) {
            found = obs_source_get_ref(t);
            break;
        }
    }
    obs_frontend_source_list_free(&list);
    return found;
}

void ButtonBarPreview::applyAndGoToProgram()
{
    if (!m_scene)
        return;

    obs_source *elegida = selectedTransition();
    if (elegida) {
        obs_source *actual = obs_frontend_get_current_transition();
        const QString prevName =
            actual ? QString::fromUtf8(obs_source_get_name(actual))
                   : QString();
        if (actual)
            obs_source_release(actual);

        const QString elegidaName =
            QString::fromUtf8(obs_source_get_name(elegida));
        if (prevName != elegidaName) {
            obs_frontend_set_current_transition(elegida);
            if (!g_restorePending)
                g_restoreName = prevName;
            g_restorePending = true;
            g_restoreAttempts = 0;
            if (g_restoreDuration < 0) {
                bool ok = false;
                const int dur =
                    loadTransitionKey(kDurationKey).toInt(&ok);
                if (ok && dur > 0) {
                    g_restoreDuration =
                        obs_frontend_get_transition_duration();
                    obs_frontend_set_transition_duration(dur);
                }
            }
            if (g_restoreTimer)
                g_restoreTimer->start(obs_frontend_get_transition_duration() +
                                      kRestoreWatchdogMarginMs);
        }
        obs_source_release(elegida);
    }
    if (obs_frontend_preview_program_mode_active()) {
        obs_frontend_set_current_preview_scene(m_scene);
        auto *mainWin =
            static_cast<QObject *>(obs_frontend_get_main_window());
        if (mainWin)
            QMetaObject::invokeMethod(mainWin, "TransitionClicked",
                                      Qt::QueuedConnection);
    } else {
        obs_frontend_set_current_scene(m_scene);
    }
}

void ButtonBarPreview::refreshSelectorText()
{
    QString text = loadTransitionKey(kTransKey);
    if (text.isEmpty())
        text = QString::fromUtf8(obs_module_text("TransitionNone"));
    static_cast<SelectorButton *>(m_selector)->setDisplayText(text);
}

void ButtonBarPreview::buildSelectorMenu()
{
    if (!m_scene)
        return;

    QMenu *menu = m_selector->menu();
    if (!menu)
        return;
    menu->clear();
    auto *group = new QActionGroup(menu);
    group->setExclusive(true);
    const QString current = loadTransitionKey(kTransKey);

    QAction *noneAction =
        menu->addAction(QString::fromUtf8(obs_module_text("TransitionNone")));
    noneAction->setCheckable(true);
    noneAction->setChecked(current.isEmpty());
    group->addAction(noneAction);
    connect(noneAction, &QAction::triggered, this, [this] {
        saveTransitionKey(kTransKey, QString());
        refreshSelectorText();
    });

    obs_frontend_source_list list = {};
    obs_frontend_get_transitions(&list);
    for (size_t i = 0; i < list.sources.num; i++) {
        obs_source_t *t = list.sources.array[i];
        const QString name = QString::fromUtf8(obs_source_get_name(t));
        QAction *act = menu->addAction(name);
        act->setCheckable(true);
        act->setChecked(!current.isEmpty() && current == name);
        group->addAction(act);
        connect(act, &QAction::triggered, this, [this, name] {
            saveTransitionKey(kTransKey, name);
            refreshSelectorText();
        });
    }
    const bool noneSelected = current.isEmpty();
    menu->addSeparator();

    auto *durWidget = new QWidget(menu);
    auto *durLayout = new QHBoxLayout(durWidget);
    durLayout->setContentsMargins(8, 4, 8, 4);
    durLayout->setSpacing(6);
    durLayout->addWidget(new QLabel(
        QString::fromUtf8(obs_module_text("TransitionDuration")), durWidget));
    auto *spin = new QSpinBox(durWidget);
    spin->setRange(0, 3600000);
    spin->setSingleStep(50);
    spin->setSuffix(QStringLiteral(" ms"));
    bool hasStoredDuration = false;
    {
        obs_data_t *settings = obs_source_get_private_settings(m_scene);
        hasStoredDuration = obs_data_has_user_value(settings, kDurationKey);
        obs_data_release(settings);
    }
    spin->setValue(hasStoredDuration
                       ? loadTransitionKey(kDurationKey).toInt()
                       : obs_frontend_get_transition_duration());
    connect(spin, &QSpinBox::valueChanged, this, [this](int value) {
        saveTransitionKey(kDurationKey, QString::number(value));
    });
    durLayout->addWidget(spin, 1);
    auto *durAction = new QWidgetAction(menu);
    durAction->setDefaultWidget(durWidget);
    menu->addAction(durAction);

    QAction *propsAction = menu->addAction(
        QString::fromUtf8(obs_module_text("TransitionProperties")));
    {
        obs_source *sel = noneSelected ? nullptr : selectedTransition();
        bool hasProps = false;
        if (sel) {
            obs_properties_t *props = obs_source_properties(sel);
            obs_property_t *prop = obs_properties_first(props);
            hasProps = prop != nullptr;
            obs_properties_destroy(props);
            obs_source_release(sel);
        }
        propsAction->setEnabled(hasProps);
        if (hasProps) {
            connect(propsAction, &QAction::triggered, this, [this] {
                obs_source *sel = selectedTransition();
                if (sel) {
                    obs_frontend_open_source_properties(sel);
                    obs_source_release(sel);
                }
            });
        }
    }
    menu->addSeparator();

    QAction *copyAction =
        menu->addAction(QString::fromUtf8(obs_module_text("TransitionCopy")));
    connect(copyAction, &QAction::triggered, this, [this] {
        g_bufferName = loadTransitionKey(kTransKey);
        g_bufferDuration = loadTransitionKey(kDurationKey).toInt();
        g_bufferValid = true;
    });

    QAction *pasteAction =
        menu->addAction(QString::fromUtf8(obs_module_text("TransitionPaste")));
    pasteAction->setEnabled(g_bufferValid);
    connect(pasteAction, &QAction::triggered, this, [this] {
        saveTransitionKey(kTransKey, g_bufferName);
        saveTransitionKey(kDurationKey, QString::number(g_bufferDuration));
        refreshSelectorText();
    });
}

void ButtonBarPreview::setTabColors(const QStringList &colors)
{
    m_tabColors = colors;
    applyTabColors();
}

void ButtonBarPreview::setTabMembership(const QVector<bool> &membership)
{
    m_tabMembership = membership;
    applyTabColors();
}

void ButtonBarPreview::applyTabColors()
{
    const auto paint = [this](QPushButton *btn, int tabIndex) {
        if (!btn || tabIndex < 0 || tabIndex >= m_tabColors.size())
            return;
        const QColor on(m_tabColors.at(tabIndex));
        if (!on.isValid())
            return;
        const bool lit = tabIndex == 0 ||
                         (tabIndex < m_tabMembership.size() &&
                          m_tabMembership.at(tabIndex));
        const QString shown = lit ? on.name() : on.darker(350).name();
        QString border;
        if (lit) {
            const bool dark = obs_frontend_is_theme_dark();
            border = QStringLiteral("border:1px solid %1;")
                         .arg(dark ? QStringLiteral("#ffffff")
                                   : QStringLiteral("#000000"));
        }
        btn->setStyleSheet(QStringLiteral(
            "QPushButton{background-color:%1; border-radius:0px;%2}"
            "QPushButton:hover{background-color:%1;%2}"
            "QPushButton:pressed{background-color:%1;%2}")
                               .arg(shown, border));
    };
    for (int i = 0; i < kFillCountTop; i++)
        paint(m_fillTop[i], i);
    for (int i = 0; i < kFillCountBottom; i++)
        paint(m_fillBottom[i], kFillCountTop + i);
}
