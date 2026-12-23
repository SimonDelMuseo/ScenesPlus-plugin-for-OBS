#include <obs-frontend-api.h>
#include <obs-module.h>

#include <QApplication>
#include <QContextMenuEvent>
#include <QDrag>
#include <QEvent>
#include <QIcon>
#include <QLabel>
#include <QMimeData>
#include <QMouseEvent>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QEasingCurve>
#include <QPainter>
#include <QPaintEvent>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QRegularExpression>
#include <QVBoxLayout>

#include "buttomBar-preview.hpp"
#include "scene-card.hpp"
#include "scene-preview.hpp"

static const int kLabelHeight = 23;

namespace {
QColor parseCssColor(const QString &value)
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
    static const QRegularExpression rgbRe(
        QStringLiteral("rgba?\\(\\s*(\\d+)\\s*,\\s*(\\d+)\\s*,\\s*(\\d+)"
                       "(?:\\s*,\\s*([\\d.]+))?\\s*\\)"));
    const QRegularExpressionMatch rm = rgbRe.match(value);
    if (rm.hasMatch()) {
        QColor c(rm.captured(1).toInt(), rm.captured(2).toInt(),
                 rm.captured(3).toInt());
        if (!rm.captured(4).isEmpty()) {
            const double a = rm.captured(4).toDouble();
            if (a <= 1.0)
                c.setAlphaF(a);
            else
                c.setAlpha(qRound(a));
        }
        return c;
    }
    return QColor();
}

struct LabelRuleBg {
    bool exists = false;
    bool hasBg = false;
    QColor bg;
};

LabelRuleBg findLabelRuleBg(const QString &sheet,
                            const QString &selectorPat)
{
    LabelRuleBg r;
    const QRegularExpression block(
        selectorPat + QStringLiteral("[^{};]*\\{([^}]*)\\}"));
    QRegularExpressionMatch last;
    bool found = false;
    QRegularExpressionMatchIterator it = block.globalMatch(sheet);
    while (it.hasNext()) {
        last = it.next();
        found = true;
    }
    if (!found)
        return r;
    r.exists = true;

    const QRegularExpression bg(
        QStringLiteral("(?:background-color|background)\\s*:\\s*"
                       "([^;}]*)"));
    QRegularExpressionMatch lastBg;
    bool bgFound = false;
    QRegularExpressionMatchIterator bit = bg.globalMatch(last.captured(1));
    while (bit.hasNext()) {
        lastBg = bit.next();
        bgFound = true;
    }
    if (bgFound) {
        r.hasBg = true;
        r.bg = parseCssColor(lastBg.captured(1).trimmed());
    }
    return r;
}

struct ThemeTabColors {
    QColor program;
    QColor preview;
};

const ThemeTabColors &themeTabColors()
{
    static ThemeTabColors cache;
    static QString lastSheet;
    static bool loaded = false;

    const QString sheet = qApp ? qApp->styleSheet() : QString();
    if (loaded && sheet == lastSheet)
        return cache;
    lastSheet = sheet;
    loaded = true;
    cache = ThemeTabColors();

    const LabelRuleBg cls = findLabelRuleBg(
        sheet,
        QStringLiteral("(?:\\.|\\[class\\s*~?\\s*=\\s*[\"'])"
                       "label-preview-title[\"']?\\]?(?![\\w-])"));
    const LabelRuleBg progId =
        findLabelRuleBg(sheet,
                        QStringLiteral("#programLabel(?![\\w-])"));
    const LabelRuleBg prevId =
        findLabelRuleBg(sheet,
                        QStringLiteral("#previewLabel(?![\\w-])"));

    const auto painted = [](const LabelRuleBg &r) {
        return r.exists && r.hasBg && r.bg.isValid() && r.bg.alpha() > 0;
    };
    const QColor classBg = painted(cls) ? cls.bg : QColor();

    if (progId.exists && progId.hasBg)
        cache.program = painted(progId) ? progId.bg : QColor();
    else
        cache.program = classBg;

    if (prevId.exists && prevId.hasBg)
        cache.preview = painted(prevId) ? prevId.bg : QColor();
    else
        cache.preview = classBg;
    return cache;
}
}

SceneCard::SceneCard(obs_source *scene, const QString &sceneName,
                     QWidget *parent)
    : QFrame(parent)
{
    source = obs_source_get_ref(scene);

    setObjectName("sceneCard");
    setStyleSheet(QStringLiteral(
        "#sceneCard { border: 1px solid rgba(128, 128, 128, 064); }"
        "#sceneCard QLabel { font-size: 12px; padding-left: 2px; }"));
    setFixedSize(210, 184);

    setAcceptDrops(true);
    auto *labelRow = new QHBoxLayout();
    labelRow->setContentsMargins(0, 0, 0, 0);
    labelRow->setSpacing(0);

    nameLabel = new QLabel(sceneName, this);
    nameLabel->setFixedHeight(kLabelHeight);
    nameLabel->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    nameLabel->installEventFilter(this);
    labelRow->addWidget(nameLabel, 1);

    renameEdit = new QLineEdit(this);
    renameEdit->setFixedHeight(kLabelHeight);
    applyEditStyle();
    renameEdit->setVisible(false);
    renameEdit->installEventFilter(this);
    labelRow->insertWidget(0, renameEdit, 1);

    collapseButton = new QPushButton(this);
    collapseButton->setFixedSize(24, kLabelHeight);
    collapseButton->setFocusPolicy(Qt::NoFocus);
    collapseButton->setStyleSheet(QStringLiteral(
        "QPushButton { background: transparent; border: none; }"));
    collapseButton->setIconSize(QSize(14, 14));
    connect(collapseButton, &QPushButton::clicked, this,
            &SceneCard::toggleCollapsed);
    labelRow->addWidget(collapseButton);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addLayout(labelRow);

    bool startCollapsed = false;
    if (source) {
        obs_data_t *settings = obs_source_get_private_settings(source);
        startCollapsed = obs_data_get_bool(settings, "preview_collapsed");
        obs_data_release(settings);
    }

    preview = new ScenePreview(source, startCollapsed, this);
    preview->installEventFilter(this);
    layout->addWidget(preview);
    buttonBar = new ButtonBarPreview(this);
    buttonBar->setScene(source);
    layout->addWidget(buttonBar);

    connect(buttonBar, &ButtonBarPreview::tabToggleRequested, this,
            &SceneCard::tabToggleRequested);
    applyCollapseIcon();
    updateCardSize();

    nameLabel->winId();
    collapseButton->winId();
    connect(preview, &ScenePreview::displayCreated, this,
            &SceneCard::stackLabelsAbove);
}

SceneCard::~SceneCard()
{
    if (source)
        obs_source_release(source);
}

void SceneCard::updateCardSize()
{
    const int height = preview->isCollapsed() ? 67 : 184;
    if (this->height() != height) {
        setFixedSize(210, height);
        emit cardResized();
    }
}

int SceneCard::cardHeight() const
{
    return height();
}

void SceneCard::setCardHeight(int h)
{
    setFixedSize(210, h);
    emit cardResized();
}

void SceneCard::animateToHeight(int target)
{
    if (m_sizeAnim) {
        m_sizeAnim->disconnect(this);
        m_sizeAnim->stop();
        m_sizeAnim->deleteLater();
        m_sizeAnim = nullptr;
    }
    preview->setFlowHeightEnabled(false);

    const int start = height();
    if (start == target) {
        updateCardSize();
        return;
    }
    if (target > start)
        preview->setFlowHeightEnabled(true);

    auto *anim = new QPropertyAnimation(this, "cardHeight", this);
    anim->setDuration(250);
    anim->setEasingCurve(QEasingCurve::OutSine);
    anim->setStartValue(start);
    anim->setEndValue(target);
    connect(anim, &QPropertyAnimation::finished, this, [this, anim] {
        preview->setFlowHeightEnabled(false);
        if (m_sizeAnim == anim)
            m_sizeAnim = nullptr;
        anim->deleteLater();
    });
    m_sizeAnim = anim;
    anim->start();
}

void SceneCard::setTabColors(const QStringList &colors)
{
    buttonBar->setTabColors(colors);
}

void SceneCard::setTabMembership(const QVector<bool> &membership)
{
    buttonBar->setTabMembership(membership);
}

QString SceneCard::uuid() const
{
    return source ? QString::fromUtf8(obs_source_get_uuid(source))
                  : QString();
}

void SceneCard::setSceneRole(SceneRole role)
{
    if (m_role == role)
        return;
    m_role = role;

    nameLabel->setStyleSheet(
        m_role == SceneRole::None
            ? QString()
            : QStringLiteral("background: transparent;"));
    update();
}

QColor SceneCard::roleColor() const
{
    const ThemeTabColors &theme = themeTabColors();
    if (m_role == SceneRole::Program)
        return theme.program.isValid() ? theme.program
                                       : QColor(0xff, 0x44, 0x44);
    if (m_role == SceneRole::Preview)
        return theme.preview.isValid() ? theme.preview
                                       : QColor(0x16, 0xc4, 0x16);
    return QColor();
}

void SceneCard::applyEditStyle()
{
    const bool withRole = m_role != SceneRole::None;
    renameEdit->setStyleSheet(
        QStringLiteral(
            "QLineEdit { border: none; background: transparent; ")
        + (withRole ? QStringLiteral("color: #ffffff; }")
                    : QStringLiteral("}")));
}

void SceneCard::paintEvent(QPaintEvent *event)
{
    QFrame::paintEvent(event);
    if (m_role == SceneRole::None)
        return;
    const QColor color = roleColor();
    QPainter p(this);
    p.fillRect(QRect(0, 0, width(), kLabelHeight), color);

    QPen pen(color, 1);
    p.setPen(pen);
    p.drawRect(rect().adjusted(0, 0, -1, -1));
}

bool SceneCard::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == renameEdit) {
        switch (event->type()) {
        case QEvent::KeyPress: {
            auto *e = static_cast<QKeyEvent *>(event);
            if (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) {
                if (!m_canceling)
                    emit renameTextEntered(renameEdit->text());
                return true;
            }
            if (e->key() == Qt::Key_Escape) {
                m_canceling = true;
                emit renameCanceled();
                return true;
            }
            return false;
        }
        case QEvent::FocusOut:
            if (m_finishing || m_canceling) {
                m_canceling = false;
                return false;
            }
            if (renameEdit->isVisible())
                emit renameTextEntered(renameEdit->text());
            return false;
        default:
            return false;
        }
    }

    Q_UNUSED(watched);
    switch (event->type()) {
    case QEvent::MouseButtonPress: {
        auto *e = static_cast<QMouseEvent *>(event);
        if (e->button() == Qt::LeftButton) {
            m_pressPos = e->globalPosition().toPoint();
            m_dragging = false;
        }
        return false;
    }
    case QEvent::MouseMove: {
        auto *e = static_cast<QMouseEvent *>(event);
        if (e->buttons() & Qt::LeftButton)
            maybeStartDrag(e->globalPosition().toPoint());
        return true;
    }
    case QEvent::MouseButtonRelease: {
        auto *e = static_cast<QMouseEvent *>(event);
        if (e->button() == Qt::LeftButton) {
            if (!m_dragging)
                emit clicked();
            m_dragging = false;
        }
        return true;
    }
    case QEvent::MouseButtonDblClick:
        emit editRequested();
        return true;
    default:
        return false;
    }
}

void SceneCard::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        m_pressPos = event->globalPosition().toPoint();
        m_dragging = false;
        event->accept();
        return;
    }
    QFrame::mousePressEvent(event);
}

void SceneCard::mouseMoveEvent(QMouseEvent *event)
{
    if (event->buttons() & Qt::LeftButton)
        maybeStartDrag(event->globalPosition().toPoint());
    QFrame::mouseMoveEvent(event);
}

void SceneCard::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        if (!m_dragging)
            emit clicked();
        m_dragging = false;
        event->accept();
        return;
    }
    QFrame::mouseReleaseEvent(event);
}

void SceneCard::beginRename(const QString &text)
{
    m_canceling = false;
    m_finishing = false;
    renameEdit->setText(text);
    applyEditStyle();

    m_editBasePalette = renameEdit->palette();
    if (m_role != SceneRole::None) {
        QPalette p = m_editBasePalette;
        p.setColor(QPalette::Base, roleColor());
        p.setColor(QPalette::Text, Qt::white);
        p.setColor(QPalette::Highlight, roleColor().darker(120));
        p.setColor(QPalette::HighlightedText, Qt::white);
        renameEdit->setPalette(p);
    }

    nameLabel->setVisible(false);
    renameEdit->setVisible(true);
    renameEdit->setFocus();
    renameEdit->selectAll();
}

void SceneCard::setName(const QString &name)
{
    nameLabel->setText(name);
    if (renameEdit->isVisible())
        renameEdit->setText(name);
}

void SceneCard::endRename()
{
    if (!renameEdit->isVisible())
        return;
    m_finishing = true;
    renameEdit->setVisible(false);
    renameEdit->setPalette(m_editBasePalette);
    nameLabel->setVisible(true);
    m_finishing = false;
    m_canceling = false;
}

void SceneCard::dragEnterEvent(QDragEnterEvent *e)
{
    if (e->mimeData()->hasFormat(QStringLiteral(
            "application/x-qabstractitemmodeldatalist"))) {
        e->acceptProposedAction();
    } else {
        e->ignore();
    }
}

void SceneCard::dragMoveEvent(QDragMoveEvent *e)
{
    e->acceptProposedAction();
}

void SceneCard::dragLeaveEvent(QDragLeaveEvent *)
{
}

void SceneCard::dropEvent(QDropEvent *e)
{
    e->acceptProposedAction();
    emit dropRequested(mapToGlobal(e->position().toPoint()));
}

void SceneCard::maybeStartDrag(const QPoint &globalPos)
{
    if (m_dragging || !source)
        return;
    const QPoint delta = globalPos - m_pressPos;
    if (qAbs(delta.x()) + qAbs(delta.y()) <
        QApplication::startDragDistance())
        return;
    m_dragging = true;
    emit dragRequested(globalPos);
}

void SceneCard::contextMenuEvent(QContextMenuEvent *event)
{
    emit contextRequested(event->globalPos());
    event->accept();
}

void SceneCard::toggleCollapsed()
{
    const bool now = !preview->isCollapsed();
    preview->setCollapsed(now);

    if (source) {
        obs_data_t *settings = obs_source_get_private_settings(source);
        obs_data_set_bool(settings, "preview_collapsed", now);
        obs_data_release(settings);
    }
    applyCollapseIcon();
    animateToHeight(now ? 67 : 184);
}

void SceneCard::applyCollapseIcon()
{
    const bool dark = obs_frontend_is_theme_dark();
    const bool exp = preview->isCollapsed();

    const QString file = QStringLiteral(":/") +
                         (dark ? QStringLiteral("Dark")
                               : QStringLiteral("Light")) +
                         (exp ? QStringLiteral("Expand.svg")
                              : QStringLiteral("Collapse.svg"));
    QIcon icon;
    icon.addFile(file, QSize(), QIcon::Normal, QIcon::Off);
    if (icon.isNull())
        collapseButton->setText(exp ? QStringLiteral("+")
                                    : QStringLiteral("–"));
    else
        collapseButton->setIcon(icon);
}

void SceneCard::stackLabelsAbove()
{
    nameLabel->raise();
    collapseButton->raise();
}
