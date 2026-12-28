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

#include "playback/PlaybackController.h"

#include "app/ErrorCenter.h"
#include "app/Settings.h"
#include "core/PlaybackCore.h"
#ifdef SWIFTIFY_HAS_LOCAL_VIDEO
#include "playback/LocalVideoPlayer.h"
#endif
#include "spotify/SpotifySession.h"
#include "playback/PlaybackState.h"

#include <QCoreApplication>
#include <QLoggingCategory>
#include <QPointer>
#include <QQmlEngine>
#include <QRandomGenerator>

#include <QCoroTimer>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <iterator>
#include <utility>

namespace swiftify {

Q_LOGGING_CATEGORY(lcPlayer, "swiftify.player", QtInfoMsg)

namespace {

PlaybackController *s_instance = nullptr;

const QString kCatchphrase = QStringLiteral("i mean i guess bro");
const QString kVolumeKey = QStringLiteral("playerVolume");
const QString kVolumeBeforeMuteKey = QStringLiteral("playerVolumeBeforeMute");
const QString kPlaybackStateKey = QStringLiteral("lastPlaybackState");

/// a restart is offered after this much of a song has played
constexpr quint32 kRestartThresholdMs = 3'000;

} // namespace

PlaybackController::PlaybackController(PlaybackCore *core, SpotifySession *session, Settings *settings,
                                       ErrorCenter *errors, QObject *parent)
    : QObject(parent)
    , m_core(core)
    , m_session(session)
    , m_settings(settings)
    , m_errors(errors)
    , m_upNext(new SongListModel(this))
    , m_userQueueModel(new SongListModel(this))
    , m_queueEntries(new QueueListModel(this))
    , m_previouslyPlayed(new SongListModel(this))
    , m_lyricsModel(new LyricsModel(this))
{
    if (!s_instance) {
        s_instance = this;
    }

    m_pollTimer.setInterval(250);
    connect(&m_pollTimer, &QTimer::timeout, this, &PlaybackController::pollPlayback);
    m_sleepTimer.setInterval(250);
    connect(&m_sleepTimer, &QTimer::timeout, this, &PlaybackController::sleepTimerTick);

    const double storedVolume = std::clamp(m_settings->value(kVolumeKey, 0.75).toDouble(), 0.0, 1.0);
    m_volume = storedVolume;
    m_volumeBeforeMute = std::clamp(
        m_settings->value(kVolumeBeforeMuteKey, storedVolume > 0.01 ? storedVolume : 0.75).toDouble(), 0.01, 1.0);
    try {
        m_core->setVolume(float(m_volume));
    } catch (const SpotifyError &) {
    }

    const auto updateVisualizers = [this] {
        m_visualizersEnabled = m_settings->anyVisualizerEnabled();
        updatePlaybackWorkers();
    };
    m_visualizersEnabled = m_settings->anyVisualizerEnabled();
    connect(m_settings, &Settings::crossfadeEnabledChanged, this, [this] { preloadNextTrack(); });
    connect(m_settings, &Settings::visualizersEnabledChanged, this, updateVisualizers);
    connect(m_settings, &Settings::playerBarVisualizerChanged, this, updateVisualizers);
    connect(m_settings, &Settings::trackListVisualizerChanged, this, updateVisualizers);
    connect(m_settings, &Settings::immersiveVisualizerChanged, this, updateVisualizers);
    connect(m_session, &SpotifySession::playbackConnected, this, [this] {
        try {
            m_core->setVolume(float(m_volume));
        } catch (const SpotifyError &) {
        }
    });
    connect(m_session, &SpotifySession::loggedOut, this, &PlaybackController::reset);

    restorePlaybackState();
    m_checkpointTimer.setInterval(5000);
    connect(&m_checkpointTimer, &QTimer::timeout, this, &PlaybackController::savePlaybackState);
    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(150);
    connect(&m_saveTimer, &QTimer::timeout, this, &PlaybackController::savePlaybackState);
    connect(this, &PlaybackController::currentSongChanged, this, &PlaybackController::schedulePlaybackSave);
    connect(this, &PlaybackController::queueChanged, this, &PlaybackController::schedulePlaybackSave);
    connect(this, &PlaybackController::shuffleChanged, this, &PlaybackController::schedulePlaybackSave);
    connect(this, &PlaybackController::repeatModeChanged, this, &PlaybackController::schedulePlaybackSave);
    connect(this, &PlaybackController::playingChanged, this, [this] {
        if (m_playing) m_checkpointTimer.start();
        else m_checkpointTimer.stop();
        schedulePlaybackSave();
    });
    connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit, this, &PlaybackController::savePlaybackState);
    connect(m_core, &PlaybackCore::remoteTrackStarted, this, &PlaybackController::adoptRemoteSong);
    connect(m_core, &PlaybackCore::remotePlayingChanged, this, &PlaybackController::followRemotePlaying);
    connect(m_core, &PlaybackCore::remoteVolumeChanged, this, &PlaybackController::followRemoteVolume);
}

PlaybackController::~PlaybackController()
{
    savePlaybackState();
    m_playbackRequest.cancel();
    m_lyricsRequest.cancel();
    if (s_instance == this) {
        s_instance = nullptr;
    }
}

void PlaybackController::restorePlaybackState()
{
    const auto state = playbackstate::decode(m_settings->value(kPlaybackStateKey).toByteArray());
    if (!state) return;
    m_queue = state->queue;
    m_shuffledQueue = state->shuffled;
    m_userQueue = state->userQueue;
    m_history = state->history;
    m_shuffle = state->shuffle;
    m_repeatMode = RepeatMode(state->repeat);
    m_contextSong = m_queue.at(state->currentIndex);
    if (state->currentSong) {
        m_currentSong = *state->currentSong;
        m_playingFromUserQueue = true;
    } else {
        m_currentSong = m_contextSong;
        m_playingFromUserQueue = false;
    }
    m_livePositionMs = m_publishedPositionMs = state->positionMs;
    m_durationMs = state->durationMs;
    m_resumePositionMs = state->positionMs;
    m_playbackNeedsLoad = true;
    m_restoredPlayback = true;
    // No core load, network call, lyrics request, preloading or sound on launch.
    syncQueueModels();
}

void PlaybackController::schedulePlaybackSave()
{
    if (!m_saveTimer.isActive()) m_saveTimer.start();
}

void PlaybackController::savePlaybackState()
{
    if (!m_currentSong) {
        if (m_settings->contains(kPlaybackStateKey)) {
            m_settings->remove(kPlaybackStateKey);
            m_settings->sync();
        }
        return;
    }
    const QByteArray state = playbackstate::encode(m_queue, m_shuffledQueue, m_userQueue, m_history,
        *m_currentSong, m_contextSong, m_playingFromUserQueue,
        m_livePositionMs, m_durationMs, m_shuffle, int(m_repeatMode));
    // Debug loading tests and unsupported URIs must not replace a real song.
    if (state.isEmpty() || state == m_settings->value(kPlaybackStateKey).toByteArray()) return;
    m_settings->setValue(kPlaybackStateKey, state);
    m_settings->sync();
}

PlaybackController *PlaybackController::instance()
{
    return s_instance;
}

PlaybackController *PlaybackController::create(QQmlEngine *, QJSEngine *)
{
    QJSEngine::setObjectOwnership(s_instance, QJSEngine::CppOwnership);
    return s_instance;
}

void PlaybackController::reportError(const QString &context, const QString &message)
{
    qCWarning(lcPlayer).noquote() << context << ':' << message;
    m_errors->show(message);
}

void PlaybackController::setStatus(const QString &status)
{
    m_session->setStatus(status);
}

void PlaybackController::adoptRemoteSong(const Song &song)
{
    // a resume of ours still running would play over it
    cancelPlaybackRequest();
#ifdef SWIFTIFY_HAS_LOCAL_VIDEO
    if (m_videoActive) {
        stopVideoPlayer();
    }
#endif
    if (m_currentSong && !m_currentSong->isSameInstance(song)) {
        m_history.append(*m_currentSong);
    }
    m_remote = true;
    m_crossfadeStarted = false;
    m_playbackNeedsLoad = false;
    // a song restored from the last run, waiting for play, is not what plays
    m_restoredPlayback = false;
    m_resumePositionMs = 0;
    // what comes next is up to whoever started it; swiftify's own up next
    // would only be wrong about it
    m_queue = {song};
    m_shuffledQueue = {song};
    m_userQueue.clear();
    m_contextSong = song;
    m_playingFromUserQueue = false;
    setCurrentSong(song);
    setLoading(false);
    setLivePosition(m_core->playbackPositionMs());
    setDuration(quint32(std::max(song.durationMs, 0)));
    loadLyrics(song);
    queueDidChange();
    setStatus(QStringLiteral("Playing"));
    setPlaying(true);
    syncMediaSession();
}

void PlaybackController::followRemotePlaying(bool playing)
{
    // a song of ours still loading says nothing of anyone else's choice
    if (!m_currentSong || playing == m_playing || m_playbackRequest.isRunning()) {
        return;
    }
    setStatus(playing ? QStringLiteral("Playing") : QStringLiteral("Paused"));
    setPlaying(playing);
    syncMediaSession();
}

void PlaybackController::followRemoteVolume(float volume)
{
    const double clamped = std::clamp(double(volume), 0.0, 1.0);
    if (std::abs(clamped - m_volume) < 0.005) {
        return;
    }
    m_volume = clamped;
    m_settings->setValue(kVolumeKey, clamped);
    if (clamped > 0.01) {
        m_volumeBeforeMute = clamped;
        m_settings->setValue(kVolumeBeforeMuteKey, clamped);
    }
    emit volumeChanged();
}

// --- state ---------------------------------------------------------------------------

void PlaybackController::setCurrentSong(const std::optional<Song> &song, quint32 crossfadeMs)
{
    const bool changed = song.has_value() != m_currentSong.has_value()
        || (song && m_currentSong && !song->isSameInstance(*m_currentSong));
    m_currentSong = song;
    m_crossfadeMs = crossfadeMs;
    m_crossfadeDeadline.setRemainingTime(qint64(crossfadeMs));
    if (changed) {
        emit currentSongChanged();
    }
}

int PlaybackController::crossfadeRemainingMs() const
{
    return m_crossfadeMs > 0 ? int(m_crossfadeDeadline.remainingTime()) : 0;
}

void PlaybackController::setPlaying(bool playing)
{
    if (m_playing == playing) {
        return;
    }
    m_playing = playing;
    emit playingChanged();
    updatePlaybackWorkers();
    if (m_playing) {
        preloadNextTrack();
    }
}

void PlaybackController::setLoading(bool loading)
{
    if (m_loading != loading) {
        m_loading = loading;
        emit loadingChanged();
    }
}

void PlaybackController::setLivePosition(quint32 positionMs)
{
    const bool couldRestart = m_livePositionMs > kRestartThresholdMs;
    const bool liveChanged = m_livePositionMs != positionMs;
    m_livePositionMs = positionMs;
    if (liveChanged) {
        emit livePositionChanged();
    }
    // the clock and the bar only show whole seconds' worth of change. going
    // backwards is a seek or a new song, and always shows at once.
    if (positionMs / 1000 != m_publishedPositionMs / 1000 || positionMs < m_publishedPositionMs) {
        m_publishedPositionMs = positionMs;
        emit positionChanged();
    }
    if (couldRestart != (positionMs > kRestartThresholdMs)) {
        emit queueChanged();
    }
    updateActiveLyricLine();
}

void PlaybackController::setDuration(quint32 durationMs)
{
    if (m_durationMs != durationMs) {
        m_durationMs = durationMs;
        emit durationChanged();
    }
}

// --- queue ---------------------------------------------------------------------------

const QList<Song> &PlaybackController::activeQueue() const
{
    return m_shuffle && !m_shuffledQueue.isEmpty() ? m_shuffledQueue : m_queue;
}

int PlaybackController::currentQueueIndex() const
{
    if (!m_contextSong) {
        return -1;
    }
    const QList<Song> &queue = activeQueue();
    for (qsizetype index = 0; index < queue.size(); ++index) {
        if (queue.at(index).isSameInstance(*m_contextSong)) {
            return int(index);
        }
    }
    return -1;
}

QList<Song> PlaybackController::upNextSongs() const
{
    const QList<Song> &queue = activeQueue();
    const int index = currentQueueIndex();
    if (index < 0) {
        return queue;
    }
    return queue.mid(index + 1);
}

QList<Song> PlaybackController::previouslyPlayedSongs() const
{
    // shuffle keeps its own history, because the queue order no longer describes it
    if (m_shuffle) {
        return m_history;
    }
    const int index = currentQueueIndex();
    if (index < 0) {
        return {};
    }
    return activeQueue().mid(0, m_playingFromUserQueue ? index + 1 : index);
}

std::optional<Song> PlaybackController::playableFrom(int index, int direction, bool allowWrap) const
{
    const QList<Song> &queue = activeQueue();
    for (qsizetype step = 1; step <= queue.size(); ++step) {
        qsizetype row = index + step * direction;
        if (row < 0 || row >= queue.size()) {
            if (!allowWrap) {
                break;
            }
            row = (row + queue.size()) % queue.size();
        }
        if (queue.at(row).isPlayable) {
            return queue.at(row);
        }
    }
    return std::nullopt;
}

int PlaybackController::nextPlayableUserQueueIndex() const
{
    for (qsizetype index = 0; index < m_userQueue.size(); ++index) {
        if (m_userQueue.at(index).isPlayable) {
            return int(index);
        }
    }
    return -1;
}

bool PlaybackController::isInActiveQueue(const Song &song) const
{
    const QList<Song> &queue = activeQueue();
    return std::any_of(queue.cbegin(), queue.cend(), [&](const Song &item) { return item.isSameInstance(song); });
}

std::optional<Song> PlaybackController::lastContextSongInHistory() const
{
    for (auto it = m_history.crbegin(); it != m_history.crend(); ++it) {
        if (isInActiveQueue(*it)) {
            return *it;
        }
    }
    return std::nullopt;
}

std::optional<Song> PlaybackController::nextQueueSong(bool allowWrap) const
{
    const int userIndex = nextPlayableUserQueueIndex();
    if (userIndex >= 0) {
        return m_userQueue.at(userIndex);
    }
    return playableFrom(m_contextSong ? currentQueueIndex() : -1, 1, allowWrap);
}

std::optional<Song> PlaybackController::upcomingSong() const
{
    return nextQueueSong(m_repeatMode == RepeatMode::All);
}

std::optional<Song> PlaybackController::precedingSong() const
{
    const auto lastPlayableHistory = [&]() -> std::optional<Song> {
        const auto found = std::find_if(m_history.crbegin(), m_history.crend(),
                                        [](const Song &song) { return song.isPlayable; });
        return found == m_history.crend() ? std::nullopt : std::optional(*found);
    };

    if (m_shuffle) {
        return lastPlayableHistory();
    }
    if (m_playingFromUserQueue) {
        if (const auto fromHistory = lastPlayableHistory()) {
            return fromHistory;
        }
        if (m_contextSong && m_contextSong->isPlayable) {
            return m_contextSong;
        }
    } else if (const auto fromHistory = lastPlayableHistory(); fromHistory && !isInActiveQueue(*fromHistory)) {
        // the track immediately before this context track came from the user queue
        return fromHistory;
    }
    const int index = currentQueueIndex();
    if (index < 0) {
        return std::nullopt;
    }
    return playableFrom(index, -1, m_repeatMode == RepeatMode::All);
}

bool PlaybackController::canSkipBackward() const
{
    if (!m_currentSong) {
        return false;
    }
    if (m_remote) {
        return true;
    }
    if (m_livePositionMs > kRestartThresholdMs) {
        return true;
    }
    return precedingSong().has_value();
}

bool PlaybackController::canSkipForward() const
{
    if (m_remote && m_currentSong) {
        return true;
    }
    if (!m_currentSong) {
        return false;
    }
    return nextQueueSong(m_repeatMode == RepeatMode::All).has_value();
}

void PlaybackController::rebuildShuffledQueue(const std::optional<Song> &startingWith)
{
    QList<Song> remaining = m_queue;
    std::shuffle(remaining.begin(), remaining.end(), *QRandomGenerator::global());
    if (startingWith) {
        const auto found = std::find_if(remaining.begin(), remaining.end(),
                                         [&](const Song &song) { return song.isSameInstance(*startingWith); });
        if (found != remaining.end()) {
            const Song first = *found;
            remaining.erase(found);
            remaining.prepend(first);
        }
    }
    m_shuffledQueue = remaining;
}

void PlaybackController::refreshSongDetails(const QList<Song> &fresh)
{
    QHash<QString, const Song *> byUri;
    for (const Song &song : fresh) {
        byUri.insert(song.uri, &song);
    }
    const auto update = [&](Song &song) {
        const Song *found = song.isLocalFile() ? byUri.value(song.uri) : nullptr;
        if (!found
            || (found->name == song.name && found->artists == song.artists && found->albumName == song.albumName
                && found->artworkUrl == song.artworkUrl && found->durationMs == song.durationMs
                && found->isVideo == song.isVideo)) {
            return false;
        }
        const quint64 instance = song.instanceId;
        song = *found;
        song.instanceId = instance;
        return true;
    };
    bool queueChanged = false;
    for (QList<Song> *songs : {&m_queue, &m_shuffledQueue, &m_userQueue, &m_history}) {
        for (Song &song : *songs) {
            queueChanged = update(song) || queueChanged;
        }
    }
    if (m_contextSong) {
        update(*m_contextSong);
    }
    if (queueChanged) {
        queueDidChange();
    }
    if (m_currentSong && update(*m_currentSong)) {
        emit currentSongChanged();
        syncMediaSession();
    }
}

void PlaybackController::syncQueueModels()
{
    const QList<Song> contextUpNext = upNextSongs();
    m_upNext->setSongs(contextUpNext);
    m_userQueueModel->setSongs(m_userQueue);
    QList<QueueEntry> combined;
    combined.reserve(m_userQueue.size() + contextUpNext.size());
    for (const Song &song : std::as_const(m_userQueue)) {
        combined.append({song, true});
    }
    for (const Song &song : contextUpNext) {
        combined.append({song, false});
    }
    m_queueEntries->setEntries(combined);
    m_previouslyPlayed->setSongs(previouslyPlayedSongs());
}

void PlaybackController::queueDidChange()
{
    syncQueueModels();
    emit queueChanged();
    preloadNextTrack();
}

void PlaybackController::preloadNextTrack()
{
    if (!m_playing || !m_currentSong || m_currentSong->isLocalFile()) {
        return;
    }
    const std::optional<Song> next = m_repeatMode == RepeatMode::One ? m_currentSong : upcomingSong();
    if (!next || next->isLocalFile()) {
        return;
    }
    try {
        m_core->preloadTrack(next->uri, m_settings->crossfadeEnabled());
    } catch (const SpotifyError &error) {
        qCDebug(lcPlayer) << "Could not preload the next track:" << error.message();
    }
}

void PlaybackController::syncMediaSession()
{
    emit mediaStateChanged();
}

// --- starting songs -------------------------------------------------------------------------

void PlaybackController::play(const Song &song, const QList<Song> &queue, bool fromSearch)
{
    beginPlayback(song, queue, fromSearch);
}

void PlaybackController::playFromModel(SongListModel *model, int index, bool fromSearch)
{
    if (!model || index < 0 || index >= model->count()) {
        return;
    }
    beginPlayback(model->songs().at(index), model->songs(), fromSearch);
}

void PlaybackController::shufflePlay(SongListModel *model)
{
    if (!model || model->count() == 0) {
        return;
    }
    if (!m_shuffle) {
        m_shuffle = true;
        emit shuffleChanged();
    }
    const int index = int(QRandomGenerator::global()->bounded(model->count()));
    beginPlayback(model->songs().at(index), model->songs(), false);
}

void PlaybackController::playInOrder(SongListModel *model)
{
    if (model) {
        playInOrder(model->songs());
    }
}

void PlaybackController::playInOrder(const QList<Song> &songs)
{
    if (songs.isEmpty()) {
        return;
    }
    if (m_shuffle) {
        m_shuffle = false;
        emit shuffleChanged();
    }
    beginPlayback(songs.first(), songs, false);
}

void PlaybackController::playSong(const Song &song)
{
    beginPlayback(song, {song}, false);
}

void PlaybackController::playLoadingTest()
{
    Song song;
    song.name = QStringLiteral("Loading Test");
    song.artists = QStringLiteral("Swiftify");
    song.albumName = QStringLiteral("Debugging");
    song.uri = QString::fromLatin1(kLoadingTestUri);
    song.durationMs = 180'000;
    beginPlayback(song, {song}, false);
}

void PlaybackController::beginPlayback(const Song &song, const QList<Song> &queue, bool fromSearch)
{
    emit playbackChosen();
    const bool inQueue = std::any_of(queue.begin(), queue.end(), [&](const Song &item) { return item.isSameInstance(song); });
    m_queue = inQueue ? queue : QList<Song> {song};
    m_history.clear();
    m_playingFromUserQueue = false;
    if (m_shuffle) {
        rebuildShuffledQueue(song);
    } else {
        m_shuffledQueue.clear();
    }
    if (!song.isPlayable) {
        const QList<Song> &active = activeQueue();
        const auto at = std::find_if(active.begin(), active.end(),
                                     [&](const Song &item) { return item.isSameInstance(song); });
        if (const auto next = playableFrom(int(at - active.begin()), 1, m_repeatMode == RepeatMode::All)) {
            m_contextSong = *next;
            startPlayback(*next, false, fromSearch);
            return;
        }
    }
    m_contextSong = song;
    startPlayback(song, false, fromSearch);
}

void PlaybackController::playNext(const Song &song)
{
    if (!m_currentSong) {
        beginPlayback(song, {song}, false);
        return;
    }
    m_userQueue.prepend(song.freshInstance());
    queueDidChange();
    syncMediaSession();
}

void PlaybackController::playLast(const Song &song)
{
    if (!m_currentSong) {
        beginPlayback(song, {song}, false);
        return;
    }
    m_userQueue.append(song.freshInstance());
    queueDidChange();
    syncMediaSession();
}

void PlaybackController::removeFromUserQueue(const Song &song)
{
    const qsizetype removed = m_userQueue.removeIf([&](const Song &item) { return item.isSameInstance(song); });
    if (removed == 0) {
        return;
    }
    queueDidChange();
    syncMediaSession();
}

void PlaybackController::clearUserQueue()
{
    if (m_userQueue.isEmpty()) {
        return;
    }
    m_userQueue.clear();
    queueDidChange();
    syncMediaSession();
}

void PlaybackController::playFromQueue(const Song &song)
{
    const auto matches = [&](const Song &item) { return item.isSameInstance(song); };

    const auto inUserQueue = std::find_if(m_userQueue.begin(), m_userQueue.end(), matches);
    if (inUserQueue != m_userQueue.end()) {
        const Song target = *inUserQueue;
        // consume the clicked song and everything ahead of it in the user queue
        m_userQueue.erase(m_userQueue.begin(), std::next(inUserQueue));
        m_playingFromUserQueue = true;
        startPlayback(target);
        return;
    }

    const QList<Song> &queue = activeQueue();
    const auto inContext = std::find_if(queue.begin(), queue.end(), matches);
    const auto inHistory = std::find_if(m_history.begin(), m_history.end(), matches);
    if (inContext == queue.end() && inHistory == m_history.end()) {
        return;
    }
    // jumping back to a played song takes it out of the history it came from,
    // so stepping back afterwards does not land on it twice.
    if (inHistory != m_history.end()) {
        m_history.erase(inHistory, m_history.end());
    }
    if (inContext != queue.end()) {
        m_contextSong = *inContext;
        m_playingFromUserQueue = false;
    } else {
        m_playingFromUserQueue = true;
        if (const auto anchor = lastContextSongInHistory()) {
            m_contextSong = *anchor;
        }
    }
    startPlayback(song);
}

void PlaybackController::startPlayback(const Song &song, bool recordHistory, bool fromSearch,
                                       quint32 crossfadeDurationMs, quint32 initialPositionMs)
{
    // playing a song here takes over from whatever started one elsewhere
    m_remote = false;
    if (recordHistory && m_currentSong && !m_currentSong->isSameInstance(song)) {
        m_history.append(*m_currentSong);
    }

    const CancelToken token = m_playbackRequest.renew();
    const bool steppingBack = std::exchange(m_steppingBack, false);
    m_crossfadeStarted = crossfadeDurationMs > 0;
    const quint64 crossfadeSerial = ++m_crossfadeSerial;
    m_playbackNeedsLoad = true;
    m_restoredPlayback = false;
    m_resumePositionMs = initialPositionMs;
    setCurrentSong(song, crossfadeDurationMs);
    setPlaying(false);
    setLoading(true);
    setLivePosition(initialPositionMs);
    setDuration(initialPositionMs > 0 ? quint32(std::max(0, song.durationMs)) : 0);
    loadLyrics(song);
    queueDidChange();
    syncMediaSession();

    detach(runStartPlayback(song, token, fromSearch, steppingBack, crossfadeDurationMs, initialPositionMs));
    if (crossfadeDurationMs > 0) {
        QTimer::singleShot(int(crossfadeDurationMs + 100), this, [this, crossfadeSerial] {
            if (crossfadeSerial == m_crossfadeSerial) {
                m_crossfadeStarted = false;
                preloadNextTrack();
            }
        });
    }
}

QCoro::Task<> PlaybackController::runStartPlayback(Song song, CancelToken token, bool fromSearch, bool steppingBack,
                                                    quint32 crossfadeDurationMs, quint32 initialPositionMs)
{
    const QPointer<PlaybackController> self(this);
    QString failure;
    bool unavailable = false;
    bool cancelled = false;
    try {
        setStatus(QStringLiteral("Loading"));
        m_errors->clear();
        if (song.uri == QLatin1StringView(kLoadingTestUri)) {
            // the debugging song: loading, and nothing else, until withdrawn.
            // what played before stops, as a real song taking over would
            m_core->pause();
            while (!isCancelled(token) && isCurrent(song)) {
                co_await QCoro::sleepFor(std::chrono::milliseconds(250));
                if (!self) {
                    co_return;
                }
            }
            throw Cancelled();
        }
        // the tap goes on before librespot starts filling its output queue, so
        // the first spectrum frame lines up with what reaches the speakers.
        m_core->setSpectrumEnabled(m_visualizersEnabled && m_presentationActive);

#ifdef SWIFTIFY_HAS_LOCAL_VIDEO
        if (song.isLocalFile() && song.isVideo) {
            if (m_audioOutputNeedsRestart || m_core->audioOutputStalled()) {
                co_await m_core->restartAudioOutput();
                if (!self) {
                    co_return;
                }
                throwIfCancelled(token);
                m_audioOutputNeedsRestart = false;
            }
            try {
                m_core->pause();
            } catch (const SpotifyError &) {
            }
            m_videoActive = true;
            LocalVideoPlayer *video = ensureVideoPlayer();
            video->setVolume(float(m_volume));
            video->setSpectrumEnabled(m_visualizersEnabled && m_presentationActive);
            co_await video->openAndPlay(song.localPath(), initialPositionMs);
            if (!self) {
                co_return;
            }
        } else {
            if (m_videoActive) {
                stopVideoPlayer();
            }
#endif
            if (m_audioOutputNeedsRestart || m_core->audioOutputStalled()) {
                // whatever took the audio device left our output inert. a new song
                // would load onto it and play silently.
                co_await m_core->restartAudioOutput();
                if (!self) {
                    co_return;
                }
                throwIfCancelled(token);
                m_audioOutputNeedsRestart = false;
            }

            if (song.isLocalFile()) {
                // the core gives up on a request that something newer replaced:
                // another song, or the session reconnecting. this song is still
                // the one wanted, unless the request was withdrawn
                bool retry = false;
                try {
                    co_await m_core->playFile(song.localPath());
                } catch (const SpotifyError &error) {
                    if (error.kind() != SpotifyError::Kind::Superseded) {
                        throw;
                    }
                    retry = true;
                }
                if (!self) {
                    co_return;
                }
                if (retry) {
                    throwIfCancelled(token);
                    co_await m_core->playFile(song.localPath());
                    if (!self) {
                        co_return;
                    }
                }
            } else {
                co_await m_session->ensureFreshPlaybackConnection();
                if (!self) {
                    co_return;
                }
                // another song may have been chosen while the connection was
                // checked. starting this one now would play it under that one,
                // or in its place
                throwIfCancelled(token);
                bool retry = false;
                bool fallbackFromCrossfade = false;
                try {
                    if (crossfadeDurationMs > 0) {
                        try {
                            co_await m_core->crossfadeTrack(song.uri, crossfadeDurationMs);
                        } catch (const SpotifyError &error) {
                            if (!self) {
                                co_return;
                            }
                            if (error.kind() == SpotifyError::Kind::Superseded) {
                                throw;
                            }
                            qCDebug(lcPlayer) << "Crossfade could not start; loading normally:" << error.message();
                            throwIfCancelled(token);
                            fallbackFromCrossfade = true;
                        }
                    } else {
                        co_await m_core->playTrack(song.uri);
                    }
                } catch (const SpotifyError &) {
                    retry = true;
                }
                if (!self) {
                    co_return;
                }
                if (fallbackFromCrossfade && !retry) {
                    try {
                        co_await m_core->playTrack(song.uri);
                    } catch (const SpotifyError &) {
                        retry = true;
                    }
                    if (!self) {
                        co_return;
                    }
                }
                if (retry) {
                    throwIfCancelled(token);
                    co_await m_session->ensureFreshPlaybackConnection(true);
                    if (!self) {
                        co_return;
                    }
                    throwIfCancelled(token);
                    co_await m_core->playTrack(song.uri);
                    if (!self) {
                        co_return;
                    }
                }
            }
#ifdef SWIFTIFY_HAS_LOCAL_VIDEO
        }
#endif
        throwIfCancelled(token);
        if (!isCurrent(song)) throw Cancelled();
#ifdef SWIFTIFY_HAS_LOCAL_VIDEO
        if (initialPositionMs > 0 && !m_videoActive) m_core->seek(initialPositionMs);
#else
        if (initialPositionMs > 0) m_core->seek(initialPositionMs);
#endif
    } catch (const Cancelled &) {
        // a logout replaced the core or the session under this request.
        cancelled = true;
    } catch (const SpotifyError &error) {
        failure = error.message();
        unavailable = error.kind() == SpotifyError::Kind::Unavailable;
    }

    if (!self) {
        co_return;
    }

    const bool withdrawn = cancelled || isCancelled(token) || !isCurrent(song);
    if (withdrawn) {
        // the core started the song anyway, because nobody told it the request
        // had been withdrawn.
        silenceWithdrawnPlayback();
    } else if (unavailable && skipUnavailable(song, steppingBack)) {
        // the next song is loading in its place
    } else if (!failure.isNull()) {
        // a load that timed out here is still running in the core, and would
        // start the song whenever it finally arrived.
#ifdef SWIFTIFY_HAS_LOCAL_VIDEO
        if (m_videoActive && m_video) {
            m_video->pause();
            m_video->setSpectrumEnabled(false);
        } else {
            try {
                m_core->pause();
            } catch (const SpotifyError &) {
            }
        }
#else
        try {
            m_core->pause();
        } catch (const SpotifyError &) {
        }
#endif
        m_core->setSpectrumEnabled(false);
        setStatus(m_session->isConnected() ? QStringLiteral("Connected") : QStringLiteral("Disconnected"));
        setLoading(false);
        setPlaying(false);
        syncMediaSession();
        reportError(QStringLiteral("Playing %1").arg(song.uri), failure);
    } else {
        setStatus(QStringLiteral("Playing"));
        m_playbackNeedsLoad = false;
        m_resumePositionMs = 0;
#ifdef SWIFTIFY_HAS_LOCAL_VIDEO
        if (m_videoActive && m_video && m_video->durationMs() > 0) {
            setDuration(m_video->durationMs());
        }
#endif
        setLoading(false);
        setPlaying(true);
        if (fromSearch) {
            emit playedFromSearch(song);
        }
        syncMediaSession();
    }
    m_playbackRequest.finish(token);
}

void PlaybackController::togglePlayback()
{
    if (!m_currentSong) {
        return;
    }
    if (m_playing) {
        pause();
    } else {
        resume();
    }
}

void PlaybackController::pause()
{
    // a play request may still be loading. withdrawing it stops its
    // completion from undoing this pause.
    cancelPlaybackRequest();
    setLoading(false);
    if (m_currentSong) {
        setStatus(QStringLiteral("Paused"));
    }
    setPlaying(false);
    syncMediaSession();
#ifdef SWIFTIFY_HAS_LOCAL_VIDEO
    if (m_videoActive && m_video) {
        m_video->pause();
        return;
    }
#endif
    try {
        m_core->pause();
    } catch (const SpotifyError &error) {
        qCInfo(lcPlayer).noquote() << "pausing playback:" << error.message();
    }
}

void PlaybackController::resume()
{
    if (!m_currentSong) {
        return;
    }
    // pause may have withdrawn the load before this song reached the core, or
    // the song has finished and there is nothing left to resume.
    if (m_playbackNeedsLoad) {
        const quint32 position = m_durationMs > 0 && m_resumePositionMs >= m_durationMs ? 0 : m_resumePositionMs;
        startPlayback(*m_currentSong, false, false, 0, position);
        return;
    }
    detach(runResume(m_playbackRequest.renew()));
}

QCoro::Task<> PlaybackController::runResume(CancelToken token)
{
    const QPointer<PlaybackController> self(this);
#ifdef SWIFTIFY_HAS_LOCAL_VIDEO
    if (m_videoActive && m_video) {
        try {
            if (m_audioOutputNeedsRestart || m_core->audioOutputStalled()) {
                co_await m_core->restartAudioOutput();
                if (!self) {
                    co_return;
                }
                throwIfCancelled(token);
                m_audioOutputNeedsRestart = false;
            }
            m_video->play();
            setStatus(QStringLiteral("Playing"));
            setPlaying(true);
            syncMediaSession();
        } catch (const Cancelled &) {
            if (!self) {
                co_return;
            }
            silenceWithdrawnPlayback();
        } catch (const SpotifyError &error) {
            if (!self) {
                co_return;
            }
            if (!isCancelled(token)) {
                reportError(QStringLiteral("Resuming playback"), error.message());
            }
        }
        m_playbackRequest.finish(token);
        co_return;
    }
#endif
    if (m_audioOutputNeedsRestart || m_core->audioOutputStalled()) {
        m_audioOutputNeedsRestart = true;
        co_await restartAudioOutput(token);
        if (!self) {
            co_return;
        }
        m_playbackRequest.finish(token);
        co_return;
    }
    try {
        m_core->play();
        setStatus(QStringLiteral("Playing"));
        setPlaying(true);
        syncMediaSession();
    } catch (const SpotifyError &error) {
        if (!isCancelled(token)) {
            reportError(QStringLiteral("Resuming playback"), error.message());
        }
    }
    m_playbackRequest.finish(token);
}

void PlaybackController::cancelPlaybackRequest()
{
    m_playbackRequest.cancel();
}

void PlaybackController::silenceWithdrawnPlayback()
{
    if (m_playing || m_playbackRequest.isRunning()) {
        return;
    }
#ifdef SWIFTIFY_HAS_LOCAL_VIDEO
    if (m_videoActive && m_video) {
        m_video->pause();
    }
#endif
    try {
        m_core->pause();
    } catch (const SpotifyError &) {
    }
}

bool PlaybackController::isLocalVideoSupported() const
{
#ifdef SWIFTIFY_HAS_LOCAL_VIDEO
    return true;
#else
    return false;
#endif
}

#ifdef SWIFTIFY_HAS_LOCAL_VIDEO
LocalVideoPlayer *PlaybackController::ensureVideoPlayer()
{
    if (!m_video) {
        m_video = new LocalVideoPlayer(m_core, this);
        m_video->setVolume(float(m_volume));
        connect(m_video, &LocalVideoPlayer::videoReadyChanged, this, &PlaybackController::videoReadyChanged);
        connect(m_video, &LocalVideoPlayer::aspectRatioChanged, this, &PlaybackController::videoAspectRatioChanged);
        connect(m_video, &LocalVideoPlayer::endOfTrackReached, this, [this] {
            if (m_videoActive && m_playing && m_video && m_video->takeEndOfTrack()) {
                syncPositionAndDuration();
                handleEndOfTrack();
            }
        });
        if (m_pendingVideoOutput) {
            m_video->attachVideoOutput(m_pendingVideoOutput);
        }
    }
    return m_video;
}

void PlaybackController::stopVideoPlayer()
{
    m_videoActive = false;
    if (m_video) {
        m_video->setSpectrumEnabled(false);
        m_video->stop();
    }
}
#endif

bool PlaybackController::isVideoReady() const
{
#ifdef SWIFTIFY_HAS_LOCAL_VIDEO
    return m_videoActive && m_video && m_video->isVideoReady();
#else
    return false;
#endif
}

qreal PlaybackController::videoAspectRatio() const
{
#ifdef SWIFTIFY_HAS_LOCAL_VIDEO
    return m_video ? m_video->aspectRatio() : (16.0 / 9.0);
#else
    return 16.0 / 9.0;
#endif
}

void PlaybackController::attachVideoOutput(QObject *videoOutput)
{
#ifdef SWIFTIFY_HAS_LOCAL_VIDEO
    m_pendingVideoOutput = videoOutput;
    if (m_video) {
        m_video->attachVideoOutput(videoOutput);
    }
#else
    Q_UNUSED(videoOutput)
#endif
}

void PlaybackController::detachVideoOutput(QObject *videoOutput)
{
#ifdef SWIFTIFY_HAS_LOCAL_VIDEO
    if (m_pendingVideoOutput == videoOutput) {
        m_pendingVideoOutput = nullptr;
    }
    if (m_video) {
        m_video->detachVideoOutput(videoOutput);
    }
#else
    Q_UNUSED(videoOutput)
#endif
}

void PlaybackController::invalidateAudioOutput()
{
    cancelPlaybackRequest();
    m_audioOutputNeedsRestart = true;
    // whatever stopped the device may also have dropped the spotify session.
    m_session->markPlaybackConnectionSuspect();
    if (!m_playing) {
        return;
    }
    setPlaying(false);
    setStatus(QStringLiteral("Paused"));
    // the core is still convinced it is playing, and its own clock would keep
    // running. stop it, so a later resume starts from a known state.
#ifdef SWIFTIFY_HAS_LOCAL_VIDEO
    if (m_videoActive && m_video) {
        m_video->pause();
    } else {
        try {
            m_core->pause();
        } catch (const SpotifyError &) {
        }
    }
#else
    try {
        m_core->pause();
    } catch (const SpotifyError &) {
    }
#endif
    syncMediaSession();
}

void PlaybackController::prepareForSleep()
{
    // a machine that sleeps mid-song would wake up playing it. stop before it goes.
    if (m_playing) {
        pause();
    }
    m_session->markPlaybackConnectionSuspect();
}

QCoro::Task<> PlaybackController::restartAudioOutput(CancelToken token)
{
    const QPointer<PlaybackController> self(this);
    if (!m_currentSong) {
        m_audioOutputNeedsRestart = false;
        co_return;
    }
    const Song song = *m_currentSong;
    const quint32 position = m_livePositionMs;
    QString failure;
    try {
        setStatus(QStringLiteral("Loading"));
        co_await m_core->restartAudioOutput();
        if (!self) {
            co_return;
        }
        throwIfCancelled(token);
        m_audioOutputNeedsRestart = false;

        if (song.isLocalFile()) {
            co_await m_core->playFile(song.localPath());
        } else {
            // reconnect now instead of waiting for a dead session to time out
            co_await m_session->ensureFreshPlaybackConnection(true);
            if (!self) {
                co_return;
            }
            throwIfCancelled(token);
            co_await m_core->playTrack(song.uri);
        }
        if (!self) {
            co_return;
        }
        throwIfCancelled(token);
        if (!isCurrent(song)) {
            co_return;
        }
        if (position > 0) {
            m_core->seek(position);
        }
        m_playbackNeedsLoad = false;
        setStatus(QStringLiteral("Playing"));
        setPlaying(true);
        m_errors->clear();
        syncMediaSession();
        co_return;
    } catch (const Cancelled &) {
        if (!self) {
            co_return;
        }
        silenceWithdrawnPlayback();
        co_return;
    } catch (const SpotifyError &error) {
        failure = error.message();
    }

    if (!self) {
        co_return;
    }
    if (isCancelled(token)) {
        silenceWithdrawnPlayback();
        co_return;
    }
    if (!isCurrent(song)) {
        co_return;
    }
    try {
        m_core->pause();
    } catch (const SpotifyError &) {
    }
    setPlaying(false);
    setStatus(m_session->isConnected() ? QStringLiteral("Connected") : QStringLiteral("Disconnected"));
    reportError(QStringLiteral("Restarting the audio output"), failure);
    syncMediaSession();
}

// --- skipping, seeking, volume ------------------------------------------------------------

void PlaybackController::skipBackward()
{
    if (m_remote && m_core->skipRemote(false)) {
        return;
    }
    // a finished song has nothing left in the core to rewind.
    if (m_livePositionMs > kRestartThresholdMs && !m_playbackNeedsLoad) {
        seek(0);
        return;
    }
    stepBack();
}

void PlaybackController::skipToPreviousSong()
{
    if (m_remote && m_core->skipRemote(false)) {
        return;
    }
    stepBack();
}

bool PlaybackController::advanceToNext(quint32 crossfadeDurationMs, bool recordHistory)
{
    const int userIndex = nextPlayableUserQueueIndex();
    if (userIndex >= 0) {
        const Song next = m_userQueue.at(userIndex);
        // consume this song and any unplayable entries ahead of it
        m_userQueue.erase(m_userQueue.begin(), m_userQueue.begin() + userIndex + 1);
        m_playingFromUserQueue = true;
        startPlayback(next, recordHistory, false, crossfadeDurationMs);
        return true;
    }
    const std::optional<Song> next = playableFrom(m_contextSong ? currentQueueIndex() : -1, 1,
                                                  m_repeatMode == RepeatMode::All);
    if (!next) {
        if (!m_userQueue.isEmpty()) {
            m_userQueue.clear();
            queueDidChange();
        }
        return false;
    }
    m_userQueue.clear();
    m_contextSong = *next;
    m_playingFromUserQueue = false;
    startPlayback(*next, recordHistory, false, crossfadeDurationMs);
    return true;
}

bool PlaybackController::stepBack()
{
    const std::optional<Song> previous = precedingSong();
    if (!previous) {
        return false;
    }
    const auto at = std::find_if(m_history.crbegin(), m_history.crend(),
                                 [&](const Song &song) { return song.isSameInstance(*previous); });
    if (at != m_history.crend()) {
        // the history goes back to it, along with any unplayable songs after it
        m_history.erase(std::prev(at.base()), m_history.cend());
    }
    if (isInActiveQueue(*previous)) {
        m_contextSong = *previous;
        m_playingFromUserQueue = false;
    } else {
        m_playingFromUserQueue = true;
        if (const auto anchor = lastContextSongInHistory()) {
            m_contextSong = *anchor;
        }
    }
    m_steppingBack = true;
    startPlayback(*previous, false);
    return true;
}

bool PlaybackController::skipUnavailable(const Song &song, bool steppingBack)
{
    // every occurrence of it, so the queue never stops on it again
    bool marked = false;
    for (QList<Song> *songs : {&m_queue, &m_shuffledQueue, &m_userQueue, &m_history}) {
        for (Song &item : *songs) {
            if (item.uri == song.uri && item.isPlayable) {
                item.isPlayable = false;
                marked = true;
            }
        }
    }
    if (m_contextSong && m_contextSong->uri == song.uri) {
        m_contextSong->isPlayable = false;
    }
    if (marked) {
        queueDidChange();
    }
    if (steppingBack && stepBack()) {
        return true;
    }
    // left out of the history, as it never played
    return advanceToNext(0, false);
}

void PlaybackController::skipForward()
{
    if (m_remote && m_core->skipRemote(true)) {
        return;
    }
    advanceToNext();
}

void PlaybackController::seek(int requestedMs)
{
    // until this song has loaded, or once it has finished, the core holds
    // something else: the previous song, or nothing it can resume.
    if (m_playbackNeedsLoad && !m_restoredPlayback) {
        return;
    }
    quint32 positionMs = quint32(std::max(requestedMs, 0));
    if (m_durationMs > 0) {
        positionMs = std::min(positionMs, m_durationMs);
    }
    if (m_restoredPlayback) {
        m_resumePositionMs = positionMs;
        setLivePosition(positionMs);
        schedulePlaybackSave();
        syncMediaSession();
        return;
    }
#ifdef SWIFTIFY_HAS_LOCAL_VIDEO
    if (m_videoActive && m_video) {
        m_video->seek(positionMs);
        m_video->takeEndOfTrack();
        setLivePosition(positionMs);
        if (m_playing) {
            m_video->play();
        } else if (!m_playbackRequest.isRunning()) {
            m_video->pause();
        }
        syncMediaSession();
        schedulePlaybackSave();
        return;
    }
#endif
    try {
        m_core->seek(positionMs);
        // whatever the core had queued about the old position is moot now,
        // including an end-of-track that would otherwise skip the song.
        m_core->takeEndOfTrack();
        setLivePosition(positionMs);
        // librespot reports loading while it re-buffers, which parks its
        // timeline as paused.
        if (m_playing) {
            m_core->play();
        } else if (!m_playbackRequest.isRunning()) {
            // a seek is never what starts the sound.
            m_core->pause();
        }
        syncMediaSession();
        schedulePlaybackSave();
    } catch (const SpotifyError &error) {
        reportError(QStringLiteral("Seeking playback"), error.message());
    }
}

void PlaybackController::seekBy(int offsetMs)
{
    if (!m_currentSong || m_durationMs == 0) {
        return;
    }
    const qint64 destination = std::clamp<qint64>(qint64(m_livePositionMs) + offsetMs, 0, m_durationMs);
    seek(int(destination));
}

void PlaybackController::setVolume(double requested)
{
    if (!std::isfinite(requested)) {
        return;
    }
    const double volume = std::clamp(requested, 0.0, 1.0);
    if (volume == m_volume) {
        return;
    }
    try {
        m_core->setVolume(float(volume));
    } catch (const SpotifyError &error) {
        reportError(QStringLiteral("Changing volume"), error.message());
        return;
    }
#ifdef SWIFTIFY_HAS_LOCAL_VIDEO
    if (m_video) {
        m_video->setVolume(float(volume));
    }
#endif
    m_volume = volume;
    m_settings->setValue(kVolumeKey, volume);
    if (volume > 0.01) {
        m_volumeBeforeMute = volume;
        m_settings->setValue(kVolumeBeforeMuteKey, volume);
    }
    emit volumeChanged();
}

void PlaybackController::adjustVolume(double delta)
{
    setVolume(m_volume + delta);
}

void PlaybackController::toggleMute()
{
    setVolume(m_volume > 0.01 ? 0.0 : m_volumeBeforeMute);
}

void PlaybackController::toggleShuffle()
{
    m_shuffle = !m_shuffle;
    m_history.clear();
    if (m_shuffle) {
        rebuildShuffledQueue(m_contextSong);
    } else {
        m_shuffledQueue.clear();
    }
    emit shuffleChanged();
    queueDidChange();
    syncMediaSession();
}

void PlaybackController::reshuffle() {
    if (m_queue.isEmpty()) {
        return;
    }
    if (!m_shuffle) {
        m_shuffle = true;
        emit shuffleChanged();
    }
    m_history.clear();
    rebuildShuffledQueue(m_contextSong);
    queueDidChange();
    syncMediaSession();
}

void PlaybackController::cycleRepeatMode()
{
    switch (m_repeatMode) {
    case RepeatMode::Off: m_repeatMode = RepeatMode::All; break;
    case RepeatMode::All: m_repeatMode = RepeatMode::One; break;
    case RepeatMode::One: m_repeatMode = RepeatMode::Off; break;
    }
    emit repeatModeChanged();
    emit queueChanged();
    syncMediaSession();
}

// --- the playing song ---------------------------------------------------------------------

void PlaybackController::updatePlaybackWorkers()
{
    if (m_playing && m_currentSong) {
        if (!m_pollTimer.isActive()) {
            m_pollTimer.start();
        }
    } else {
        m_pollTimer.stop();
    }

    const bool analyse = m_visualizersEnabled && m_playing && m_presentationActive;
#ifdef SWIFTIFY_HAS_LOCAL_VIDEO
    if (m_video) {
        m_video->setSpectrumEnabled(m_videoActive && analyse);
    }
#endif
    m_core->setSpectrumEnabled(analyse);
    const bool pulseVisible = isLoadingPulseVisible();
    if (m_analysisActive != analyse || m_loadingPulseWasVisible != pulseVisible) {
        m_analysisActive = analyse;
        m_loadingPulseWasVisible = pulseVisible;
        emit analysisActiveChanged();
    }
}

void PlaybackController::setVisualizerPresentationActive(bool active)
{
    if (m_presentationActive == active) {
        return;
    }
    m_presentationActive = active;
    updatePlaybackWorkers();
}

void PlaybackController::pollPlayback()
{
    if (!m_currentSong) {
        m_pollTimer.stop();
        return;
    }
    syncPositionAndDuration();
#ifdef SWIFTIFY_HAS_LOCAL_VIDEO
    if (m_videoActive && m_video) {
        if (m_video->takeEndOfTrack()) {
            handleEndOfTrack();
        }
        return;
    }
#endif
    if (m_playing && !m_crossfadeStarted && m_settings->crossfadeEnabled() && m_currentSong
        && !m_currentSong->isLocalFile() && m_durationMs > 0) {
        const bool repeatOne = m_repeatMode == RepeatMode::One;
        const std::optional<Song> next = repeatOne ? m_currentSong : upcomingSong();
        if (next && !next->isLocalFile()) {
            quint32 duration = quint32(m_settings->crossfadeDurationSeconds() * 1000);
            duration = std::min(duration, m_durationMs / 2);
            if (next->durationMs > 0) {
                duration = std::min(duration, quint32(next->durationMs) / 2);
            }
            if (duration >= 500 && m_livePositionMs >= m_durationMs - duration) {
                if (repeatOne) {
                    startPlayback(*m_currentSong, false, false, duration);
                } else {
                    advanceToNext(duration, true);
                }
                return;
            }
        }
    }
    if (m_core->takeEndOfTrack() && isPlaybackAtEnd()) {
        handleEndOfTrack();
    }
    stopIfAudioOutputStalled();
}

void PlaybackController::syncPositionAndDuration()
{
#ifdef SWIFTIFY_HAS_LOCAL_VIDEO
    const quint32 position = (m_videoActive && m_video) ? m_video->positionMs() : m_core->playbackPositionMs();
    const quint32 duration = (m_videoActive && m_video) ? m_video->durationMs() : m_core->playbackDurationMs();
#else
    const quint32 position = m_core->playbackPositionMs();
    const quint32 duration = m_core->playbackDurationMs();
#endif
    if (position != m_livePositionMs) {
        setLivePosition(position);
    }
    setDuration(duration);
    if (std::abs(qint64(position) - qint64(m_lastSyncedMediaPosition)) >= 1000) {
        m_lastSyncedMediaPosition = position;
        syncMediaSession();
    }
}

void PlaybackController::stopIfAudioOutputStalled()
{
    // the device stopped taking what the core hands it: headphones pulled out,
    // a bluetooth device that left. rebuilding the output unasked would start
    // the song on whatever is now the default, usually the speaker the person
    // just walked away from.
    if (m_playing && m_core->audioOutputStalled()) {
        invalidateAudioOutput();
    }
}

bool PlaybackController::isPlaybackAtEnd() const
{
    // the core only clears its end-of-track flag on the offline seek path, so
    // a stale one can survive a seek. a genuine end reports a position at the
    // duration on both paths.
    return m_durationMs == 0 || qint64(m_livePositionMs) + 2000 >= qint64(m_durationMs);
}

void PlaybackController::handleEndOfTrack()
{
    if (!m_currentSong) {
        return;
    }
    if (m_repeatMode == RepeatMode::One) {
        startPlayback(*m_currentSong, false);
        return;
    }
    if (advanceToNext()) {
        return;
    }
    // the queue is over, and the core is told so too: the offline output never
    // paused itself, and would play whatever it was handed next. neither
    // output can resume from the end, so play starts the song over.
#ifdef SWIFTIFY_HAS_LOCAL_VIDEO
    if (m_videoActive && m_video) {
        m_video->pause();
    } else {
        try {
            m_core->pause();
        } catch (const SpotifyError &) {
        }
    }
#else
    try {
        m_core->pause();
    } catch (const SpotifyError &) {
    }
#endif
    m_playbackNeedsLoad = true;
    setPlaying(false);
    setStatus(QStringLiteral("Finished"));
    syncMediaSession();
}

// --- lyrics -------------------------------------------------------------------------

void PlaybackController::clearLyrics()
{
    m_lyrics.reset();
    m_lyricsModel->setLines({});
    m_lyricsMessage.clear();
    m_loadingLyrics = false;
    emit lyricsChanged();
    updateActiveLyricLine();
}

void PlaybackController::loadLyrics(const Song &song)
{
    const CancelToken token = m_lyricsRequest.renew();
    m_lyrics.reset();
    m_lyricsModel->setLines({});
    m_lyricsMessage.clear();
    m_loadingLyrics = true;
    emit lyricsChanged();
    updateActiveLyricLine();
    detach(runLoadLyrics(song, token));
}

QCoro::Task<> PlaybackController::runLoadLyrics(Song song, CancelToken token)
{
    const QPointer<PlaybackController> self(this);
    std::optional<Lyrics> lyrics;
    if (song.uri == QLatin1StringView(kLoadingTestUri)) {
        // nothing to ask anyone for
    } else if (song.isLocalFile()) {
        // spotify has nothing for a file of the person's own; a .lrc kept
        // beside it does
        lyrics = Lyrics::besideFile(song.localPath());
    } else {
        try {
            lyrics = Lyrics::fromJson((co_await m_core->lyricsJson(song.uri)).toUtf8());
        } catch (const Cancelled &) {
            co_return;
        } catch (const SpotifyError &) {
        }
    }
    if (!self || isCancelled(token) || !isCurrent(song)) {
        co_return;
    }
    m_loadingLyrics = false;
    if (lyrics) {
        m_lyrics = std::move(lyrics);
        m_lyricsModel->setLines(m_lyrics->lines);
    } else {
        m_lyricsMessage = kCatchphrase;
    }
    m_lyricsRequest.finish(token);
    emit lyricsChanged();
    updateActiveLyricLine();
}

void PlaybackController::updateActiveLyricLine()
{
    const int index = m_lyrics ? m_lyrics->lineIndex(m_livePositionMs) : -1;
    if (index != m_activeLyricIndex) {
        m_activeLyricIndex = index;
        emit activeLyricIndexChanged();
    }
}

void PlaybackController::seekToLyricLine(int index)
{
    // unsynchronised lyrics have no times to seek to.
    if (!m_lyrics || !m_lyrics->synchronized || index < 0 || index >= m_lyrics->lines.size()) {
        return;
    }
    seek(int(m_lyrics->lines.at(index).startTimeMs));
}

void PlaybackController::setShowingLyrics(bool showing)
{
    if (m_showingLyrics == showing) {
        return;
    }
    m_showingLyrics = showing;
    if (showing) {
        m_showingQueue = false;
    }
    emit panelsChanged();
}

void PlaybackController::setShowingQueue(bool showing)
{
    if (m_showingQueue == showing) {
        return;
    }
    m_showingQueue = showing;
    if (showing) {
        m_showingLyrics = false;
    }
    emit panelsChanged();
}

void PlaybackController::toggleLyricsPanel()
{
    setShowingLyrics(!m_showingLyrics);
}

void PlaybackController::toggleQueuePanel()
{
    setShowingQueue(!m_showingQueue);
}

// --- sleep timer --------------------------------------------------------------------

bool PlaybackController::isVolumeManagedBySleepTimer() const
{
    if (!m_sleepTimerDeadline.isValid()) {
        return false;
    }
    switch (m_sleepFade) {
    case SleepFade::None:
        return false;
    case SleepFade::Entire:
        return true;
    case SleepFade::FinalSeconds: {
        const double window = std::min(10.0, m_sleepTimerDurationSeconds);
        return QDateTime::currentDateTimeUtc().msecsTo(m_sleepTimerDeadline) / 1000.0 <= window;
    }
    }
    return false;
}

void PlaybackController::startSleepTimer(int seconds, const QString &fade)
{
    cancelSleepTimer();
    if (seconds <= 0) {
        return;
    }
    m_sleepTimerDeadline = QDateTime::currentDateTimeUtc().addSecs(seconds);
    m_sleepTimerDurationSeconds = seconds;
    m_volumeBeforeSleepTimer = m_volume;
    m_sleepFade = sleepFadeFromString(fade);
    m_sleepTimer.start();
    emit sleepTimerChanged();
}

void PlaybackController::sleepTimerTick()
{
    const double remaining = QDateTime::currentDateTimeUtc().msecsTo(m_sleepTimerDeadline) / 1000.0;
    const double baseVolume = m_volumeBeforeSleepTimer;
    if (remaining > 0) {
        if (m_sleepFade != SleepFade::None) {
            const bool wasManaged = isVolumeManagedBySleepTimer();
            setVolume(baseVolume * sleepFadeLevel(m_sleepFade, remaining, m_sleepTimerDurationSeconds));
            if (wasManaged != isVolumeManagedBySleepTimer()) {
                emit sleepTimerChanged();
            }
        }
        return;
    }
    m_sleepTimer.stop();
    pause();
    setVolume(baseVolume);
    m_volumeBeforeSleepTimer = -1;
    m_sleepTimerDeadline = {};
    m_sleepFade = SleepFade::None;
    emit sleepTimerChanged();
}

void PlaybackController::cancelSleepTimer()
{
    m_sleepTimer.stop();
    if (m_volumeBeforeSleepTimer >= 0) {
        setVolume(m_volumeBeforeSleepTimer);
    }
    const bool wasRunning = m_sleepTimerDeadline.isValid();
    m_volumeBeforeSleepTimer = -1;
    m_sleepTimerDeadline = {};
    m_sleepFade = SleepFade::None;
    if (wasRunning) {
        emit sleepTimerChanged();
    }
}

// --- logout ------------------------------------------------------------------------

void PlaybackController::reset()
{
    m_saveTimer.stop();
    m_checkpointTimer.stop();
    m_settings->remove(kPlaybackStateKey);
    m_settings->sync();
    m_remote = false;
    m_playbackRequest.cancel();
    m_lyricsRequest.cancel();
#ifdef SWIFTIFY_HAS_LOCAL_VIDEO
    stopVideoPlayer();
#endif
    m_queue.clear();
    m_history.clear();
    m_shuffledQueue.clear();
    m_userQueue.clear();
    m_contextSong.reset();
    m_playingFromUserQueue = false;
    setCurrentSong(std::nullopt);
    m_playbackNeedsLoad = false;
    m_restoredPlayback = false;
    m_resumePositionMs = 0;
    m_audioOutputNeedsRestart = false;
    setLoading(false);
    setPlaying(false);
    setLivePosition(0);
    setDuration(0);
    m_lastSyncedMediaPosition = std::numeric_limits<quint32>::max();
    if (m_shuffle) {
        m_shuffle = false;
        emit shuffleChanged();
    }
    if (m_repeatMode != RepeatMode::Off) {
        m_repeatMode = RepeatMode::Off;
        emit repeatModeChanged();
    }
    clearLyrics();
    m_showingLyrics = true;
    m_showingQueue = false;
    emit panelsChanged();
    // the new core starts at its own default volume
    try {
        m_core->setVolume(float(m_volume));
    } catch (const SpotifyError &) {
    }
    queueDidChange();
    syncMediaSession();
}

} // namespace swiftify
