// SPDX-License-Identifier: LGPL-3.0-or-later

#include "searchmatch.h"

#include <QVarLengthArray>

#include <algorithm>

namespace searchmatch {

namespace {

constexpr qsizetype kMinInitials = 2;
constexpr qsizetype kMinSubstring = 3;
constexpr qsizetype kMinTypo = 4;
constexpr qsizetype kMinSubsequence = 3;
constexpr qsizetype kMaxGap = 3; // characters skipped between two matched ones

bool isWordChar(QChar c)
{
    return c.isLetterOrNumber() || c.isMark() || c.isSurrogate();
}

bool startsWord(const QString &s, qsizetype i)
{
    if (!isWordChar(s[i]) || s[i].isMark() || s[i].isLowSurrogate())
        return false;
    if (i == 0 || !isWordChar(s[i - 1]))
        return true;
    if (!s[i].isUpper())
        return false;
    return s[i - 1].isLower() || (s[i - 1].isUpper() && i + 1 < s.size() && s[i + 1].isLower());
}

template <typename Predicate>
bool anyWord(const WordText &words, Predicate matches)
{
    return std::any_of(words.starts.cbegin(), words.starts.cend(),
                       [&](qsizetype start) { return matches(QStringView(words.text).sliced(start)); });
}

bool hasWordPrefix(const WordText &words, const QString &query)
{
    return anyWord(words, [&](QStringView word) { return word.startsWith(query); });
}

// Is some prefix of text within one insertion, deletion, substitution or swap of query?
bool isTypoOfPrefix(QStringView query, QStringView text)
{
    const auto [q, t] = std::mismatch(query.cbegin(), query.cend(), text.cbegin(), text.cend());
    const QStringView restQuery = query.sliced(q - query.cbegin());
    const QStringView restText = text.sliced(t - text.cbegin());
    if (restQuery.isEmpty() || restText.startsWith(restQuery.sliced(1)))
        return true; // exact prefix, or an extra character typed
    if (restText.isEmpty())
        return false;
    if (restText.sliced(1).startsWith(restQuery) || restText.sliced(1).startsWith(restQuery.sliced(1)))
        return true; // one missing or wrong
    return restQuery.size() >= 2 && restText.size() >= 2 && restQuery[0] == restText[1]
        && restQuery[1] == restText[0] && restText.sliced(2).startsWith(restQuery.sliced(2));
}

bool isSubsequence(QStringView query, QStringView text)
{
    if (query.isEmpty() || text.isEmpty() || query[0] != text[0])
        return false;
    // Every position the query so far can end at; greedy matching would miss some within kMaxGap.
    QVarLengthArray<qsizetype, 32> ends{0};
    for (const QChar c : query.sliced(1)) {
        QVarLengthArray<qsizetype, 32> next;
        for (const qsizetype end : std::as_const(ends)) {
            const qsizetype last = std::min(end + 1 + kMaxGap, text.size() - 1);
            for (qsizetype i = end + 1; i <= last; ++i) {
                if (text[i] == c && (next.isEmpty() || next.last() < i))
                    next.append(i);
            }
        }
        if (next.isEmpty())
            return false;
        ends = next;
    }
    return true;
}

Tier matchText(const Target &target, const QString &query)
{
    if (target.name.text == query)
        return ExactName;
    if (target.name.text.startsWith(query))
        return NamePrefix;
    if (hasWordPrefix(target.name, query))
        return NameWordPrefix;
    if (query.size() >= kMinInitials && target.initials.startsWith(query))
        return Initials;
    if (target.command.startsWith(query))
        return CommandPrefix;
    if (query.size() >= kMinSubstring && (target.name.text.contains(query) || target.command.contains(query)))
        return Substring;
    if (std::any_of(target.terms.cbegin(), target.terms.cend(),
                    [&](const WordText &term) { return hasWordPrefix(term, query); }))
        return TermPrefix;
    if (query.size() >= kMinTypo
        && anyWord(target.name, [&](QStringView word) { return isTypoOfPrefix(query, word); }))
        return Typo;
    if (query.size() >= kMinSubsequence
        && anyWord(target.name, [&](QStringView word) { return isSubsequence(query, word); }))
        return Subsequence;
    if (hasWordPrefix(target.comment, query))
        return CommentPrefix;
    return NoMatch;
}

} // namespace

QString fold(const QString &text)
{
    if (std::all_of(text.cbegin(), text.cend(), [](QChar c) { return c.unicode() < 0x80; }))
        return text.toLower();
    QString folded = text.normalized(QString::NormalizationForm_D);
    folded.removeIf([](QChar c) { return c.category() == QChar::Mark_NonSpacing; });
    return folded.toCaseFolded();
}

WordText::WordText(const QString &source)
{
    // Composed, so an accent never sits between a letter and the case change after it.
    const QString s = source.simplified().normalized(QString::NormalizationForm_C);
    qsizetype done = 0;
    for (qsizetype i = 0; i < s.size(); ++i) {
        if (!startsWord(s, i))
            continue;
        text += fold(s.sliced(done, i - done));
        starts.append(text.size());
        done = i;
    }
    text += fold(s.sliced(done));
}

Target::Target(const QString &nameText, const QString &commandText, const QStringList &termTexts,
               const QString &commentText)
    : name(nameText), command(fold(commandText)), comment(commentText)
{
    for (const qsizetype start : std::as_const(name.starts)) {
        if (start < name.text.size())
            initials += name.text[start];
    }
    for (const QString &term : termTexts) {
        if (!term.isEmpty())
            terms.append(WordText(term));
    }
}

Query::Query(const QString &text)
    : phrase(fold(text.simplified())), words(phrase.split(QLatin1Char(' '), Qt::SkipEmptyParts))
{
}

Tier match(const Target &target, const Query &query)
{
    if (query.phrase.isEmpty())
        return NoMatch;
    const Tier whole = matchText(target, query.phrase);
    if (whole != NoMatch || query.words.size() < 2)
        return whole;
    Tier worst = ExactName;
    for (const QString &word : query.words) {
        worst = std::max(worst, matchText(target, word));
        if (worst == NoMatch)
            break;
    }
    return worst;
}

} // namespace searchmatch
