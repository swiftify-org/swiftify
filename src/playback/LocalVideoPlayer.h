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

#include <QAudioBufferOutput>
#include <QAudioOutput>
#include <QCoroTask>
#include <QMediaDevices>
#include <QMediaPlayer>
#include <QMetaObject>
#include <QObject>
#include <QPointer>
#include <QString>

#include <memory>
#include <vector>

class QAudioBuffer;
class QVideoFrame;
class QVideoSink;
struct SwiftifyLiveBuffer;

namespace swiftify {

class PlaybackCore;

/// plays local video files via Qt Multimedia: decoded audio buffers are routed
/// through spotify-core's live buffer so video audio uses Swiftify's own audio
/// output, volume, equalizer and spectrum analyser (falling back to QAudioOutput
/// when the core does not support live buffers). video frames render only when
/// a QML VideoOutput is attached (in immersive mode); detaching returns cleanly
/// to audio-only playback without interrupting sound.
class LocalVideoPlayer : public QObject {
    Q_OBJECT

public:
    explicit LocalVideoPlayer(PlaybackCore *core, QObject *parent = nullptr);
    ~LocalVideoPlayer() override;

    QCoro::Task<> openAndPlay(QString path, quint32 initialPositionMs = 0);

    void play();
    void pause();
    void stop();
    void seek(quint32 positionMs);
    void setVolume(float volume);
    float volume() const { return m_volume; }

    void setSpectrumEnabled(bool enabled);

    quint32 positionMs() const;
    quint32 durationMs() const;
    bool takeEndOfTrack();

    bool isVideoReady() const { return m_videoReady; }
    bool isUsingCoreAudio() const { return m_usingCoreAudio; }
    qreal aspectRatio() const { return m_aspectRatio; }

    void attachVideoOutput(QObject *videoOutput);
    void detachVideoOutput(QObject *videoOutput);

signals:
    void videoReadyChanged();
    void aspectRatioChanged();
    void endOfTrackReached();
    void loadCancelled();

private:
    void ensureAudioPipeline();
    bool startAudioRoute();
    void stopAudioRoute();
    void refreshFallbackAudioDevice();
    void setVideoReady(bool ready);
    void setAspectRatio(qreal ratio);
    void updateAspectFromMetadata();
    void handleVideoFrame(const QVideoFrame &frame);
    void handleAudioBuffer(const QAudioBuffer &buffer);
    void detachSinkConnection();

    PlaybackCore *m_core;
    QMediaDevices m_mediaDevices;
    QMediaPlayer m_player;
    QAudioOutput m_audioOutput;
    std::unique_ptr<QAudioBufferOutput> m_audioBufferOutput;
    std::unique_ptr<SwiftifyLiveBuffer, void (*)(SwiftifyLiveBuffer *)> m_liveBuffer;
    quint32 m_liveRate = 0;
    bool m_usingCoreAudio = false;
    QPointer<QObject> m_attachedOutput;
    QPointer<QVideoSink> m_attachedSink;
    QMetaObject::Connection m_frameConnection;

    quint64 m_loadGeneration = 0;
    quint32 m_durationMs = 0;
    float m_volume = 0.75f;
    bool m_spectrumEnabled = false;
    bool m_endOfTrack = false;
    bool m_videoReady = false;
    qreal m_aspectRatio = 16.0 / 9.0;
    std::vector<float> m_pcmScratch;
    std::vector<float> m_resampleScratch;
};

} // namespace swiftify
