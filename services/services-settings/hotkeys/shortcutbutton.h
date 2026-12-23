// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef SHORTCUTBUTTON_H
#define SHORTCUTBUTTON_H

#include <QKeyEvent>
#include <QPushButton>

// Shows a trigger (hotkeyconfig grammar); a click records a new one.
class ShortcutButton : public QPushButton {
    Q_OBJECT
public:
    explicit ShortcutButton(QWidget *parent = nullptr);
    ~ShortcutButton() override;

    void set_trigger(const QString &trigger);
    const QString &trigger() const { return current; }
    // Shown for an empty trigger.
    void set_empty_text(const QString &text);
    // Whether tapping Meta alone records "LOGO".
    void set_meta_tap_allowed(bool allowed) { meta_tap_allowed = allowed; }

    void end_capture();
    // Whether any button in the app is recording.
    static bool capturing();

signals:
    // Queue connections that may delete the button or open a dialog.
    void captured(const QString &trigger);

protected:
    // While capturing, takes every key press/release in the app.
    bool eventFilter(QObject *watched, QEvent *event) override;
    void focusOutEvent(QFocusEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private:
    void start_capture();
    void finish_capture(const QString &trigger);
    void handle_press(QKeyEvent *event);
    void handle_release(QKeyEvent *event);
    void show_trigger();

    QString current;
    QString empty_text;
    bool meta_tap_allowed = true;
    bool waiting_for_keys = false;
    bool meta_pending = false; // set while only Meta is held
};

#endif // SHORTCUTBUTTON_H
