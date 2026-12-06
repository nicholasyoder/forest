// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef NOTIFYHELPERS_H
#define NOTIFYHELPERS_H

#include <QByteArray>
#include <QImage>
#include <QString>
#include <QVariant>

namespace notifyhelpers {

// Spec body-markup -> safe Qt rich text: only b/i/u/a(http, https, mailto)/br survive.
QString sanitize_markup(const QString &body);

// Decode freedesktop image-data / image_data / icon_data fields or D-Bus struct (iiibiiay).
QImage decode_image_data(int width, int height, int rowstride, bool has_alpha,
                         int bits_per_sample, int channels, const QByteArray &data);
QImage decode_image_data(const QVariant &v);

} // namespace notifyhelpers

#endif // NOTIFYHELPERS_H
