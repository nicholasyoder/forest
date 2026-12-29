// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef GEOMETRYMANAGER_H
#define GEOMETRYMANAGER_H

#include <QPointer>
#include <QScreen>
#include <QWidget>

namespace LayerShellQt {
class Window;
}

class GeometryManager : public QObject
{
    Q_OBJECT
public:
    explicit GeometryManager(QWidget *panel);
    ~GeometryManager();

public slots:
    void set_fixed_size(int size);
    void set_panel_edge(Qt::Edge edge);
    void set_reserve_screen_space(bool reserve);
    void update_geometry();
    void handle_geometry_change();
    void unmap();
    void set_collapsed(bool collapsed);
    // How much of its edge the panel takes up, and where; the rest is click-through
    // unless collapsed. 0 for all of it.
    void set_extent(int length, Qt::Alignment alignment);

public:
    int fixed_size() const { return fixed_panel_size; }
    Qt::Edge edge() const { return panel_edge; }
    bool is_collapsed() const { return collapsed; }
    QWidget *shell_widget() const { return shell; }

protected:
    bool eventFilter(QObject *object, QEvent *event) override;

private:
    void build_shell();
    void rebuild_shell();
    void apply_collapsed();
    void update_input_region();

    // Content widget (the panel); reparented into each new shell so its state survives.
    QWidget* panel_widget = nullptr;

    // Layer-shell top-level wrapping panel_widget. See build_shell().
    QWidget* shell = nullptr;
    QPointer<QScreen> shell_screen;

    LayerShellQt::Window* layer_window = nullptr;
    int fixed_panel_size = 0;
    int extent = 0;
    Qt::Alignment extent_alignment;
    Qt::Edge panel_edge = Qt::BottomEdge;
    bool reserve_screen_space = false;
    bool collapsed = false;
};

#endif // GEOMETRYMANAGER_H
