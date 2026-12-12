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

#include "playback/LocalVideoPlayer.h"

#include "core/Async.h"
#include "core/PlaybackCore.h"
#include "spotify/SpotifyError.h"

#include <swiftify_core.h>

#include <QAudioBuffer>
#include <QAudioDevice>
#include <QAudioFormat>
#include <QCoroSignal>
#include <QLoggingCategory>
#include <QMediaMetaData>
#include <QSize>
#include <QTimer>
#include <QUrl>
#include <QVideoFrame>
#include <QVideoSink>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>

namespace swiftify {

namespace {

Q_LOGGING_CATEGORY(lcVideo, "swiftify.video")

constexpr int kOpenTimeoutMs = 15'000;
constexpr quint32 kDefaultRate = 48'000;
constexpr quint32 kChannels = 2;

QAudioFormat pcmStereoFloatFormat(quint32 sampleRate)
{
    QAudioFormat format;
    format.setSampleRate(int(sampleRate));
    format.setChannelCount(int(kChannels));
    format.setSampleFormat(QAudioFormat::Float);
    return format;
}

class LoadRequest : public QObject {
    Q_OBJECT

public:
    using QObject::QObject;

signals:
    void finished(bool ok, bool cancelled, const QString &error);
};

QVideoSink *extractVideoSink(QObject *videoOutput)
{
    if (!videoOutput) {
        return nullptr;
    }
    if (auto *sink = qobject_cast<QVideoSink *>(videoOutput)) {
        return sink;
    }
    return videoOutput->property("videoSink").value<QVideoSink *>();
}

} // namespace

LocalVideoPlayer::LocalVideoPlayer(PlaybackCore *core, QObject *parent)
    : QObject(parent)
    , m_core(core)
    , m_liveBuffer(nullptr, &swiftify_live_buffer_free)
{
    m_audioOutput.setVolume(m_volume);
    m_audioOutput.setMuted(false);

    connect(&m_mediaDevices, &QMediaDevices::audioOutputsChanged, this, &LocalVideoPlayer::refreshFallbackAudioDevice);
    connect(&m_player, &QMediaPlayer::durationChanged, this, [this](qint64 duration) {
        m_durationMs = quint32(std::max<qint64>(0, duration));
    });
    connect(&m_player, &QMediaPlayer::metaDataChanged, this, &LocalVideoPlayer::updateAspectFromMetadata);
    connect(&m_player, &QMediaPlayer::tracksChanged, this, &LocalVideoPlayer::updateAspectFromMetadata);
    connect(&m_player, &QMediaPlayer::mediaStatusChanged, this, [this](QMediaPlayer::MediaStatus status) {
        if (status == QMediaPlayer::EndOfMedia) {
            m_endOfTrack = true;
            emit endOfTrackReached();
        }
    });

    ensureAudioPipeline();
}

LocalVideoPlayer::~LocalVideoPlayer()
{
    ++m_loadGeneration;
    emit loadCancelled();
    detachSinkConnection();
    m_player.stop();
    stopAudioRoute();
    m_player.setVideoSink(nullptr);
    m_player.setAudioBufferOutput(nullptr);
    m_player.setAudioOutput(nullptr);
}

void LocalVideoPlayer::ensureAudioPipeline()
{
    const quint32 targetRate = (m_core && m_core->liveOutputRate() > 0) ? m_core->liveOutputRate() : kDefaultRate;
    if (m_audioBufferOutput && m_liveRate == targetRate) {
        return;
    }
    m_liveRate = targetRate;
    m_liveBuffer.reset(swiftify_live_buffer_new(m_liveRate, kChannels));
    m_audioBufferOutput = std::make_unique<QAudioBufferOutput>(pcmStereoFloatFormat(m_liveRate), this);
    connect(m_audioBufferOutput.get(), &QAudioBufferOutput::audioBufferReceived,
            this, &LocalVideoPlayer::handleAudioBuffer);
    m_player.setAudioBufferOutput(m_audioBufferOutput.get());
}

bool LocalVideoPlayer::startAudioRoute()
{
    ensureAudioPipeline();
    if (m_core && m_liveBuffer && m_core->playLiveBuffer(m_liveBuffer.get())) {
        m_usingCoreAudio = true;
        // audio plays through spotify-core's output, equalizer and spectrum
        m_player.setAudioOutput(nullptr);
        return true;
    }
    m_usingCoreAudio = false;
    refreshFallbackAudioDevice();
    m_audioOutput.setMuted(false);
    m_audioOutput.setVolume(m_volume);
    m_player.setAudioOutput(&m_audioOutput);
    return false;
}

void LocalVideoPlayer::stopAudioRoute()
{
    if (m_usingCoreAudio && m_core) {
        m_core->stopLiveBuffer();
    }
    m_usingCoreAudio = false;
}

void LocalVideoPlayer::refreshFallbackAudioDevice()
{
    const QAudioDevice device = QMediaDevices::defaultAudioOutput();
    if (!device.isNull() && m_audioOutput.device() != device) {
        m_audioOutput.setDevice(device);
    }
}

QCoro::Task<> LocalVideoPlayer::openAndPlay(QString path, quint32 initialPositionMs)
{
    const QPointer<LocalVideoPlayer> self(this);
    const quint64 generation = ++m_loadGeneration;
    m_endOfTrack = false;
    m_durationMs = 0;
    setVideoReady(false);

    m_player.stop();
    stopAudioRoute();
    ensureAudioPipeline();
    m_player.setVideoSink(m_attachedSink);

    const auto request = std::make_shared<LoadRequest>();
    bool settled = false;
    const auto settle = [&](bool ok, bool cancelled, const QString &error) {
        if (settled) {
            return;
        }
        settled = true;
        emit request->finished(ok, cancelled, error);
    };

    const auto statusConn = connect(&m_player, &QMediaPlayer::mediaStatusChanged, request.get(),
                                    [&](QMediaPlayer::MediaStatus status) {
                                        if (generation != m_loadGeneration) {
                                            settle(false, true, {});
                                            return;
                                        }
                                        if (status == QMediaPlayer::LoadedMedia
                                            || status == QMediaPlayer::BufferedMedia) {
                                            settle(true, false, {});
                                        } else if (status == QMediaPlayer::InvalidMedia) {
                                            const QString err = m_player.errorString().isEmpty()
                                                ? QStringLiteral("Could not open video file.")
                                                : m_player.errorString();
                                            settle(false, false, err);
                                        }
                                    });
    const auto errorConn = connect(&m_player, &QMediaPlayer::errorOccurred, request.get(),
                                   [&](QMediaPlayer::Error, const QString &err) {
                                       if (generation != m_loadGeneration) {
                                           settle(false, true, {});
                                           return;
                                       }
                                       settle(false, false,
                                              err.isEmpty() ? QStringLiteral("Could not play video file.") : err);
                                   });
    const auto cancelConn = connect(this, &LocalVideoPlayer::loadCancelled, request.get(), [&] {
        if (generation != m_loadGeneration) {
            settle(false, true, {});
        }
    });

    QTimer timeout;
    timeout.setSingleShot(true);
    timeout.setInterval(kOpenTimeoutMs);
    connect(&timeout, &QTimer::timeout, request.get(), [&] {
        settle(false, false, QStringLiteral("Timed out opening video file."));
    });
    timeout.start();

    const QUrl url = QUrl::fromLocalFile(path);
    if (m_player.source() == url) {
        // force a fresh load when replaying the same file (e.g. Repeat One)
        m_player.setSource({});
    }
    m_player.setSource(url);

    // a synchronous backend may already be loaded before we await
    const QMediaPlayer::MediaStatus immediateStatus = m_player.mediaStatus();
    if (immediateStatus == QMediaPlayer::LoadedMedia || immediateStatus == QMediaPlayer::BufferedMedia) {
        settled = true;
    } else if (immediateStatus == QMediaPlayer::InvalidMedia) {
        disconnect(statusConn);
        disconnect(errorConn);
        disconnect(cancelConn);
        timeout.stop();
        const QString err = m_player.errorString().isEmpty()
            ? QStringLiteral("Could not open video file.")
            : m_player.errorString();
        throw SpotifyError(SpotifyError::Kind::Core, err);
    }

    if (!settled) {
        const auto [ok, cancelled, error] = co_await qCoro(request.get(), &LoadRequest::finished);
        if (!self) {
            throw Cancelled();
        }
        disconnect(statusConn);
        disconnect(errorConn);
        disconnect(cancelConn);
        timeout.stop();
        if (cancelled || generation != m_loadGeneration) {
            throw Cancelled();
        }
        if (!ok) {
            throw SpotifyError(SpotifyError::Kind::Core, error);
        }
    } else {
        disconnect(statusConn);
        disconnect(errorConn);
        disconnect(cancelConn);
        timeout.stop();
        if (generation != m_loadGeneration) {
            throw Cancelled();
        }
    }

    m_durationMs = quint32(std::max<qint64>(0, m_player.duration()));
    updateAspectFromMetadata();
    startAudioRoute();
    if (initialPositionMs > 0) {
        m_player.setPosition(qint64(initialPositionMs));
    }
    m_player.play();
}

void LocalVideoPlayer::play()
{
    m_endOfTrack = false;
    startAudioRoute();
    m_player.play();
}

void LocalVideoPlayer::pause()
{
    m_player.pause();
    stopAudioRoute();
}

void LocalVideoPlayer::stop()
{
    ++m_loadGeneration;
    emit loadCancelled();
    m_endOfTrack = false;
    m_durationMs = 0;
    m_player.stop();
    stopAudioRoute();
    m_player.setSource({});
    setVideoReady(false);
}

void LocalVideoPlayer::seek(quint32 positionMs)
{
    m_endOfTrack = false;
    if (m_usingCoreAudio && m_core && m_liveBuffer) {
        // drop pre-seek buffered samples so audio jumps immediately with video
        m_core->stopLiveBuffer();
        if (m_player.playbackState() == QMediaPlayer::PlayingState) {
            m_core->playLiveBuffer(m_liveBuffer.get());
        }
    }
    m_player.setPosition(qint64(positionMs));
}

void LocalVideoPlayer::setVolume(float volume)
{
    const float clamped = std::clamp(volume, 0.0f, 1.0f);
    m_volume = clamped;
    m_audioOutput.setVolume(clamped);
}

void LocalVideoPlayer::setSpectrumEnabled(bool enabled)
{
    m_spectrumEnabled = enabled;
}

quint32 LocalVideoPlayer::positionMs() const
{
    if (m_endOfTrack && m_durationMs > 0) {
        return m_durationMs;
    }
    return quint32(std::max<qint64>(0, m_player.position()));
}

quint32 LocalVideoPlayer::durationMs() const
{
    if (m_durationMs > 0) {
        return m_durationMs;
    }
    return quint32(std::max<qint64>(0, m_player.duration()));
}

bool LocalVideoPlayer::takeEndOfTrack()
{
    return std::exchange(m_endOfTrack, false);
}

void LocalVideoPlayer::attachVideoOutput(QObject *videoOutput)
{
    QVideoSink *sink = extractVideoSink(videoOutput);
    if (sink == m_attachedSink && videoOutput == m_attachedOutput) {
        return;
    }
    detachSinkConnection();
    m_attachedOutput = videoOutput;
    m_attachedSink = sink;
    setVideoReady(false);
    if (m_attachedSink) {
        m_frameConnection = connect(m_attachedSink, &QVideoSink::videoFrameChanged,
                                    this, &LocalVideoPlayer::handleVideoFrame);
        m_player.setVideoSink(m_attachedSink);
        // when paused on a video and opening immersive mode, nudge the
        // position so the current frame decodes into the newly attached sink
        if (m_player.playbackState() == QMediaPlayer::PausedState && !m_player.source().isEmpty()) {
            m_player.setPosition(m_player.position());
        }
    } else {
        m_player.setVideoSink(nullptr);
    }
}

void LocalVideoPlayer::detachVideoOutput(QObject *videoOutput)
{
    if (videoOutput && m_attachedOutput && m_attachedOutput != videoOutput) {
        return;
    }
    detachSinkConnection();
    m_attachedOutput = nullptr;
    m_attachedSink = nullptr;
    m_player.setVideoSink(nullptr);
    setVideoReady(false);
}

void LocalVideoPlayer::detachSinkConnection()
{
    if (m_frameConnection) {
        disconnect(m_frameConnection);
        m_frameConnection = {};
    }
}

void LocalVideoPlayer::setVideoReady(bool ready)
{
    if (m_videoReady != ready) {
        m_videoReady = ready;
        emit videoReadyChanged();
    }
}

void LocalVideoPlayer::setAspectRatio(qreal ratio)
{
    if (!std::isfinite(ratio) || ratio <= 0.1 || ratio > 10.0) {
        return;
    }
    if (std::abs(m_aspectRatio - ratio) > 0.001) {
        m_aspectRatio = ratio;
        emit aspectRatioChanged();
    }
}

void LocalVideoPlayer::updateAspectFromMetadata()
{
    QSize resolution = m_player.metaData().value(QMediaMetaData::Resolution).toSize();
    if (!resolution.isValid() && !m_player.videoTracks().isEmpty()) {
        resolution = m_player.videoTracks().first().value(QMediaMetaData::Resolution).toSize();
    }
    if (resolution.isValid() && resolution.width() > 0 && resolution.height() > 0) {
        setAspectRatio(qreal(resolution.width()) / qreal(resolution.height()));
    }
}

void LocalVideoPlayer::handleVideoFrame(const QVideoFrame &frame)
{
    if (!frame.isValid()) {
        return;
    }
    QSize size = frame.size();
    const QtVideo::Rotation rotation = frame.rotation();
    if (rotation == QtVideo::Rotation::Clockwise90 || rotation == QtVideo::Rotation::Clockwise270) {
        size.transpose();
    }
    if (size.width() > 0 && size.height() > 0) {
        setAspectRatio(qreal(size.width()) / qreal(size.height()));
    }
    setVideoReady(true);
}

void LocalVideoPlayer::handleAudioBuffer(const QAudioBuffer &buffer)
{
    if (!buffer.isValid()) {
        return;
    }
    const bool routeToCore = m_usingCoreAudio && m_liveBuffer != nullptr;
    const bool routeToAnalyser = !routeToCore && m_spectrumEnabled && m_core != nullptr;
    if (!routeToCore && !routeToAnalyser) {
        return;
    }

    const QAudioFormat format = buffer.format();
    const int channels = format.channelCount();
    const qsizetype frames = buffer.frameCount();
    if (channels <= 0 || frames <= 0) {
        return;
    }

    const float *stereoData = nullptr;
    qsizetype stereoFrames = frames;

    if (format.sampleFormat() == QAudioFormat::Float && channels == int(kChannels)) {
        stereoData = buffer.constData<float>();
    } else {
        m_pcmScratch.resize(size_t(frames) * kChannels);
        const auto pushFrame = [&](qsizetype index, float left, float right) {
            m_pcmScratch[size_t(index) * 2] = left;
            m_pcmScratch[size_t(index) * 2 + 1] = right;
        };
        switch (format.sampleFormat()) {
        case QAudioFormat::Float: {
            const float *src = buffer.constData<float>();
            for (qsizetype i = 0; i < frames; ++i) {
                const float left = src[i * channels];
                const float right = channels > 1 ? src[i * channels + 1] : left;
                pushFrame(i, left, right);
            }
            break;
        }
        case QAudioFormat::Int16: {
            const auto *src = buffer.constData<qint16>();
            constexpr float scale = 1.0f / 32768.0f;
            for (qsizetype i = 0; i < frames; ++i) {
                const float left = float(src[i * channels]) * scale;
                const float right = channels > 1 ? float(src[i * channels + 1]) * scale : left;
                pushFrame(i, left, right);
            }
            break;
        }
        case QAudioFormat::Int32: {
            const auto *src = buffer.constData<qint32>();
            constexpr float scale = 1.0f / 2147483648.0f;
            for (qsizetype i = 0; i < frames; ++i) {
                const float left = float(src[i * channels]) * scale;
                const float right = channels > 1 ? float(src[i * channels + 1]) * scale : left;
                pushFrame(i, left, right);
            }
            break;
        }
        case QAudioFormat::UInt8: {
            const auto *src = buffer.constData<quint8>();
            for (qsizetype i = 0; i < frames; ++i) {
                const float left = (float(src[i * channels]) - 128.0f) / 128.0f;
                const float right = channels > 1 ? (float(src[i * channels + 1]) - 128.0f) / 128.0f : left;
                pushFrame(i, left, right);
            }
            break;
        }
        default:
            return;
        }
        stereoData = m_pcmScratch.data();
    }

    if (routeToCore) {
        // resample if the backend ever ignored the requested output rate
        const int srcRate = format.sampleRate();
        if (srcRate > 0 && m_liveRate > 0 && quint32(srcRate) != m_liveRate && stereoFrames > 1) {
            const double ratio = double(m_liveRate) / double(srcRate);
            const qsizetype outFrames = std::max<qsizetype>(1, qsizetype(std::llround(double(stereoFrames) * ratio)));
            m_resampleScratch.resize(size_t(outFrames) * kChannels);
            for (qsizetype i = 0; i < outFrames; ++i) {
                const double pos = double(i) / ratio;
                const qsizetype idx0 = std::min(qsizetype(pos), stereoFrames - 1);
                const qsizetype idx1 = std::min(idx0 + 1, stereoFrames - 1);
                const float frac = float(pos - double(idx0));
                m_resampleScratch[size_t(i) * 2] = stereoData[idx0 * 2] * (1.0f - frac) + stereoData[idx1 * 2] * frac;
                m_resampleScratch[size_t(i) * 2 + 1] = stereoData[idx0 * 2 + 1] * (1.0f - frac) + stereoData[idx1 * 2 + 1] * frac;
            }
            swiftify_live_buffer_push(m_liveBuffer.get(), m_resampleScratch.data(), m_resampleScratch.size());
        } else {
            swiftify_live_buffer_push(m_liveBuffer.get(), stereoData, size_t(stereoFrames) * kChannels);
        }
    } else if (routeToAnalyser) {
        m_core->analyseLive(stereoData, stereoFrames * qsizetype(kChannels), 1.0f);
    }
}

} // namespace swiftify

#include "LocalVideoPlayer.moc"
