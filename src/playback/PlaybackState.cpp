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

#include "playback/PlaybackState.h"

#include <QDir>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <limits>

namespace swiftify::playbackstate {
namespace {
constexpr qsizetype maximumBytes = 4 * 1024 * 1024;

bool restorable(const Song &song)
{
    static const QRegularExpression spotify(QStringLiteral("^spotify:track:[A-Za-z0-9]{22}$"));
    if (spotify.match(song.uri).hasMatch()) return true;
    const QUrl url(song.uri);
    return url.isLocalFile() && url.userInfo().isEmpty() && url.query().isEmpty()
        && url.fragment().isEmpty() && QDir::isAbsolutePath(url.toLocalFile());
}

quint32 milliseconds(const QJsonValue &value)
{
    const double raw = value.toDouble(0);
    return raw >= 0 && raw <= std::numeric_limits<int>::max() ? quint32(raw) : 0;
}
}

QByteArray encode(const QList<Song> &queue, const QList<Song> &shuffled,
                  const QList<Song> &userQueue, const QList<Song> &history,
                  const Song &current, const std::optional<Song> &contextSong,
                  bool playingFromUserQueue,
                  quint32 positionMs, quint32 durationMs, bool shuffle, int repeat)
{
    if (!restorable(current)) return {};
    const Song &anchor = playingFromUserQueue && contextSong ? *contextSong : current;
    if (!restorable(anchor)) return {};
    auto found = std::find_if(queue.cbegin(), queue.cend(), [&](const Song &song) { return song.isSameInstance(anchor); });
    const int originalIndex = found == queue.cend() ? -1 : int(std::distance(queue.cbegin(), found));
    // Bound disk/memory usage on exceptionally large queues; retain a window
    // around the current occurrence, never accidentally omit the anchor song.
    const int start = std::max(0, originalIndex - maximumQueue / 2);
    const auto kept = originalIndex < 0 ? QList<Song> {anchor} : queue.mid(start, maximumQueue);
    QJsonArray items;
    QHash<quint64, int> indices;
    for (const Song &song : kept) {
        if (!restorable(song)) return {};
        indices.insert(song.instanceId, int(items.size()));
        items.append(song.toJson());
    }
    QJsonArray order;
    QSet<int> seen;
    for (const Song &song : shuffled) {
        const auto index = indices.constFind(song.instanceId);
        if (index != indices.cend() && !seen.contains(index.value())) {
            order.append(index.value());
            seen.insert(index.value());
        }
    }
    // A snapshot with shuffle enabled must contain a complete permutation.
    for (int index = 0; index < items.size(); ++index) if (!seen.contains(index)) order.append(index);
    QJsonArray queued;
    for (const Song &song : userQueue.mid(0, maximumQueue)) {
        if (restorable(song)) queued.append(song.toJson());
    }
    QJsonArray previous;
    for (const Song &song : history.mid(std::max(0, int(history.size()) - 100))) {
        if (!restorable(song)) continue;
        const auto index = indices.constFind(song.instanceId);
        previous.append(index != indices.cend()
            ? QJsonObject {{QStringLiteral("queueIndex"), index.value()}}
            : QJsonObject {{QStringLiteral("song"), song.toJson()}});
    }
    const quint32 duration = durationMs > 0 ? durationMs : quint32(std::max(0, current.durationMs));
    auto state = QJsonObject {
        {QStringLiteral("version"), 1}, {QStringLiteral("queue"), items},
        {QStringLiteral("currentIndex"), originalIndex < 0 ? 0 : originalIndex - start},
        {QStringLiteral("shuffledOrder"), order}, {QStringLiteral("history"), previous},
        {QStringLiteral("positionMs"), qint64(duration > 0 ? std::min(positionMs, duration) : positionMs)},
        {QStringLiteral("durationMs"), qint64(duration)}, {QStringLiteral("shuffle"), shuffle},
        {QStringLiteral("repeat"), std::clamp(repeat, 0, 2)}};
    if (!queued.isEmpty()) state.insert(QStringLiteral("userQueue"), queued);
    if (playingFromUserQueue) state.insert(QStringLiteral("currentSong"), current.toJson());
    const QByteArray bytes = QJsonDocument(state).toJson(QJsonDocument::Compact);
    return bytes.size() <= maximumBytes ? bytes : QByteArray();
}

std::optional<Snapshot> decode(const QByteArray &bytes)
{
    if (bytes.isEmpty() || bytes.size() > maximumBytes) return {};
    QJsonParseError error;
    const auto document = QJsonDocument::fromJson(bytes, &error);
    if (error.error != QJsonParseError::NoError || !document.isObject()) return {};
    const auto object = document.object();
    if (object.value(QStringLiteral("version")).toInt(-1) != 1) return {};
    const auto items = object.value(QStringLiteral("queue")).toArray();
    const int currentIndex = object.value(QStringLiteral("currentIndex")).toInt(-1);
    if (items.isEmpty() || items.size() > maximumQueue || currentIndex < 0 || currentIndex >= items.size()) return {};
    Snapshot state;
    state.currentIndex = currentIndex;
    for (const auto &value : items) {
        const Song song = Song::fromJson(value.toObject());
        if (!restorable(song)) return {};
        state.queue.append(song);
    }
    const auto order = object.value(QStringLiteral("shuffledOrder")).toArray();
    QSet<int> seen;
    if (order.size() != items.size()) return {};
    for (const auto &value : order) {
        const int index = value.toInt(-1);
        if (index < 0 || index >= items.size() || seen.contains(index)) return {};
        seen.insert(index);
        state.shuffled.append(state.queue.at(index));
    }
    if (object.contains(QStringLiteral("userQueue"))) {
        const auto rawUserQueue = object.value(QStringLiteral("userQueue"));
        if (!rawUserQueue.isArray()) return {};
        const auto queued = rawUserQueue.toArray();
        if (queued.size() > maximumQueue) return {};
        for (const auto &value : queued) {
            const Song song = Song::fromJson(value.toObject());
            if (!restorable(song)) return {};
            state.userQueue.append(song);
        }
    }
    if (object.contains(QStringLiteral("currentSong"))) {
        const auto rawCurrent = object.value(QStringLiteral("currentSong"));
        if (!rawCurrent.isObject()) return {};
        const Song song = Song::fromJson(rawCurrent.toObject());
        if (!restorable(song)) return {};
        state.currentSong = song;
    }
    const auto previous = object.value(QStringLiteral("history")).toArray();
    if (previous.size() > 100) return {};
    for (const auto &value : previous) {
        const auto entry = value.toObject();
        const int index = entry.value(QStringLiteral("queueIndex")).toInt(-1);
        if (index >= 0 && index < state.queue.size()) {
            state.history.append(state.queue.at(index));
            continue;
        }
        const Song song = Song::fromJson(entry.value(QStringLiteral("song")).toObject());
        if (restorable(song)) state.history.append(song);
    }
    state.durationMs = milliseconds(object.value(QStringLiteral("durationMs")));
    const int fallbackDuration = state.currentSong ? state.currentSong->durationMs : state.queue.at(currentIndex).durationMs;
    if (state.durationMs == 0) state.durationMs = quint32(std::max(0, fallbackDuration));
    state.positionMs = milliseconds(object.value(QStringLiteral("positionMs")));
    if (state.durationMs > 0) state.positionMs = std::min(state.positionMs, state.durationMs);
    state.shuffle = object.value(QStringLiteral("shuffle")).toBool();
    state.repeat = std::clamp(object.value(QStringLiteral("repeat")).toInt(), 0, 2);
    return state;
}

} // namespace swiftify::playbackstate
