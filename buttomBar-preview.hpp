#pragma once

#include <QStringList>
#include <QVector>
#include <QWidget>

class QPushButton;
class QToolButton;
struct obs_source;
struct obs_data;

class ButtonBarPreview : public QWidget
{
    Q_OBJECT

public:
    explicit ButtonBarPreview(QWidget *parent = nullptr);
    ~ButtonBarPreview() override;
    void setScene(obs_source *scene);
    void setTabColors(const QStringList &colors);
    void setTabMembership(const QVector<bool> &membership);

    QPushButton *toProgramButton() const { return m_toProgram; }
    QToolButton *selector() const { return m_selector; }
    QPushButton *fillButton(int row, int index) const
    {
        if (row == 0)
            return index >= 0 && index < 4 ? m_fillTop[index] : nullptr;
        return index >= 0 && index < 3 ? m_fillBottom[index] : nullptr;
    }
signals:
    void tabToggleRequested(int tabIndex);

private:
    void applyAndGoToProgram();
    void buildSelectorMenu();
    void applyTabColors();
    void refreshSelectorText();
    void saveTransitionKey(const char *key, const QString &value);
    QString loadTransitionKey(const char *key) const;
    obs_source *selectedTransition() const;

    obs_source *m_scene = nullptr;
    QPushButton *m_toProgram = nullptr;
    QToolButton *m_selector = nullptr;
    QPushButton *m_fillTop[4] = {};
    QPushButton *m_fillBottom[3] = {};
    QStringList m_tabColors;
    QVector<bool> m_tabMembership;
};

void removeTransitionCallback();
