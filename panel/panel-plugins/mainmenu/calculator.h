// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef CALCULATOR_H
#define CALCULATOR_H

#include <QString>

#include <optional>

namespace calculator {

// Evaluates + - * / % ^ and parentheses, with an optional leading "=". Empty
// unless text is a complete expression with an operator and a finite result.
// Accepts "." and decimalPoint as the decimal separator.
std::optional<double> evaluate(const QString &text, QChar decimalPoint = QLatin1Char('.'));

// Rounded enough to hide binary fractions (0.1 + 0.2 is 0.3).
QString format(double value, QChar decimalPoint = QLatin1Char('.'));

} // namespace calculator

#endif // CALCULATOR_H
