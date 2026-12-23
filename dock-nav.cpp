#include <obs-frontend-api.h>
#include <obs-module.h>

#include <QApplication>
#include <QIcon>
#include <QMenu>
#include <QPainter>
#include <QPaintEvent>
#include <QPushButton>
#include <QRegularExpression>
#include <QSignalBlocker>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidgetAction>

#include "dock-nav.hpp"

static const char *kDefaultColor[7] = {
    "#6b6f76", "#d83a3a", "#e8952f", "#e8d02f",
    "#38b048", "#2f7fd8", "#8a4fd0"};

namespace {
QString resolveVar(const QString &sheet, const QString &name, int depth = 0)
{
    if (depth > 8)
        return QString();
    const QRegularExpression def(
        QRegularExpression::escape(name) +
        QStringLiteral("\\s*:\\s*([^;]+);"));
    const QRegularExpressionMatch m = def.match(sheet);
    if (!m.hasMatch())
        return QString();
    QString value = m.captured(1).trimmed();
    const QRegularExpression use(
        QStringLiteral("var\\(\\s*(--[\\w-]+)\\s*\\)"));
    QRegularExpressionMatch vm = use.match(value);
    while (vm.hasMatch()) {
        const QString inner = resolveVar(sheet, vm.captured(1), depth + 1);
        if (inner.isEmpty()) {
            value.clear();
            break;
        }
        value.replace(vm.capturedStart(), vm.capturedLength(), inner);
        vm = use.match(value);
    }
    return value.trimmed();
}

QColor toColor(const QString &sheet, const QString &value)
{
    static const QRegularExpression pal(
        QStringLiteral("^palette\\(\\s*(\\w+)\\s*\\)$"));
    const QRegularExpressionMatch pm = pal.match(value);
    if (pm.hasMatch()) {
        const QString role = pm.captured(1).toLower();
        QPalette::ColorRole cr = QPalette::NoRole;
        if (role == "highlight")       cr = QPalette::Highlight;
        else if (role == "button")     cr = QPalette::Button;
        else if (role == "mid")        cr = QPalette::Mid;
        else if (role == "dark")       cr = QPalette::Dark;
        else if (role == "window")     cr = QPalette::Window;
        else if (role == "base")       cr = QPalette::Base;
        else if (role == "text")       cr = QPalette::Text;
        if (cr != QPalette::NoRole && qApp)
            return qApp->palette().color(cr);
        return QColor();
    }
    const QColor direct(value);
    if (direct.isValid())
        return direct;
    static const QRegularExpression varUse(
        QStringLiteral("var\\(\\s*(--[\\w-]+)\\s*\\)"));
    const QRegularExpressionMatch vm = varUse.match(value);
    if (vm.hasMatch())
        return toColor(sheet, resolveVar(sheet, vm.captured(1)));
    return QColor();
}

QColor ThemePanelLineColor()
{
    static QColor cache;
    static QString lastSheet;
    static bool loaded = false;

    const QString sheet = qApp ? qApp->styleSheet() : QString();
    if (loaded && sheet == lastSheet)
        return cache;
    lastSheet = sheet;
    loaded = true;

    QColor result;
    static const QRegularExpression rule(
        QStringLiteral("QDockWidget::title\\s*\\{([^}]*)\\}"));
    const QRegularExpressionMatch m = rule.match(sheet);
    if (m.hasMatch()) {
        static const QRegularExpression bg(QStringLiteral(
            "(?:background-color|background)\\s*:\\s*([^;]+);"));
        const QRegularExpressionMatch b = bg.match(m.captured(1));
        if (b.hasMatch())
            result = toColor(sheet, b.captured(1).trimmed());
    }
    if (!result.isValid())
        result = toColor(sheet,
                         resolveVar(sheet, QStringLiteral("--border_color")));
    if (!result.isValid())
        result = QColor(0x80, 0x80, 0x80);
    cache = result;
    return cache;
}

class VLineBar : public QWidget
{
public:
    explicit VLineBar(QWidget *parent) : QWidget(parent)
    {
        setFixedWidth(1);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setPen(QPen(ThemePanelLineColor(), 1));
        p.drawLine(0, 0, 0, height() - 1);
    }
};

QColor ThemeTextColor()
{
    static QColor cache;
    static QString lastSheet;
    static bool loaded = false;

    const QString sheet = qApp ? qApp->styleSheet() : QString();
    if (loaded && sheet == lastSheet)
        return cache;
    lastSheet = sheet;
    loaded = true;

    QColor result =
        toColor(sheet, resolveVar(sheet, QStringLiteral("--text")));
    if (!result.isValid() && qApp)
        result = qApp->palette().color(QPalette::WindowText);
    if (!result.isValid())
        result = QColor(0xff, 0xff, 0xff);
    cache = result;
    return cache;
}

class TabButton : public QPushButton
{
public:
    explicit TabButton(QWidget *parent)
        : QPushButton(parent)
    {
    }

protected:
    void paintEvent(QPaintEvent *event) override
    {
        QPushButton::paintEvent(event);
        if (!isChecked())
            return;
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(ThemeTextColor(), 2));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(QRectF(1, 1, width() - 2.0, height() - 2.0),
                          4.0, 4.0);
    }
};
}

class DockEllipsis : public QPushButton
{
public:
    explicit DockEllipsis(QWidget *parent)
        : QPushButton(parent)
    {
    }
    void setDotColor(const QColor &color)
    {
        m_dot = color;
        update();
    }

protected:
    void paintEvent(QPaintEvent *event) override
    {
        QPushButton::paintEvent(event);
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(m_dot);
        const qreal cx = width() / 2.0;
        const qreal cy = height() / 2.0;
        const qreal r = 3.0;
        p.drawEllipse(QPointF(cx - 7.0, cy), r, r);
        p.drawEllipse(QPointF(cx, cy), r, r);
        p.drawEllipse(QPointF(cx + 7.0, cy), r, r);
    }
private:
    QColor m_dot{0xff, 0xff, 0xff};
};

static int NeededHeight(int visibleTabs, bool withEllipsis);

DockNav::DockNav(QWidget *parent)
    : QWidget(parent)
{
    setMinimumWidth(0);
    setMaximumWidth(kWidth);
    setMinimumHeight(NeededHeight(0, true));

    auto *row = new QHBoxLayout(this);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(0);
    auto *line = new VLineBar(this);
    row->addWidget(line);

    auto *content = new QWidget(this);
    auto *root = new QVBoxLayout(content);
    root->setContentsMargins(4, 5, 5, 5);
    root->setSpacing(4);

    for (int i = 0; i < 7; i++) {
        m_tabNames << (i == 0 ? tr("Todas")
                              : tr("Pestaña %1").arg(i));
        m_tabColors << QString::fromLatin1(kDefaultColor[i]);
        m_tabHasScenes << true;
        QPushButton *b = makeTabButton(i);
        m_tabButtons << b;
        root->addWidget(b, 0, Qt::AlignHCenter);
    }

    m_moreBtn = new DockEllipsis(this);
    m_moreBtn->setFixedSize(26, 26);
    m_moreBtn->setFocusPolicy(Qt::NoFocus);
    m_moreBtn->setToolTip(
        QString::fromUtf8(obs_module_text("NavMoreTabs")));
    m_moreBtn->setVisible(false);
    connect(m_moreBtn, &QPushButton::clicked, this,
            &DockNav::showTabPopup);
    root->addWidget(m_moreBtn, 0, Qt::AlignHCenter);
    root->addStretch(1);

    m_listBtn = makeModeButton(tr("Lista"), ViewMode::List);
    m_multiBtn = makeModeButton(tr("Grid (multiview)"), ViewMode::Multiview);
    m_columnsBtn = makeModeButton(tr("Column (multiview)"), ViewMode::Columns);
    root->addWidget(m_listBtn, 0, Qt::AlignHCenter);
    root->addWidget(m_columnsBtn, 0, Qt::AlignHCenter);
    root->addWidget(m_multiBtn, 0, Qt::AlignHCenter);
    refreshModeIcons();
    row->addWidget(content, 1);
}

QPushButton *DockNav::makeTabButton(int index)
{
    auto *b = new TabButton(this);
    b->setFixedSize(26, 26);
    b->setCheckable(true);
    b->setToolTip(m_tabNames.at(index));
    applyTabStyle(b, index);
    connect(b, &QPushButton::clicked, this,
            [this, index] { emit tabClicked(index); });
    return b;
}

void DockNav::applyTabStyle(QPushButton *button, int index)
{
    const bool hasScenes = index >= 0 && index < m_tabHasScenes.size() &&
                           m_tabHasScenes.at(index);
    const QString color =
        hasScenes ? m_tabColors.at(index)
                  : QColor(m_tabColors.at(index)).darker(350).name();
    button->setStyleSheet(QStringLiteral(
        "QPushButton{background-color:%1; color:#ffffff; border:none;"
        " border-radius:4px; font-weight:bold; padding:0px;"
        " min-width:26px; max-width:26px; height:26px;"
        " min-height:26px; max-height:26px;}"
        "QPushButton:checked{min-width:22px; max-width:22px;"
        " height:22px; min-height:22px; max-height:22px;}"
        "QPushButton:disabled{background-color:%1; color:#ffffff;}")
                              .arg(color));
    button->setToolTip(m_tabNames.at(index));
}

QPushButton *DockNav::makeModeButton(const QString &tip, ViewMode mode)
{
    auto *b = new QPushButton(this);
    b->setFixedSize(26, 26);
    b->setIconSize(QSize(18, 18));
    b->setCheckable(true);
    b->setFlat(true);
    b->setToolTip(tip);
    b->setStyleSheet(QStringLiteral(
        "QPushButton{background: transparent; border: 2px solid #16c416;"
        " border-radius: 4px; padding: 0px; icon-size: 18px;"
        " min-width: 22px; max-width: 22px; height: 22px;"
        " min-height: 22px; max-height: 22px;}"
        "QPushButton:hover{background: transparent;}"
        "QPushButton:pressed{background: transparent;}"
        "QPushButton:checked{border: 2px solid #FF4444;}"));
    connect(b, &QPushButton::clicked, this,
            [this, mode] { emit viewModeClicked(mode); });
    return b;
}

void DockNav::refreshModeIcons()
{
    const QString suffix =
        obs_frontend_is_theme_dark() ? QStringLiteral("_dark.svg")
                                     : QStringLiteral("_light.svg");
    const struct {
        QPushButton *btn;
        const char *stem;
    } modes[] = {{m_listBtn, "list"},
                 {m_multiBtn, "mutiview"},
                 {m_columnsBtn, "column"}};
    for (const auto &m : modes) {
        m.btn->setText(QString());
        m.btn->setIcon(QIcon(QStringLiteral(":/") +
                             QLatin1String(m.stem) + suffix));
    }
}

void DockNav::setActiveTab(int index)
{
    m_currentTab = index;
    for (int i = 0; i < m_tabButtons.size(); i++) {
        QPushButton *b = m_tabButtons.at(i);
        const QSignalBlocker blocker(b);
        b->setChecked(i == index);
        const int s = (i == index) ? 22 : 26;
        b->setFixedSize(s, s);
    }
    updateVisibleTabs();
}

void DockNav::setTabName(int index, const QString &name)
{
    if (index < 0 || index >= m_tabNames.size() || name.isEmpty())
        return;
    m_tabNames[index] = name;
    m_tabButtons.at(index)->setToolTip(name);
}

void DockNav::setTabColor(int index, const QString &color)
{
    if (index < 0 || index >= m_tabColors.size())
        return;
    if (!color.isEmpty())
        m_tabColors[index] = color;
    applyTabStyle(m_tabButtons.at(index), index);
    paintEllipsis();
}

void DockNav::setViewMode(ViewMode mode)
{
    const QList<QPushButton *> buttons = {m_listBtn, m_multiBtn,
                                          m_columnsBtn};
    for (int i = 0; i < buttons.size(); i++) {
        const QSignalBlocker blocker(buttons.at(i));
        buttons.at(i)->setChecked(i == int(mode));
    }
}

void DockNav::setColumnsEnabled(bool enabled)
{
    m_columnsBtn->setEnabled(enabled);
}

void DockNav::setTabHasScenes(int index, bool hasScenes)
{
    if (index < 0 || index >= m_tabButtons.size())
        return;
    if (index == 0)
        hasScenes = true;
    m_tabHasScenes[index] = hasScenes;
    m_tabButtons.at(index)->setEnabled(hasScenes);
    applyTabStyle(m_tabButtons.at(index), index);
}

static int NeededHeight(int visibleTabs, bool withEllipsis)
{
    const int buttons = 1  + visibleTabs +
                        (withEllipsis ? 1 : 0) + 3 ;
    return 10 + 26 * buttons + 4 * qMax(0, buttons - 1);
}

void DockNav::updateVisibleTabs()
{
    if (!m_moreBtn || m_tabButtons.isEmpty())
        return;

    const int kMax = m_tabButtons.size() - 1;
    int k = kMax;
    while (k > 0 && NeededHeight(k, k < kMax) > height())
        k--;
    m_visibleTabs = k;

    for (int i = 1; i < m_tabButtons.size(); i++)
        m_tabButtons.at(i)->setVisible(i <= k);
    const bool anyHidden = k < kMax;
    m_moreBtn->setVisible(anyHidden);

    const bool activeHidden =
        anyHidden && m_currentTab >= 1 && m_currentTab > k;
    if (activeHidden && !m_blinkTimer) {
        m_blinkTimer = new QTimer(this);
        connect(m_blinkTimer, &QTimer::timeout, this, [this] {
            m_blinkOn = !m_blinkOn;
            paintEllipsis();
        });
        m_blinkTimer->start(500);
    } else if (!activeHidden && m_blinkTimer) {
        m_blinkTimer->stop();
        m_blinkTimer->deleteLater();
        m_blinkTimer = nullptr;
        m_blinkOn = false;
    }
    paintEllipsis();
}

void DockNav::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    updateVisibleTabs();
}

void DockNav::showTabPopup()
{
    if (!m_moreBtn)
        return;
    QMenu menu(this);
    bool firstItem = true;
    for (int i = 1; i < m_tabButtons.size(); i++) {
        if (i <= m_visibleTabs)
            continue;
        QPushButton *b = makeTabButton(i);
        b->setChecked(i == m_currentTab);
        if (i == m_currentTab)
            b->setFixedSize(22, 22);
        b->setEnabled(m_tabHasScenes.at(i));
        connect(b, &QPushButton::clicked, &menu, &QMenu::close);
        auto *wrap = new QWidget(&menu);
        auto *lay = new QVBoxLayout(wrap);
        lay->setContentsMargins(0, firstItem ? 0 : 4, 0, 0);
        lay->setSpacing(0);
        lay->addWidget(b, 0, Qt::AlignHCenter);
        auto *wa = new QWidgetAction(&menu);
        wa->setDefaultWidget(wrap);
        menu.addAction(wa);
        firstItem = false;
    }
    static constexpr int kPopupGap = 8;
    menu.exec(m_moreBtn->mapToGlobal(
        QPoint(m_moreBtn->width() + kPopupGap, 0)));
}

void DockNav::paintEllipsis()
{
    if (!m_moreBtn)
        return;
    const bool activeHidden =
        m_currentTab >= 1 && m_currentTab > m_visibleTabs;
    const QColor tabColor =
        (m_currentTab >= 0 && m_currentTab < m_tabColors.size())
            ? QColor(m_tabColors.at(m_currentTab))
            : QColor();
    const QColor color = (activeHidden && m_blinkOn && tabColor.isValid())
                             ? tabColor
                             : ThemeTextColor();
    m_moreBtn->setStyleSheet(QStringLiteral(
        "QPushButton{background:transparent; border:none;"
        " border-radius:4px; padding:0px;}"
        "QPushButton:hover{background:rgba(128,128,128,60);}"));
    m_moreBtn->setDotColor(color);
}
