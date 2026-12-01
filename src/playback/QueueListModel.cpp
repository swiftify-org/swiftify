/*
 * Swiftify, a spotify player for desktop
 * Copyright (C) 2026  shred0s
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#include "playback/QueueListModel.h"

#include <QHash>

#include <utility>

namespace swiftify {

QueueListModel::QueueListModel(QObject *parent)
    : QAbstractListModel(parent)
{
}

int QueueListModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_entries.size());
}

QVariant QueueListModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_entries.size()) {
        return {};
    }
    const QueueEntry &entry = m_entries.at(index.row());
    switch (role) {
    case SongRole: return QVariant::fromValue(entry.song);
    case InstanceIdRole: return entry.song.instanceId;
    case UserQueuedRole: return entry.userQueued;
    case SectionRole: return entry.userQueued ? QStringLiteral("queue") : QStringLiteral("context");
    default: return {};
    }
}

QHash<int, QByteArray> QueueListModel::roleNames() const
{
    return {
        {SongRole, "song"},
        {InstanceIdRole, "instanceId"},
        {UserQueuedRole, "userQueued"},
        {SectionRole, "section"},
    };
}

void QueueListModel::setEntries(const QList<QueueEntry> &entries)
{
    if (!applyAsEdits(entries)) {
        beginResetModel();
        m_entries = entries;
        endResetModel();
    }
    emit countChanged();
}

bool QueueListModel::applyAsEdits(const QList<QueueEntry> &entries)
{
    constexpr qsizetype kMaximumEdits = 64;

    QHash<quint64, qsizetype> next;
    next.reserve(entries.size());
    for (qsizetype row = 0; row < entries.size(); ++row) {
        const quint64 id = entries.at(row).song.instanceId;
        if (id == 0 || next.contains(id)) {
            return false;
        }
        next.insert(id, row);
    }

    qsizetype last = -1;
    qsizetype shared = 0;
    for (const QueueEntry &entry : std::as_const(m_entries)) {
        const auto found = next.constFind(entry.song.instanceId);
        if (found == next.cend()) {
            continue;
        }
        if (entries.at(*found).userQueued != entry.userQueued || *found <= last) {
            return false;
        }
        last = *found;
        ++shared;
    }
    const qsizetype edits = (m_entries.size() - shared) + (entries.size() - shared);
    if (shared == 0 || edits > kMaximumEdits) {
        return false;
    }

    for (qsizetype row = m_entries.size() - 1; row >= 0; --row) {
        const auto found = next.constFind(m_entries.at(row).song.instanceId);
        if (found == next.cend() || entries.at(*found).userQueued != m_entries.at(row).userQueued) {
            beginRemoveRows({}, int(row), int(row));
            m_entries.removeAt(row);
            endRemoveRows();
        }
    }
    for (qsizetype row = 0; row < entries.size(); ++row) {
        if (row < m_entries.size() && m_entries.at(row).song.instanceId == entries.at(row).song.instanceId
            && m_entries.at(row).userQueued == entries.at(row).userQueued) {
            m_entries[row] = entries.at(row);
            continue;
        }
        beginInsertRows({}, int(row), int(row));
        m_entries.insert(row, entries.at(row));
        endInsertRows();
    }
    if (!m_entries.isEmpty()) {
        emit dataChanged(index(0), index(int(m_entries.size()) - 1));
    }
    return true;
}

Song QueueListModel::at(int row) const
{
    return row >= 0 && row < m_entries.size() ? m_entries.at(row).song : Song {};
}

bool QueueListModel::isUserQueuedAt(int row) const
{
    return row >= 0 && row < m_entries.size() && m_entries.at(row).userQueued;
}

} // namespace swiftify
