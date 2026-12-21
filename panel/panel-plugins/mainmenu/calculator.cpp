// SPDX-License-Identifier: LGPL-3.0-or-later

#include "calculator.h"

#include <cmath>
#include <limits>

namespace {

// Each recursion consumes a character, so this also bounds the stack.
constexpr qsizetype kMaxLength = 200;
constexpr double kInvalid = std::numeric_limits<double>::quiet_NaN();

// Errors are NaN, which every operation passes on.
class Parser
{
public:
    Parser(QStringView text, QChar decimalPoint) : m_text(text), m_decimalPoint(decimalPoint) {}

    double parse()
    {
        const double value = sum();
        skipSpaces();
        return m_pos == m_text.size() && m_hasOperator ? value : kInvalid;
    }

private:
    void skipSpaces()
    {
        while (m_pos < m_text.size() && m_text[m_pos].isSpace())
            ++m_pos;
    }

    // Consumes and returns the next character if it is one of chars, else null.
    QChar take(QStringView chars)
    {
        skipSpaces();
        if (m_pos >= m_text.size() || !chars.contains(m_text[m_pos]))
            return {};
        return m_text[m_pos++];
    }

    QChar takeOperator(QStringView chars)
    {
        const QChar op = take(chars);
        m_hasOperator |= !op.isNull();
        return op;
    }

    double sum()
    {
        double value = product();
        for (QChar op = takeOperator(u"+-\u2212"); !op.isNull(); op = takeOperator(u"+-\u2212")) {
            const double rhs = product();
            value = op == u'+' ? value + rhs : value - rhs;
        }
        return value;
    }

    double product()
    {
        double value = signedValue();
        for (QChar op = takeOperator(u"*/%\u00d7\u00f7"); !op.isNull(); op = takeOperator(u"*/%\u00d7\u00f7")) {
            const double rhs = signedValue();
            if (op == u'*' || op == u'\u00d7')
                value *= rhs;
            else if (op == u'%')
                value = std::fmod(value, rhs);
            else
                value /= rhs;
        }
        return value;
    }

    double signedValue()
    {
        const QChar sign = take(u"+-\u2212");
        if (!sign.isNull())
            return sign == u'+' ? signedValue() : -signedValue();
        return power();
    }

    double power()
    {
        const double base = primary();
        if (takeOperator(u"^").isNull())
            return base;
        const double exponent = signedValue();
        // pow(1, NaN) and pow(NaN, 0) are 1, which would hide an error.
        return std::isnan(base) || std::isnan(exponent) ? kInvalid : std::pow(base, exponent);
    }

    double primary()
    {
        if (!take(u"(").isNull()) {
            const double value = sum();
            return take(u")").isNull() ? kInvalid : value;
        }
        QString number;
        bool hasPoint = false;
        for (; m_pos < m_text.size(); ++m_pos) {
            const QChar c = m_text[m_pos];
            if (c >= u'0' && c <= u'9') {
                number += c;
            } else if (!hasPoint && (c == u'.' || c == m_decimalPoint)) {
                number += u'.';
                hasPoint = true;
            } else {
                break;
            }
        }
        bool ok = false;
        const double value = number.toDouble(&ok);
        return ok ? value : kInvalid;
    }

    QStringView m_text;
    QChar m_decimalPoint;
    qsizetype m_pos = 0;
    bool m_hasOperator = false;
};

} // namespace

std::optional<double> calculator::evaluate(const QString &text, QChar decimalPoint)
{
    QStringView expression = QStringView(text).trimmed();
    if (expression.startsWith(u'='))
        expression = expression.sliced(1);
    if (expression.size() > kMaxLength)
        return std::nullopt;
    const double value = Parser(expression, decimalPoint).parse();
    return std::isfinite(value) ? std::optional(value) : std::nullopt;
}

QString calculator::format(double value, QChar decimalPoint)
{
    if (value == 0)
        value = 0; // no "-0"
    return QString::number(value, 'g', 12).replace(u'.', decimalPoint);
}
