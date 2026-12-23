// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef SETTINGSBINDER_H
#define SETTINGSBINDER_H

#include <QHash>
#include <QPointer>
#include <QSettings>
#include <QTimer>
#include <QWidget>
#include <functional>

class ColorButton;
class QComboBox;

// Loads and saves controls through their USER property (QSpinBox value, QCheckBox checked,
// QComboBox currentText, ...). Only changed keys are written; saved rows flash "saved".
class SettingsBinder : public QObject {
    Q_OBJECT
public:
    struct Converter {
        std::function<QVariant(const QVariant&)> to_widget;
        std::function<QVariant(const QVariant&)> to_stored;
    };

    SettingsBinder(const QString &organization, const QString &application,
                   const QString &group = QString(), QObject *parent = nullptr);
    // For a panel applet instance: reloads it after saving. Saves to its own file, or to
    // QSettings("Forest", application) for single-instance applets.
    static SettingsBinder *for_applet(const QString &applet_id, QObject *parent,
                                      const QString &application = QString());

    void bind(QWidget *widget, const QString &key, const QVariant &default_value,
              const Converter &converter = Converter());
    // Control spanning several keys: load/save read and write the settings directly.
    template <typename W, typename Signal>
    void bind_custom(W *widget, Signal signal, std::function<void(QSettings&)> load,
                     std::function<void(QSettings&)> save){
        custom_loads[widget] = load;
        connect(widget, signal, this, [this, widget, save]{ changed(widget, save); });
        connect(widget, &QObject::destroyed, this, [this, widget]{ custom_loads.remove(widget); });
    }
    // Color stored as #AARRGGBB (reads legacy "r,g,b" + optional opacity key and QColor variants).
    void bind_color(ColorButton *button, const QString &color_key, const QColor &default_color,
                    const QString &legacy_opacity_key = QString());
    // Runs after each successful save.
    void set_callback(std::function<void()> callback){ saved_callback = callback; }
    // For hand-written controls: saves through write with the next batch and flashes row's row.
    void changed(QWidget *row, std::function<void(QSettings&)> write, bool immediate = true);

    // Combo storing item data instead of its text.
    static Converter item_data(QComboBox *combo);
    // Fraction stored, int percent shown.
    static Converter percent();

public slots:
    // Page-level connections still fire while loading; only saving is suppressed.
    void load();
    void flush();

private slots:
    void control_changed();

private:
    struct Binding {
        QString key;
        QVariant default_value;
        Converter converter;
    };

    QSettings *open_settings();
    void schedule(bool immediate);

    QString organization, application, group;
    QHash<QWidget*, Binding> bindings;
    QHash<QWidget*, std::function<void(QSettings&)>> custom_loads;
    QList<QPointer<QWidget>> dirty;
    QList<QPair<QPointer<QWidget>, std::function<void(QSettings&)>>> writers;
    std::function<void()> saved_callback;
    QTimer timer;
    bool loading = false;
};

#endif // SETTINGSBINDER_H
