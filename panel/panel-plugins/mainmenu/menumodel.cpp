// SPDX-License-Identifier: LGPL-3.0-or-later

#include "menumodel.h"

#include <QSet>

#include <optional>

namespace {

constexpr int kMaxSteps = 32; // beyond this a reset is cheaper

struct Step
{
    enum Type { Remove, Move, Insert } type;
    qsizetype row;
    qsizetype from = 0; // Move only
};

// Steps turning `from` into `to`, or nothing if there are too many.
std::optional<QList<Step>> diff(QStringList from, const QStringList &to)
{
    QList<Step> steps;
    const QSet<QString> wanted(to.cbegin(), to.cend());
    for (qsizetype i = from.size() - 1; i >= 0; --i) {
        if (wanted.contains(from[i]))
            continue;
        steps.append({Step::Remove, i});
        from.removeAt(i);
        if (steps.size() > kMaxSteps)
            return std::nullopt;
    }
    for (qsizetype i = 0; i < to.size(); ++i) {
        if (i < from.size() && from[i] == to[i])
            continue;
        const qsizetype old = from.indexOf(to[i], i);
        if (old < 0) {
            steps.append({Step::Insert, i});
            from.insert(i, to[i]);
        } else {
            steps.append({Step::Move, i, old});
            from.move(old, i);
        }
        if (steps.size() > kMaxSteps)
            return std::nullopt;
    }
    return steps;
}

QStringList keys(const QList<MenuEntry> &entries)
{
    QStringList keys;
    keys.reserve(entries.size());
    for (const MenuEntry &entry : entries)
        keys.append(entry.key);
    return keys;
}

} // namespace

void MenuModel::setEntries(const QList<MenuEntry> &entries)
{
    const std::optional<QList<Step>> steps = diff(keys(m_entries), keys(entries));
    if (!steps) {
        beginResetModel();
        m_entries = entries;
        endResetModel();
        return;
    }

    for (const Step &step : *steps) {
        const int row = int(step.row);
        switch (step.type) {
        case Step::Remove:
            beginRemoveRows({}, row, row);
            m_entries.removeAt(row);
            endRemoveRows();
            break;
        case Step::Move:
            beginMoveRows({}, int(step.from), int(step.from), {}, row);
            m_entries.move(step.from, row);
            endMoveRows();
            break;
        case Step::Insert:
            beginInsertRows({}, row, row);
            m_entries.insert(row, entries.at(row));
            endInsertRows();
            break;
        }
    }
    for (int row = 0; row < m_entries.size(); ++row) {
        const bool same = m_entries.at(row).text == entries.at(row).text
            && m_entries.at(row).detail == entries.at(row).detail;
        m_entries[row] = entries.at(row);
        if (!same)
            emit dataChanged(index(row), index(row));
    }
}

const MenuEntry *MenuModel::entry(int row) const
{
    return row >= 0 && row < m_entries.size() ? &m_entries.at(row) : nullptr;
}

int MenuModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_entries.size());
}

QVariant MenuModel::data(const QModelIndex &index, int role) const
{
    const MenuEntry *e = index.isValid() ? entry(index.row()) : nullptr;
    if (!e)
        return {};
    switch (role) {
    case Qt::DisplayRole:
        return e->text;
    case DetailRole:
        return e->detail;
    case Qt::DecorationRole: {
        if (e->kind != MenuEntry::App)
            return e->icon;
        auto it = m_appIcons.constFind(e->key);
        if (it == m_appIcons.cend())
            it = m_appIcons.insert(e->key, e->file.icon(QIcon::fromTheme(QStringLiteral("application-x-executable"))));
        return *it;
    }
    default:
        return {};
    }
}
