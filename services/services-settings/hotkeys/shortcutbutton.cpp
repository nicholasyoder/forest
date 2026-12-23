// SPDX-License-Identifier: LGPL-3.0-or-later

#include "shortcutbutton.h"

#include "forestbus.h"
#include "hotkeyconfig.h"
#include "shortcutsinhibitor.h"

#include <QApplication>

namespace {

ShortcutButton *active_button = nullptr;

bool is_meta_key(int key){
    return key == Qt::Key_Meta || key == Qt::Key_Super_L || key == Qt::Key_Super_R;
}

bool is_modifier_key(int key){
    return is_meta_key(key) || key == Qt::Key_Control || key == Qt::Key_Shift || key == Qt::Key_Alt
        || key == Qt::Key_AltGr || key == Qt::Key_CapsLock || key == Qt::Key_NumLock
        || key == Qt::Key_ScrollLock || key == Qt::Key_Hyper_L || key == Qt::Key_Hyper_R;
}

}

ShortcutButton::ShortcutButton(QWidget *parent) : QPushButton(parent), empty_text(QStringLiteral("Click to set")){
    ShortcutsInhibitor::instance();
    connect(this, &QPushButton::clicked, this, &ShortcutButton::start_capture);
    show_trigger();
}

ShortcutButton::~ShortcutButton(){
    end_capture(); // hotkeys never stay paused
}

void ShortcutButton::set_trigger(const QString &trigger){
    current = trigger;
    if (!waiting_for_keys) show_trigger();
}

void ShortcutButton::set_empty_text(const QString &text){
    empty_text = text;
    if (!waiting_for_keys) show_trigger();
}

bool ShortcutButton::capturing(){
    return active_button != nullptr;
}

void ShortcutButton::show_trigger(){
    setText(current.isEmpty() ? empty_text : hotkeyconfig::triggerDisplay(current));
}

void ShortcutButton::start_capture(){
    if (waiting_for_keys) return;
    if (active_button) active_button->end_capture();
    active_button = this;
    waiting_for_keys = true;
    meta_pending = false;
    setFocus();
    setText("Press keys (Esc cancels)");
    qApp->installEventFilter(this);
    // Forest's own hotkeys, then the compositor's.
    forestbus::callAsync(forestbus::hotkeys, QStringLiteral("pauseHotkeys"));
    ShortcutsInhibitor::instance()->inhibit(this);
}

void ShortcutButton::end_capture(){
    if (!waiting_for_keys) return;
    waiting_for_keys = false;
    active_button = nullptr;
    qApp->removeEventFilter(this);
    ShortcutsInhibitor::instance()->release();
    forestbus::callAsync(forestbus::hotkeys, QStringLiteral("resumeHotkeys"));
    setToolTip(QString());
    show_trigger();
}

void ShortcutButton::finish_capture(const QString &trigger){
    current = trigger;
    end_capture();
    emit captured(trigger);
}

void ShortcutButton::focusOutEvent(QFocusEvent *event){
    end_capture();
    QPushButton::focusOutEvent(event);
}

void ShortcutButton::hideEvent(QHideEvent *event){
    end_capture();
    QPushButton::hideEvent(event);
}

bool ShortcutButton::eventFilter(QObject *watched, QEvent *event){
    if (waiting_for_keys && (event->type() == QEvent::KeyPress || event->type() == QEvent::KeyRelease)){
        // Other windows' keys aren't ours to eat.
        if (auto *widget = qobject_cast<QWidget *>(watched); widget && widget->window() != window()) return false;
        auto *key_event = static_cast<QKeyEvent *>(event);
        if (event->type() == QEvent::KeyPress) handle_press(key_event);
        else handle_release(key_event);
        return true;
    }
    return QPushButton::eventFilter(watched, event);
}

// Records the key's xkb keysym (nativeVirtualKey) so F-keys, media keys etc. work.
void ShortcutButton::handle_press(QKeyEvent *event){
    if (event->isAutoRepeat()) return;
    const int key = event->key();
    if (is_modifier_key(key)){
        meta_pending = is_meta_key(key); // Meta+Shift etc. is not a bare tap
        return;
    }
    meta_pending = false;

    const Qt::KeyboardModifiers mods = event->keyCombination().keyboardModifiers();
    if (key == Qt::Key_Escape && mods == Qt::NoModifier){
        end_capture(); // restores the previous shortcut
        return;
    }

    const QString candidate = hotkeyconfig::triggerFromKeysym(mods, event->nativeVirtualKey());
    if (candidate.isEmpty()){
        setText("Unsupported key, try again");
        return;
    }
    if (const QString refusal = hotkeyconfig::triggerRefusal(candidate); !refusal.isEmpty()){
        setText("Needs Ctrl, Alt or Meta, try again");
        setToolTip(refusal);
        return;
    }
    finish_capture(candidate);
}

// A lone Meta tap is a bare "LOGO" trigger.
void ShortcutButton::handle_release(QKeyEvent *event){
    if (event->isAutoRepeat() || !is_meta_key(event->key()) || !meta_pending) return;
    meta_pending = false;
    if (meta_tap_allowed) finish_capture(QStringLiteral("LOGO"));
}
