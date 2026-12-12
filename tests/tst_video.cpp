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

#include "ViewRig.h"

#include "app/Fonts.h"
#include "library/LocalLibrary.h"
#include "library/LocalVideoProbe.h"
#include "playback/PlaybackState.h"
#include "spotify/SpotifyTypes.h"

#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QProcess>
#include <QQmlComponent>
#include <QQuickItem>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QVideoSink>
#include <QtQml/qqmlextensionplugin.h>

#include <cmath>

Q_IMPORT_QML_PLUGIN(SwiftifyPlugin)

using namespace swiftify;

namespace {

bool hasFfmpeg()
{
    return !QStandardPaths::findExecutable(QStringLiteral("ffmpeg")).isEmpty();
}

bool generateVideoFile(const QString &path, int width, int height, double durationSec,
                       const QString &title = {}, const QString &artist = {}, int sampleRate = 44100)
{
    QStringList args {
        QStringLiteral("-y"),
        QStringLiteral("-f"), QStringLiteral("lavfi"),
        QStringLiteral("-i"), QStringLiteral("color=c=dodgerblue:s=%1x%2:d=%3:r=24").arg(width).arg(height).arg(durationSec),
        QStringLiteral("-f"), QStringLiteral("lavfi"),
        QStringLiteral("-i"), QStringLiteral("sine=frequency=440:duration=%1:sample_rate=%2").arg(durationSec).arg(sampleRate),
        QStringLiteral("-c:v"), QStringLiteral("libx264"),
        QStringLiteral("-pix_fmt"), QStringLiteral("yuv420p"),
        QStringLiteral("-c:a"), QStringLiteral("aac"),
        QStringLiteral("-shortest"),
    };
    if (!title.isEmpty()) {
        args << QStringLiteral("-metadata") << (QStringLiteral("title=") + title);
    }
    if (!artist.isEmpty()) {
        args << QStringLiteral("-metadata") << (QStringLiteral("artist=") + artist);
    }
    args << path;
    QProcess proc;
    proc.start(QStringLiteral("ffmpeg"), args);
    return proc.waitForFinished(15'000) && proc.exitStatus() == QProcess::NormalExit && proc.exitCode() == 0;
}

bool generateAudioOnlyMp4(const QString &path, double durationSec)
{
    QStringList args {
        QStringLiteral("-y"),
        QStringLiteral("-f"), QStringLiteral("lavfi"),
        QStringLiteral("-i"), QStringLiteral("sine=frequency=440:duration=%1:sample_rate=44100").arg(durationSec),
        QStringLiteral("-c:a"), QStringLiteral("aac"),
        QStringLiteral("-metadata"), QStringLiteral("title=Audio Only MP4"),
        path,
    };
    QProcess proc;
    proc.start(QStringLiteral("ffmpeg"), args);
    return proc.waitForFinished(15'000) && proc.exitStatus() == QProcess::NormalExit && proc.exitCode() == 0;
}

} // namespace

class VideoTest : public QObject {
    Q_OBJECT

private slots:
    void initTestCase()
    {
        fonts::loadIconFont();
        fonts::loadInterfaceFont();
    }

    void videoExtensionsAreAcceptedByLocalLibrary()
    {
        QVERIFY(LocalLibrary::isMusicFile(QStringLiteral("/videos/clip.mp4")));
        QVERIFY(LocalLibrary::isMusicFile(QStringLiteral("/videos/clip.mkv")));
        QVERIFY(LocalLibrary::isMusicFile(QStringLiteral("/videos/clip.webm")));
        QVERIFY(LocalLibrary::isMusicFile(QStringLiteral("/videos/clip.mov")));
        QVERIFY(LocalLibrary::isMusicFile(QStringLiteral("/videos/clip.avi")));
        QVERIFY(LocalLibrary::isMusicFile(QStringLiteral("/videos/clip.m4v")));
        QVERIFY(LocalLibrary::isMusicFile(QStringLiteral("/videos/CLIP.MKV")));
        QVERIFY(LocalLibrary::isVideoExtension(QStringLiteral("/videos/clip.mkv")));
        QVERIFY(!LocalLibrary::isVideoExtension(QStringLiteral("/music/song.flac")));
        QVERIFY(!LocalLibrary::isMusicFile(QStringLiteral("/docs/notes.txt")));
    }

    void songJsonRoundTripsIsVideo()
    {
        Song video;
        video.name = QStringLiteral("Music Video");
        video.artists = QStringLiteral("Band");
        video.uri = QUrl::fromLocalFile(QStringLiteral("/videos/mv.mp4")).toString();
        video.durationMs = 123'000;
        video.isVideo = true;

        const Song restored = Song::fromJson(video.toJson());
        QVERIFY(restored.isVideo);
        QCOMPARE(restored.name, video.name);
        QCOMPARE(restored.uri, video.uri);

        Song audio;
        audio.name = QStringLiteral("Track");
        audio.uri = QUrl::fromLocalFile(QStringLiteral("/music/track.flac")).toString();
        QVERIFY(!Song::fromJson(audio.toJson()).isVideo);
    }

    void localLibraryScansVideosAndDistinguishesAudioOnlyMp4()
    {
        if (!hasFfmpeg()) {
            QSKIP("ffmpeg not available to synthesize test videos");
        }

        QTemporaryDir storage;
        QTemporaryDir media;
        const QString mp4Video = media.filePath(QStringLiteral("clip.mp4"));
        const QString mkvVideo = media.filePath(QStringLiteral("concert.mkv"));
        const QString mp4Audio = media.filePath(QStringLiteral("audio_only.mp4"));
        const QString bogusVideo = media.filePath(QStringLiteral("corrupt.mkv"));

        QVERIFY(generateVideoFile(mp4Video, 320, 180, 1.5, QStringLiteral("Blue Clip"), QStringLiteral("Test Artist")));
        QVERIFY(generateVideoFile(mkvVideo, 320, 240, 1.5, QStringLiteral("Live Set"), QStringLiteral("Test Band")));
        QVERIFY(generateAudioOnlyMp4(mp4Audio, 1.0));
        {
            QFile bogus(bogusVideo);
            QVERIFY(bogus.open(QIODevice::WriteOnly));
            bogus.write("this is not a valid mkv file");
        }

        QVERIFY(localvideo::mp4HasVideoTrack(mp4Video));
        QVERIFY(!localvideo::mp4HasVideoTrack(mp4Audio));

        Settings settings(storage.filePath(QStringLiteral("swiftify.conf")));
        LocalLibrary library(&settings, nullptr, storage.path());
        QSignalSpy scanned(&library, &LocalLibrary::scanned);
        QCOMPARE(library.addSources({QUrl::fromLocalFile(media.path())}), 1);
        QVERIFY(scanned.wait(15'000));

        QCOMPARE(library.songs()->count(), 3);
        const auto findByName = [&](const QString &name) -> Song {
            for (const Song &s : library.songs()->songs()) {
                if (s.name == name) {
                    return s;
                }
            }
            return {};
        };

        const Song foundMp4 = findByName(QStringLiteral("Blue Clip"));
        QVERIFY(foundMp4.isValid());
        QVERIFY(foundMp4.isVideo);
        QCOMPARE(foundMp4.artists, QStringLiteral("Test Artist"));
        QVERIFY(foundMp4.durationMs >= 1000);
        QVERIFY2(foundMp4.artworkUrl.isLocalFile(), "video should have an extracted thumbnail cover");
        QVERIFY(QFileInfo::exists(foundMp4.artworkUrl.toLocalFile()));
        QImage thumb(foundMp4.artworkUrl.toLocalFile());
        QVERIFY(!thumb.isNull());

        const Song foundMkv = findByName(QStringLiteral("Live Set"));
        QVERIFY(foundMkv.isValid());
        QVERIFY(foundMkv.isVideo);
        QVERIFY(foundMkv.durationMs >= 1000);
        QVERIFY(foundMkv.artworkUrl.isLocalFile());

        const Song foundAudioMp4 = findByName(QStringLiteral("Audio Only MP4"));
        QVERIFY(foundAudioMp4.isValid());
        QVERIFY(!foundAudioMp4.isVideo);
    }

    void videoPlaysAudioOnlyThenAttachesAndDetachesVideoMidPlayback()
    {
        if (!hasFfmpeg()) {
            QSKIP("ffmpeg not available to synthesize test videos");
        }

        QTemporaryDir directory;
        const QString videoPath = directory.filePath(QStringLiteral("wide.mp4"));
        QVERIFY(generateVideoFile(videoPath, 320, 180, 3.0, QStringLiteral("Wide Video"), QStringLiteral("Tester")));

        Settings settings(directory.filePath(QStringLiteral("swiftify.conf")));
        ErrorCenter errors {nullptr};
        MemoryCredentialStore credentials;
        QNetworkAccessManager network;
        testing::FakeCore core;
        SpotifySession session(&core, &credentials, &network, &errors);
        PlaybackController player(&core, &session, &settings, &errors);

        Song video;
        video.name = QStringLiteral("Wide Video");
        video.artists = QStringLiteral("Tester");
        video.uri = QUrl::fromLocalFile(videoPath).toString();
        video.durationMs = 3'000;
        video.isVideo = true;

        // start playing in normal screen (no VideoOutput attached)
        player.play(video, {video});
        QTRY_VERIFY_WITH_TIMEOUT(player.isPlaying(), 10'000);
        QVERIFY(!player.isLoading());
        QVERIFY(!player.isVideoReady());
        QVERIFY(core.take(QStringLiteral("playFile")) == nullptr);
        QVERIFY(player.durationMs() >= 2'000);

        // audio buffer output should feed live analysis for PlayerBar/SongRow meters
        QTRY_VERIFY_WITH_TIMEOUT(core.liveAnalysisCalls > 0, 5'000);
        QVERIFY(core.liveAnalysisSamples > 0);

        // now attach a QVideoSink mid-playback (entering immersive mode)
        QVideoSink sink;
        player.attachVideoOutput(&sink);
        QTRY_VERIFY_WITH_TIMEOUT(player.isVideoReady(), 5'000);
        QVERIFY2(std::abs(player.videoAspectRatio() - (16.0 / 9.0)) < 0.05,
                 qPrintable(QStringLiteral("expected ~1.778, got %1").arg(player.videoAspectRatio())));

        // seek, pause, resume
        player.seek(1'000);
        QCOMPARE(player.positionMs(), 1'000);
        player.pause();
        QVERIFY(!player.isPlaying());
        player.resume();
        QTRY_VERIFY_WITH_TIMEOUT(player.isPlaying(), 3'000);

        // detach video sink (leaving immersive mode): audio continues playing
        player.detachVideoOutput(&sink);
        QVERIFY(!player.isVideoReady());
        QVERIFY(player.isPlaying());

        // switching to an audio file stops the video player cleanly
        Song audio;
        audio.name = QStringLiteral("Regular Song");
        audio.uri = QUrl::fromLocalFile(directory.filePath(QStringLiteral("regular.flac"))).toString();
        player.play(audio, {audio});
        QTRY_VERIFY_WITH_TIMEOUT(core.pending.size() == 1, 3'000);
        auto call = core.take(QStringLiteral("playFile"));
        QVERIFY(call);
        call->succeed();
        QTRY_VERIFY_WITH_TIMEOUT(player.isPlaying(), 3'000);
        QVERIFY(!player.isVideoReady());
    }

    void immersiveShowsVideoAndDisablesImmersiveVisualizersOnly()
    {
        testing::ViewRig rig;
        rig.settings.setVisualizersEnabled(true);
        rig.settings.setImmersiveVisualizer(true);
        rig.settings.setPlayerBarVisualizer(true);
        rig.settings.setCircularVisualizer(false);

        Song audio;
        audio.name = QStringLiteral("Normal Song");
        audio.artists = QStringLiteral("Artist");
        audio.uri = QUrl::fromLocalFile(QStringLiteral("/music/normal.flac")).toString();
        audio.durationMs = 180'000;
        audio.isVideo = false;

        Song video;
        video.name = QStringLiteral("Music Video");
        video.artists = QStringLiteral("Artist");
        video.uri = QUrl::fromLocalFile(QStringLiteral("/videos/mv.mp4")).toString();
        video.durationMs = 180'000;
        video.isVideo = true;

        rig.player.play(audio, {audio, video});
        QCoreApplication::processEvents();
        if (auto call = rig.core.take(QStringLiteral("playFile"))) {
            call->succeed();
        }
        QTRY_VERIFY(rig.player.isPlaying());

        QQmlComponent component(&rig.engine);
        component.setData(
            "import QtQuick\n"
            "import Swiftify\n"
            "Item {\n"
            "    width: 1280; height: 780\n"
            "    ImmersivePlayer { id: imm; objectName: 'imm'; anchors.fill: parent }\n"
            "    PlayerBar { id: bar; objectName: 'bar'; width: 700; anchors.bottom: parent.bottom }\n"
            "}\n",
            QUrl());
        std::unique_ptr<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));
        qobject_cast<QQuickItem *>(root.get())->setParentItem(rig.window->contentItem());
        rig.window->show();
        QCoreApplication::processEvents();

        auto *imm = root->findChild<QQuickItem *>(QStringLiteral("imm"));
        auto *bar = root->findChild<QQuickItem *>(QStringLiteral("bar"));
        auto *nowPlaying = root->findChild<QQuickItem *>(QStringLiteral("immersiveNowPlaying"));
        auto *cover = root->findChild<QQuickItem *>(QStringLiteral("immersiveCover"));
        auto *videoFrame = root->findChild<QQuickItem *>(QStringLiteral("immersiveVideoFrame"));
        QVERIFY(imm && bar && nowPlaying && cover && videoFrame);

        // audio track: album cover visible, video frame inactive, bottom spectrum enabled, player bar meter enabled
        QVERIFY(!imm->property("showsVideo").toBool());
        QVERIFY(imm->property("showsSpectrum").toBool());
        QVERIFY(cover->isVisible());
        const qreal albumCoverHeight = cover->height();
        QVERIFY(!videoFrame->property("active").toBool());
        QVERIFY(bar->property("showsMeter").toBool());

        // circular visualizer enabled for audio track
        rig.settings.setCircularVisualizer(true);
        QCoreApplication::processEvents();
        QVERIFY(nowPlaying->property("showsRing").toBool());
        QVERIFY(!imm->property("showsSpectrum").toBool());

        // switch to video song: video frame replaces cover, BOTH ring & bottom spectrum disabled,
        // player bar meter stays enabled!
        rig.player.play(video, {audio, video});
        QCoreApplication::processEvents();

        QVERIFY(imm->property("showsVideo").toBool());
        QVERIFY(!cover->isVisible());
        QVERIFY(videoFrame->property("active").toBool());
        QVERIFY(videoFrame->isVisible());
        QVERIFY(!nowPlaying->property("showsRing").toBool());
        QVERIFY(!imm->property("showsSpectrum").toBool());
        QVERIFY(bar->property("showsMeter").toBool());

        // switching circularVisualizer off still keeps bottom spectrum disabled for videos
        rig.settings.setCircularVisualizer(false);
        QCoreApplication::processEvents();
        QVERIFY(!imm->property("showsSpectrum").toBool());
        QVERIFY(!nowPlaying->property("showsRing").toBool());

        // video frame preserves 16:9 aspect ratio and is large enough for comfortable viewing,
        // with details pushed down cleanly below it and still inside the window
        auto *details = root->findChild<QQuickItem *>(QStringLiteral("immersiveDetails"));
        QVERIFY(details);
        const qreal vw = videoFrame->width();
        const qreal vh = videoFrame->height();
        QVERIFY(vw > 0 && vh > 0);
        QVERIFY2(std::abs((vw / vh) - (16.0 / 9.0)) < 0.05,
                 qPrintable(QStringLiteral("expected 16:9 frame, got %1x%2").arg(vw).arg(vh)));
        QVERIFY2(vh > albumCoverHeight && vh >= 320 && vh <= 450 && vw >= 560,
                 qPrintable(QStringLiteral("expected balanced large video on 1280x780 (> cover %1), got %2x%3")
                                .arg(albumCoverHeight)
                                .arg(vw)
                                .arg(vh)));
        QVERIFY2(details->y() >= vh,
                 qPrintable(QStringLiteral("expected details below video: details.y=%1, vh=%2").arg(details->y()).arg(vh)));
        QVERIFY2(details->y() + details->height() <= imm->height(),
                 qPrintable(QStringLiteral("details overflowed bottom: %1 > %2").arg(details->y() + details->height()).arg(imm->height())));

        // on a 1920x1080 window the video scales up cleanly with breathing room
        auto *rootItem = qobject_cast<QQuickItem *>(root.get());
        rootItem->setSize(QSizeF(1920, 1080));
        QCoreApplication::processEvents();
        QVERIFY2(videoFrame->height() >= 520 && videoFrame->width() >= 920,
                 qPrintable(QStringLiteral("expected large video on 1920x1080, got %1x%2")
                                .arg(videoFrame->width())
                                .arg(videoFrame->height())));
        rootItem->setSize(QSizeF(1280, 780));
        QCoreApplication::processEvents();

        // switch back to audio song: visualizers and album cover return
        rig.player.play(audio, {audio, video});
        QCoreApplication::processEvents();
        QVERIFY(!imm->property("showsVideo").toBool());
        QVERIFY(cover->isVisible());
        QVERIFY(!videoFrame->property("active").toBool());
        QVERIFY(imm->property("showsSpectrum").toBool());
    }

    void videoEndOfTrackAdvancesQueueAndRepeatOneReplays()
    {
        if (!hasFfmpeg()) {
            QSKIP("ffmpeg not available to synthesize test videos");
        }

        QTemporaryDir directory;
        const QString shortVideoPath = directory.filePath(QStringLiteral("short.mp4"));
        QVERIFY(generateVideoFile(shortVideoPath, 160, 90, 0.5, QStringLiteral("Short Clip"), QStringLiteral("Tester")));

        Settings settings(directory.filePath(QStringLiteral("swiftify.conf")));
        ErrorCenter errors {nullptr};
        MemoryCredentialStore credentials;
        QNetworkAccessManager network;
        testing::FakeCore core;
        SpotifySession session(&core, &credentials, &network, &errors);
        PlaybackController player(&core, &session, &settings, &errors);

        Song shortVideo;
        shortVideo.name = QStringLiteral("Short Clip");
        shortVideo.uri = QUrl::fromLocalFile(shortVideoPath).toString();
        shortVideo.durationMs = 500;
        shortVideo.isVideo = true;

        Song nextAudio;
        nextAudio.name = QStringLiteral("Next Song");
        nextAudio.uri = QUrl::fromLocalFile(directory.filePath(QStringLiteral("next.flac"))).toString();
        nextAudio.durationMs = 10'000;

        // repeat one: short video finishes and restarts cleanly
        player.cycleRepeatMode(); // All
        player.cycleRepeatMode(); // One
        QCOMPARE(player.repeatMode(), PlaybackController::RepeatMode::One);
        player.play(shortVideo, {shortVideo, nextAudio});
        QTRY_VERIFY_WITH_TIMEOUT(player.isPlaying(), 5'000);
        QSignalSpy loadingSpy(&player, &PlaybackController::loadingChanged);
        // wait for the 0.5s clip to end and restart
        QTRY_VERIFY_WITH_TIMEOUT(loadingSpy.count() >= 1, 5'000);
        QTRY_VERIFY_WITH_TIMEOUT(player.isPlaying(), 5'000);
        QCOMPARE(player.currentSong().uri, shortVideo.uri);

        // repeat off: short video finishes and advances to nextAudio
        player.cycleRepeatMode(); // Off
        QCOMPARE(player.repeatMode(), PlaybackController::RepeatMode::Off);
        QTRY_VERIFY_WITH_TIMEOUT(player.currentSong().uri == nextAudio.uri, 5'000);
        auto call = core.take(QStringLiteral("playFile"));
        QVERIFY(call);
        call->succeed();
        QTRY_VERIFY_WITH_TIMEOUT(player.isPlaying(), 3'000);
    }

    void videoRoutesAudioThroughCoreLiveBufferAtNativeRate()
    {
        if (!hasFfmpeg()) {
            QSKIP("ffmpeg not available to synthesize test videos");
        }

        QTemporaryDir directory;
        const QString videoPath = directory.filePath(QStringLiteral("hd48k.mp4"));
        QVERIFY(generateVideoFile(videoPath, 320, 180, 2.0, QStringLiteral("48k Video"), QStringLiteral("Tester"), 48000));

        Settings settings(directory.filePath(QStringLiteral("swiftify.conf")));
        ErrorCenter errors {nullptr};
        MemoryCredentialStore credentials;
        QNetworkAccessManager network;
        testing::FakeCore core;
        core.fakeLiveRate = 48'000;
        SpotifySession session(&core, &credentials, &network, &errors);
        PlaybackController player(&core, &session, &settings, &errors);

        Song video;
        video.name = QStringLiteral("48k Video");
        video.uri = QUrl::fromLocalFile(videoPath).toString();
        video.durationMs = 2'000;
        video.isVideo = true;

        player.play(video, {video});
        QTRY_VERIFY_WITH_TIMEOUT(player.isPlaying(), 10'000);
        QVERIFY(core.playLiveCalls >= 1);
        QVERIFY(core.activeLiveBuffer != nullptr);
        QVERIFY(core.sounding);

        // verify playback advances in real time (neither stalled at 0 nor racing instantly to EOF)
        QTest::qWait(450);
        const int posAfter450 = player.livePositionMs();
        QVERIFY2(posAfter450 >= 150 && posAfter450 < 1800,
                 qPrintable(QStringLiteral("expected real-time pacing after 450ms, got %1ms").arg(posAfter450)));

        // pausing stops the live buffer immediately; resuming restarts it
        player.pause();
        QVERIFY(!player.isPlaying());
        QVERIFY(core.stopLiveCalls >= 1);
        QVERIFY(core.activeLiveBuffer == nullptr);
        QVERIFY(!core.sounding);

        const int prevPlayCalls = core.playLiveCalls;
        player.resume();
        QTRY_VERIFY_WITH_TIMEOUT(player.isPlaying(), 3'000);
        QVERIFY(core.playLiveCalls > prevPlayCalls);
        QVERIFY(core.activeLiveBuffer != nullptr);
        QVERIFY(core.sounding);

        // switching to an audio song cleanly stops the live buffer first
        Song audio;
        audio.name = QStringLiteral("Audio Track");
        audio.uri = QUrl::fromLocalFile(directory.filePath(QStringLiteral("a.flac"))).toString();
        player.play(audio, {audio});
        QTRY_VERIFY_WITH_TIMEOUT(core.pending.size() == 1, 3'000);
        QVERIFY(core.activeLiveBuffer == nullptr);
        auto call = core.take(QStringLiteral("playFile"));
        QVERIFY(call);
        call->succeed();
        QTRY_VERIFY_WITH_TIMEOUT(player.isPlaying(), 3'000);
    }
};

QTEST_MAIN(VideoTest)
#include "tst_video.moc"
