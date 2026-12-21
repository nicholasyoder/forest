// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef SEARCHMATCH_H
#define SEARCHMATCH_H

#include <QList>
#include <QString>
#include <QStringList>

// Tiered, case- and accent-insensitive text matching for the main menu search.
namespace searchmatch {

enum Tier {
    ExactName = 1,
    NamePrefix,
    NameWordPrefix,
    Initials,      // "vsc" for Visual Studio Code
    CommandPrefix,
    Substring,     // of the name or command
    TermPrefix,    // a word of GenericName or Keywords
    Typo,          // one edit away from a name word prefix
    Subsequence,   // "ffox" for Firefox
    CommentPrefix,
    NoMatch,
};

// Folded text plus where each word starts in it (punctuation and camelCase split words).
struct WordText
{
    WordText() = default;
    explicit WordText(const QString &source);

    QString text;
    QList<qsizetype> starts;
};

// Everything searchable about one entry, folded once up front.
struct Target
{
    Target() = default;
    Target(const QString &name, const QString &command, const QStringList &terms = {}, const QString &comment = {});

    WordText name;
    QString initials;
    QString command;
    QList<WordText> terms;
    WordText comment;
};

struct Query
{
    explicit Query(const QString &text);

    QString phrase;
    QStringList words;
};

QString fold(const QString &text);

// The whole phrase's tier, or else the worst of its words' tiers.
Tier match(const Target &target, const Query &query);

} // namespace searchmatch

#endif // SEARCHMATCH_H
