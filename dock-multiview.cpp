#include <obs-frontend-api.h>
#include <obs-module.h>

#include <QKeySequence>
#include <QDrag>
#include <QLineEdit>
#include <QListWidget>
#include <QMainWindow>
#include <QMessageBox>
#include <QShortcut>
#include <QScrollBar>
#include <QStyledItemDelegate>
#include <QPainter>
#include <QTimer>
#include <QVBoxLayout>
#include <QWheelEvent>

#include "dock-multiview.hpp"
#include "scene-card.hpp"
#include "scene-menu.hpp"

class CardItemDelegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    void paint(QPainter *, const QStyleOptionViewItem &,
               const QModelIndex &) const override
    {
    }
};

MultiviewPanel::MultiviewPanel(QWidget *parent)
    : QFrame(parent)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    m_list = new QListWidget(this);
    m_list->setViewMode(QListView::IconMode);
    m_list->setMovement(QListView::Static);
    m_list->setResizeMode(QListView::Adjust);
    m_list->setFlow(QListView::LeftToRight);
    m_list->setWrapping(true);
    m_list->setSpacing(2);
    m_list->setGridSize(QSize(214, 188));
    m_list->setFrameShape(QFrame::NoFrame);
    m_list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_list->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_list->viewport()->installEventFilter(this);
    m_list->setContextMenuPolicy(Qt::CustomContextMenu);
    m_delegate = new CardItemDelegate(m_list);
    m_list->setItemDelegate(m_delegate);
    layout->addWidget(m_list);
    connect(m_list, &QListWidget::currentItemChanged, this,
            &MultiviewPanel::onSceneSelected);

    m_menu = new SceneMenu(this);
    connect(m_list, &QWidget::customContextMenuRequested, this,
            [this](const QPoint &pos) { m_menu->execFor(m_list, pos); });
    connect(m_menu, &SceneMenu::renameRequested, this,
            [this](const QString &) { startRenameEditing(); });
    connect(m_menu, &SceneMenu::removeRequested, this,
            &MultiviewPanel::requestRemove);
    connect(m_menu, &SceneMenu::duplicateCreated, this,
            &MultiviewPanel::duplicateCreated);

    connect(m_list, &QListWidget::itemDoubleClicked, this,
            [this](QListWidgetItem *item) {
                m_list->setCurrentItem(item);
                startRenameEditing();
            });

    m_list->setDragDropMode(QAbstractItemView::InternalMove);
    m_list->setAcceptDrops(true);
    m_list->setDropIndicatorShown(true);
    connect(m_list->model(), &QAbstractItemModel::rowsMoved, this,
            [this](const QModelIndex &, int, int, const QModelIndex &,
                   int) {
                for (int i = 0; i < m_list->count(); i++)
                    attachCard(m_list->item(i));
                emit orderChanged();
            });

    auto *renameShortcut = new QShortcut(QKeySequence(Qt::Key_F2), m_list);
    connect(renameShortcut, &QShortcut::activated, this,
            &MultiviewPanel::startRenameEditing);
    auto *deleteShortcut = new QShortcut(QKeySequence(Qt::Key_Delete),
                                         m_list);
    connect(deleteShortcut, &QShortcut::activated, this,
            &MultiviewPanel::requestRemove);
    auto *scUp = new QShortcut(QKeySequence(Qt::Key_U), m_list);
    connect(scUp, &QShortcut::activated, this,
            [this] { moveSelectedByDelta(-1); });
    auto *scDown = new QShortcut(QKeySequence(Qt::Key_D), m_list);
    connect(scDown, &QShortcut::activated, this,
            [this] { moveSelectedByDelta(1); });
    auto *scTop = new QShortcut(QKeySequence(Qt::Key_T), m_list);
    connect(scTop, &QShortcut::activated, this,
            [this] { moveSelectedToRow(0); });
    auto *scBottom = new QShortcut(QKeySequence(Qt::Key_B), m_list);
    connect(scBottom, &QShortcut::activated, this, [this] {
        if (m_list->count() > 0)
            moveSelectedToRow(m_list->count() - 1);
    });

    connect(m_menu, &SceneMenu::moveRequested, this, [this](int mode) {
        if (m_list->count() == 0 || !m_list->currentItem())
            return;
        switch (mode) {
        case 0:
            moveSelectedByDelta(-1);
            break;
        case 1:
            moveSelectedByDelta(1);
            break;
        case 2:
            moveSelectedToRow(0);
            break;
        case 3:
            moveSelectedToRow(m_list->count() - 1);
            break;
        }
    });
    connect(m_list, &QListWidget::itemChanged, this,
            &MultiviewPanel::commitRename);
}

void MultiviewPanel::onSceneSelected(QListWidgetItem *cur, QListWidgetItem *)
{
    emit selectionChanged();
    if (m_syncing || !cur)
        return;

    obs_source_t *scene =
        obs_get_source_by_name(cur->text().toUtf8().constData());
    if (!scene)
        return;

    if (obs_frontend_preview_program_mode_active())
        obs_frontend_set_current_preview_scene(scene);
    else
        obs_frontend_set_current_scene(scene);
    obs_source_release(scene);
}

void MultiviewPanel::moveSelectedByDelta(int delta)
{
    QListWidgetItem *item = m_list->currentItem();
    if (!item)
        return;
    const int to = qBound(0, m_list->row(item) + delta, m_list->count() - 1);
    moveSelectedToRow(to);
}

void MultiviewPanel::moveSelectedToRow(int to)
{
    if (m_renaming)
        return;

    QListWidgetItem *item = m_list->currentItem();
    if (!item)
        return;
    const int from = m_list->row(item);
    if (to == from)
        return;

    m_syncing = true;
    m_list->takeItem(from);
    m_list->insertItem(to, item);
    m_list->setCurrentItem(item);
    m_syncing = false;
    attachCard(item);
    emit orderChanged();
}

void MultiviewPanel::startRenameEditing()
{
    QListWidgetItem *item = m_list->currentItem();
    if (!item || m_renaming)
        return;
    auto *card = qobject_cast<SceneCard *>(m_list->itemWidget(item));
    if (!card)
        return;

    m_renaming = true;
    m_renameOriginal = item->text();
    card->beginRename(item->text());
}

void MultiviewPanel::commitRename(QListWidgetItem *item)
{
    if (!m_renaming || !item)
        return;
    m_renaming = false;

    const QString from = m_renameOriginal;
    const QString to = item->text().trimmed();
    if (to == from)
        return;

    bool duplicate = false;
    if (obs_source_t *existing =
            obs_get_source_by_name(to.toUtf8().constData())) {
        duplicate = true;
        obs_source_release(existing);
    }
    if (to.isEmpty() || duplicate) {
        QMessageBox::warning(
            this, QString::fromUtf8(obs_module_text("MultiviewPanelName")),
            QString::fromUtf8(
                obs_module_text(duplicate ? "RenameExists" : "RenameEmpty")));
        item->setText(from);
        return;
    }

    if (to != from) {
        obs_source_t *scene =
            obs_get_source_by_name(from.toUtf8().constData());
        if (scene) {
            obs_source_set_name(scene, to.toUtf8().constData());
            obs_source_release(scene);
            emit sceneRenamed(from, to);
        }
    }
}

void MultiviewPanel::requestRemove()
{
    if (!m_list->currentItem() || m_renaming)
        return;
    emit removeRequested();
}

void MultiviewPanel::setColumnsMode(bool enabled)
{
    m_list->setFlow(enabled ? QListView::TopToBottom
                            : QListView::LeftToRight);
    m_list->setGridSize(enabled ? QSize() : QSize(214, 188));
    m_list->viewport()->update();
}

void MultiviewPanel::populate(const QStringList &names)
{
    if (m_list->count() == names.size() && !names.isEmpty()) {
        QStringList oldNames;
        for (int i = 0; i < m_list->count(); ++i)
            oldNames << m_list->item(i)->text();
        if (oldNames == names) {
            m_syncing = true;
            for (int i = 0; i < names.size(); ++i) {
                QListWidgetItem *it = m_list->item(i);
                if (it->text() != names[i])
                    it->setText(names[i]);
                if (auto *card = qobject_cast<SceneCard *>(
                        m_list->itemWidget(it)))
                    card->setName(names[i]);
                attachCard(it);
            }
            m_syncing = false;
            return;
        }
    }

    m_syncing = true;
    m_list->clear();
    for (const QString &name : names) {
        auto *item = new QListWidgetItem(name);
        item->setFlags(item->flags() | Qt::ItemIsEditable);
        item->setSizeHint(QSize(216, 190));
        m_list->addItem(item);
        attachCard(item);
    }
    m_syncing = false;
}

void MultiviewPanel::setTabMembership(
    std::function<bool(const QString &, int)> fn)
{
    m_tabMembership = std::move(fn);
    refreshTabIndicators();
}

QVector<bool> MultiviewPanel::computeMembership(const QString &uuid) const
{
    QVector<bool> mem(7, false);
    mem[0] = true;
    for (int tab = 1; tab < mem.size(); tab++)
        mem[tab] = m_tabMembership && m_tabMembership(uuid, tab);
    return mem;
}

void MultiviewPanel::refreshTabIndicators()
{
    for (int r = 0; r < m_list->count(); r++) {
        QListWidgetItem *item = m_list->item(r);
        if (!item)
            continue;
        auto *card = qobject_cast<SceneCard *>(m_list->itemWidget(item));
        if (!card)
            continue;
        card->setTabMembership(computeMembership(card->uuid()));
    }
}

void MultiviewPanel::releaseObsState()
{
    if (!m_list)
        return;
    m_syncing = true;
    m_list->clear();
    m_syncing = false;
}

bool MultiviewPanel::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_list->viewport() && event->type() == QEvent::Wheel) {
        auto *wheel = static_cast<QWheelEvent *>(event);
        if (!wheel->pixelDelta().isNull())
            return QFrame::eventFilter(watched, event);

        const QPoint angle = wheel->angleDelta();
        if (!angle.isNull()) {
            static const int kStep = 48;
            const bool useVertical = qAbs(angle.y()) >= qAbs(angle.x());
            QScrollBar *bar = useVertical ? m_list->verticalScrollBar()
                                          : m_list->horizontalScrollBar();
            const int delta = useVertical ? angle.y() : angle.x();
            if (bar)
                bar->setValue(bar->value() - delta * kStep / 120);
        }
        event->accept();
        return true;
    }
    return QFrame::eventFilter(watched, event);
}

void MultiviewPanel::attachCard(QListWidgetItem *item)
{
    if (!item || m_list->itemWidget(item))
        return;
    obs_source_t *scene =
        obs_get_source_by_name(item->text().toUtf8().constData());
    if (!scene)
        return;
    auto *card = new SceneCard(scene, item->text(), m_list);
    obs_source_release(scene);
    card->setTabColors(m_tabColors);
    card->setTabMembership(computeMembership(card->uuid()));

    connect(card, &SceneCard::clicked, this, [this, item] {
        m_list->setCurrentItem(item);
    });
    connect(card, &SceneCard::editRequested, this, [this, item] {
        m_list->setCurrentItem(item);
        startRenameEditing();
    });
    connect(card, &SceneCard::contextRequested, this,
            [this, item](const QPoint &global) {
                m_list->setCurrentItem(item);
                const QPoint listPos = m_list->mapFromGlobal(global);
                m_menu->execFor(m_list, listPos);
            });
    connect(card, &SceneCard::cardResized, this, [this, item] {
        if (auto *c = qobject_cast<SceneCard *>(m_list->itemWidget(item)))
            item->setSizeHint(c->size());
        m_list->doItemsLayout();
    });
    connect(card, &SceneCard::dragRequested, this,
            [this, item](const QPoint &) { startItemDrag(item); });
    connect(card, &SceneCard::dropRequested, this,
            &MultiviewPanel::handleGridDrop, Qt::UniqueConnection);

    connect(card, &SceneCard::renameTextEntered, this,
            [this, card, item](const QString &text) {
                if (m_list->row(item) < 0) {
                    m_renaming = false;
                    return;
                }
                card->endRename();
                const bool identical = item->text() == text;
                item->setText(text);
                if (identical)
                    m_renaming = false;
                if (m_renaming)
                    m_renaming = false;
                card->setName(item->text());
            });
    connect(card, &SceneCard::renameCanceled, this, [this, card] {
        card->endRename();
        m_renaming = false;
    });
    connect(card, &QObject::destroyed, this, [this] {
        if (m_renaming)
            QTimer::singleShot(0, this, [this] { m_renaming = false; });
    });

    connect(card, &SceneCard::tabToggleRequested, this,
            [this, item](int tabIndex) {
                if (m_list->row(item) < 0)
                    return;
                emit tabToggleRequested(tabIndex, item->text());
            });

    m_list->setItemWidget(item, card);
    item->setSizeHint(card->size());
    updateSceneRoles();
}

void MultiviewPanel::handleGridDrop(const QPoint &globalPos)
{
    QListWidgetItem *moving = m_list->currentItem();
    if (!moving)
        return;

    const QPoint vp = m_list->viewport()->mapFromGlobal(globalPos);
    QListWidgetItem *target = m_list->itemAt(vp);
    if (!target || target == moving)
        return;
    const int from = m_list->row(moving);
    const QRect tr = m_list->visualItemRect(target);
    int to = m_list->row(target) + ((vp.x() > tr.center().x()) ? 1 : 0);

    const bool wasSyncing = m_syncing;
    m_syncing = true;
    m_list->takeItem(from);
    if (from < to)
        to--;
    m_list->insertItem(to, moving);
    m_list->setCurrentItem(moving);
    m_syncing = wasSyncing;

    attachCard(moving);
    updateSceneRoles();
    emit orderChanged();
}

void MultiviewPanel::startItemDrag(QListWidgetItem *item)
{
    if (!item)
        return;
    m_list->setCurrentItem(item);

    auto *drag = new QDrag(this);
    const QModelIndex idx = m_list->indexFromItem(item);
    drag->setMimeData(m_list->model()->mimeData({idx}));
    if (auto *card = qobject_cast<SceneCard *>(m_list->itemWidget(item)))
        drag->setPixmap(card->grab());
    drag->exec(Qt::MoveAction);
}

QStringList MultiviewPanel::names() const
{
    QStringList out;
    for (int i = 0; i < m_list->count(); i++)
        out << m_list->item(i)->text();
    return out;
}

bool MultiviewPanel::contains(const QString &name) const
{
    return !m_list->findItems(name, Qt::MatchExactly).isEmpty();
}

int MultiviewPanel::rowOf(const QString &name) const
{
    const QList<QListWidgetItem *> hits =
        m_list->findItems(name, Qt::MatchExactly);
    return hits.isEmpty() ? -1 : m_list->row(hits.first());
}

void MultiviewPanel::moveItemAfter(const QString &name,
                                   const QString &afterName)
{
    const QList<QListWidgetItem *> hits =
        m_list->findItems(name, Qt::MatchExactly);
    const QList<QListWidgetItem *> base =
        m_list->findItems(afterName, Qt::MatchExactly);
    if (hits.isEmpty() || base.isEmpty() || hits.first() == base.first())
        return;

    QListWidgetItem *item = hits.first();
    const bool wasSyncing = m_syncing;
    m_syncing = true;
    m_list->takeItem(m_list->row(item));
    m_list->insertItem(m_list->row(base.first()) + 1, item);
    m_list->setCurrentItem(item);
    m_syncing = wasSyncing;
}

void MultiviewPanel::selectByName(const QString &name)
{
    const QList<QListWidgetItem *> hits =
        m_list->findItems(name, Qt::MatchExactly);
    if (hits.isEmpty())
        return;
    const bool wasSyncing = m_syncing;
    m_syncing = true;
    m_list->setCurrentItem(hits.first());
    m_list->scrollToItem(hits.first());
    m_syncing = wasSyncing;
}

int MultiviewPanel::currentRow() const
{
    return m_list->currentRow();
}

int MultiviewPanel::count() const
{
    return m_list->count();
}

void MultiviewPanel::updateSceneRoles()
{
    QString program;
    if (obs_source_t *s = obs_frontend_get_current_scene()) {
        program = QString::fromUtf8(obs_source_get_name(s));
        obs_source_release(s);
    }

    QString preview;
    if (obs_frontend_preview_program_mode_active()) {
        if (obs_source_t *s = obs_frontend_get_current_preview_scene()) {
            preview = QString::fromUtf8(obs_source_get_name(s));
            obs_source_release(s);
        }
    }

    for (int i = 0; i < m_list->count(); i++) {
        auto *card = qobject_cast<SceneCard *>(
            m_list->itemWidget(m_list->item(i)));
        if (!card)
            continue;
        const QString name = m_list->item(i)->text();
        if (name == program)
            card->setSceneRole(SceneCard::SceneRole::Program);
        else if (name == preview)
            card->setSceneRole(SceneCard::SceneRole::Preview);
        else
            card->setSceneRole(SceneCard::SceneRole::None);
    }
    m_list->viewport()->update();
}
