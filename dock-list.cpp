#include <obs-frontend-api.h>
#include <obs-module.h>

#include <QKeySequence>
#include <QLineEdit>
#include <QListWidget>
#include <QMainWindow>
#include <QMessageBox>
#include <QShortcut>
#include <QTimer>
#include <QVBoxLayout>

#include "dock-list.hpp"
#include "scene-menu.hpp"

ListPanel::ListPanel(QWidget *parent)
    : QFrame(parent)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    m_list = new QListWidget(this);
    m_list->setFrameShape(QFrame::NoFrame);
    m_list->setFrameShadow(QFrame::Plain);
    m_list->setSpacing(0);
    layout->addWidget(m_list);
    connect(m_list, &QListWidget::currentItemChanged, this,
            &ListPanel::onSceneSelected);

    m_menu = new SceneMenu(this);
    m_list->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_list, &QWidget::customContextMenuRequested, this,
            [this](const QPoint &pos) { m_menu->execFor(m_list, pos); });
    connect(m_menu, &SceneMenu::renameRequested, this, [this] {
        QTimer::singleShot(0, this, &ListPanel::startRenameEditing);
    });
    connect(m_menu, &SceneMenu::removeRequested, this,
            &ListPanel::requestRemove);
    connect(m_menu, &SceneMenu::duplicateCreated, this,
            &ListPanel::duplicateCreated);

    connect(m_list, &QListWidget::itemDoubleClicked, this,
            [this](QListWidgetItem *item) {
                m_list->setCurrentItem(item);
                startRenameEditing();
            });

    m_list->setDragDropMode(QAbstractItemView::InternalMove);
    connect(m_list->model(), &QAbstractItemModel::rowsMoved, this,
            [this](const QModelIndex &, int, int, const QModelIndex &,
                   int) { emit orderChanged(); });

    auto *renameShortcut = new QShortcut(QKeySequence(Qt::Key_F2), m_list);
    connect(renameShortcut, &QShortcut::activated, this,
            &ListPanel::startRenameEditing);
    auto *deleteShortcut = new QShortcut(QKeySequence(Qt::Key_Delete), m_list);
    connect(deleteShortcut, &QShortcut::activated, this,
            &ListPanel::requestRemove);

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
            &ListPanel::commitRename);
}

void ListPanel::onSceneSelected(QListWidgetItem *cur, QListWidgetItem *)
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

void ListPanel::moveSelectedByDelta(int delta)
{
    QListWidgetItem *item = m_list->currentItem();
    if (!item)
        return;
    const int to = qBound(0, m_list->row(item) + delta, m_list->count() - 1);
    moveSelectedToRow(to);
}

void ListPanel::moveSelectedToRow(int to)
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
    emit orderChanged();
}

void ListPanel::startRenameEditing()
{
    QListWidgetItem *item = m_list->currentItem();
    if (!item || m_renaming)
        return;
    m_renaming = true;
    m_renameOriginal = item->text();
    m_list->openPersistentEditor(item);
    item->setSelected(true);

    QTimer::singleShot(0, this, [this] {
        auto *edit = m_list->findChild<QLineEdit *>();
        if (!edit)
            return;
        edit->setFocus();
        edit->selectAll();
        connect(edit, &QLineEdit::editingFinished, this, [this] {
            QListWidgetItem *it = m_list->currentItem();
            if (!it || !m_list->isPersistentEditorOpen(it))
                return;
            auto *editor = m_list->findChild<QLineEdit *>();
            if (editor)
                it->setText(editor->text());
            QTimer::singleShot(0, this, [this] {
                QListWidgetItem *cur = m_list->currentItem();
                if (cur && m_list->isPersistentEditorOpen(cur))
                    m_list->closePersistentEditor(cur);
                m_renaming = false;
            });
        });
    });
}

void ListPanel::commitRename(QListWidgetItem *item)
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

void ListPanel::requestRemove()
{
    if (!m_list->currentItem() || m_renaming)
        return;
    emit removeRequested();
}

void ListPanel::removeSelected()
{
    if (!m_list->currentItem() || m_renaming)
        return;
    auto *main = static_cast<QMainWindow *>(obs_frontend_get_main_window());
    QAction *native =
        main ? main->findChild<QAction *>("actionRemoveScene") : nullptr;
    if (native)
        native->trigger();
}

void ListPanel::populate(const QStringList &names)
{
    m_syncing = true;
    m_list->clear();
    for (const QString &name : names) {
        auto *item = new QListWidgetItem(name);
        item->setFlags(item->flags() | Qt::ItemIsEditable);
        m_list->addItem(item);
    }
    m_syncing = false;
}

QStringList ListPanel::names() const
{
    QStringList out;
    for (int i = 0; i < m_list->count(); i++)
        out << m_list->item(i)->text();
    return out;
}

bool ListPanel::contains(const QString &name) const
{
    return !m_list->findItems(name, Qt::MatchExactly).isEmpty();
}

int ListPanel::rowOf(const QString &name) const
{
    const QList<QListWidgetItem *> hits =
        m_list->findItems(name, Qt::MatchExactly);
    return hits.isEmpty() ? -1 : m_list->row(hits.first());
}

void ListPanel::moveItemAfter(const QString &name, const QString &afterName)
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

void ListPanel::selectByName(const QString &name)
{
    const QList<QListWidgetItem *> hits =
        m_list->findItems(name, Qt::MatchExactly);
    if (hits.isEmpty())
        return;
    const bool wasSyncing = m_syncing;
    m_syncing = true;
    m_list->setCurrentItem(hits.first());
    m_syncing = wasSyncing;
}

void ListPanel::renameItem(const QString &from, const QString &to)
{
    const QList<QListWidgetItem *> hits =
        m_list->findItems(from, Qt::MatchExactly);
    if (!hits.isEmpty())
        hits.first()->setText(to);
}

int ListPanel::currentRow() const
{
    return m_list->currentRow();
}

int ListPanel::count() const
{
    return m_list->count();
}
