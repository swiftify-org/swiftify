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

#pragma once

#include "spotify/SpotifyTypes.h"

#include <QAbstractListModel>
#include <QtQml/qqmlregistration.h>

namespace swiftify {

struct QueueEntry {
    Song song;
    bool userQueued = false;
};

/// the combined upcoming queue (user-queued songs first, then the playlist's
/// remaining songs) for a single virtualised ListView with section headers.
class QueueListModel : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Queue lists come from the player.")

    Q_PROPERTY(int count READ count NOTIFY countChanged FINAL)

public:
    enum Role {
        SongRole = Qt::UserRole + 1,
        InstanceIdRole,
        UserQueuedRole,
        SectionRole,
    };
    Q_ENUM(Role)

    explicit QueueListModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    int count() const { return int(m_entries.size()); }
    const QList<QueueEntry> &entries() const { return m_entries; }
    /// updates in place as removals and insertions whenever the surviving rows
    /// keep their order and section, so the queue view can animate transitions.
    void setEntries(const QList<QueueEntry> &entries);
    void clear() { setEntries({}); }

    Q_INVOKABLE swiftify::Song at(int row) const;
    Q_INVOKABLE bool isUserQueuedAt(int row) const;

signals:
    void countChanged();

private:
    bool applyAsEdits(const QList<QueueEntry> &entries);

    QList<QueueEntry> m_entries;
};

} // namespace swiftify
