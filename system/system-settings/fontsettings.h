// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef FONTSETTINGS_H
#define FONTSETTINGS_H

#include <QObject>

#include <forest-theme/foresttheme.h>
#include "../../library/pluginutills/settings_plugin_interface.h"

class FontSampleLabel;
class QFontComboBox;
class QLabel;
class QPushButton;
class QSpinBox;

class FontSettings : public QObject
{
    Q_OBJECT
public:
    FontSettings();

public slots:
    settings_page *get_settings_item() { return settings_item; }

private slots:
    void load_fonts();
    void save_ui_font();
    void save_fixed_font();
    void reset_defaults();

private:
    void apply_and_refresh(const foresttheme::FontSpec &uiSpec,
                           const foresttheme::FontSpec &fixedSpec);
    void update_preview(const foresttheme::FontSpec &uiSpec,
                        const foresttheme::FontSpec &fixedSpec);
    void update_reset_button(const foresttheme::FontSpec &uiSpec,
                             const foresttheme::FontSpec &fixedSpec);

    settings_page *settings_item = nullptr;
    QFontComboBox *ui_family_combo = nullptr;
    QSpinBox *ui_size_spin = nullptr;
    QFontComboBox *fixed_family_combo = nullptr;
    QSpinBox *fixed_size_spin = nullptr;
    QPushButton *reset_button = nullptr;

    QLabel *ui_preview_caption = nullptr;
    FontSampleLabel *ui_preview_heading = nullptr;
    FontSampleLabel *ui_preview_body = nullptr;
    FontSampleLabel *ui_preview_italic = nullptr;
    QLabel *fixed_preview_caption = nullptr;
    FontSampleLabel *fixed_preview_code = nullptr;
};

#endif // FONTSETTINGS_H
