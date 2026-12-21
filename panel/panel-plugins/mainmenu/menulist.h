// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef MENULIST_H
#define MENULIST_H

#include <QListView>

#include <optional>

class MenuModel;

// List of MenuEntry rows. Never takes focus: the highlighted row is plain state,
// moved by the menu's key handling or the mouse. Themes see the highlighted row
// as ::item:hover, and the checked or clicked one as ::item:pressed.
class MenuList : public QListView
{
    Q_OBJECT

public:
    // fitContents: size to show every row instead of scrolling.
    explicit MenuList(const QString &objectName, bool fitContents = false, QWidget *parent = nullptr);

    MenuModel *menuModel() const { return m_model; }

    int highlightedRow() const { return m_highlighted; }
    void setHighlightedRow(int row); // -1 for none
    int checkedRow() const { return m_checked; }
    void setCheckedRow(int row);
    int pressedRow() const { return m_pressed; }
    int rowsPerPage() const;

    // Forget the pointer, so rows appearing under it aren't highlighted until it moves.
    void resetMouse();

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

signals:
    void hovered(int row);
    void rowClicked(int row);
    void dragStarted(int row);
    void contextMenuRequested(int row, const QPoint &viewportPos);

protected:
    bool viewportEvent(QEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override { mousePressEvent(event); }

private:
    int rowAt(const QPoint &pos) const { return indexAt(pos).row(); }
    void updateRow(int row);

    MenuModel *m_model;
    bool m_fitContents;
    int m_highlighted = -1;
    int m_checked = -1;
    int m_pressed = -1;
    QPoint m_pressPos;
    std::optional<QPoint> m_mousePos;
};

#endif // MENULIST_H
