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

#include "library/LocalVideoProbe.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QLoggingCategory>
#include <QMediaMetaData>
#include <QMediaPlayer>
#include <QSaveFile>
#include <QSize>
#include <QTimer>
#include <QUrl>
#include <QVideoFrame>
#include <QVideoSink>
#include <QtEndian>

#include <algorithm>
#include <cstring>

namespace swiftify::localvideo {

namespace {

Q_LOGGING_CATEGORY(lcVideoProbe, "swiftify.local.video", QtInfoMsg)

constexpr int kLoadTimeoutMs = 8'000;
constexpr int kThumbnailTimeoutMs = 3'000;
constexpr int kMaxThumbnailSize = 640;

const QStringList kFolderCovers {
    QStringLiteral("cover"), QStringLiteral("folder"),   QStringLiteral("front"),
    QStringLiteral("album"), QStringLiteral("albumart"), QStringLiteral("artwork"),
};
const QStringList kImageExtensions {
    QStringLiteral("jpg"), QStringLiteral("jpeg"), QStringLiteral("png"), QStringLiteral("webp"),
};

bool scanIsoBmffContainer(QFile &file, qint64 start, qint64 end, int depth)
{
    if (depth > 8 || start < 0 || start >= end) {
        return false;
    }
    qint64 offset = start;
    while (offset + 8 <= end) {
        if (!file.seek(offset)) {
            return false;
        }
        char header[8];
        if (file.read(header, 8) != 8) {
            return false;
        }
        quint64 boxSize = qFromBigEndian<quint32>(reinterpret_cast<const uchar *>(header));
        qint64 headerSize = 8;
        if (boxSize == 1) {
            char extended[8];
            if (offset + 16 > end || file.read(extended, 8) != 8) {
                return false;
            }
            boxSize = qFromBigEndian<quint64>(reinterpret_cast<const uchar *>(extended));
            headerSize = 16;
        } else if (boxSize == 0) {
            boxSize = quint64(end - offset);
        }
        if (boxSize < quint64(headerSize) || offset + qint64(boxSize) > end) {
            return false;
        }
        const qint64 payloadStart = offset + headerSize;
        const qint64 boxEnd = offset + qint64(boxSize);

        if (std::memcmp(header + 4, "moov", 4) == 0 || std::memcmp(header + 4, "trak", 4) == 0
            || std::memcmp(header + 4, "mdia", 4) == 0) {
            if (scanIsoBmffContainer(file, payloadStart, boxEnd, depth + 1)) {
                return true;
            }
        } else if (std::memcmp(header + 4, "hdlr", 4) == 0 && boxEnd - payloadStart >= 12) {
            if (file.seek(payloadStart + 8)) {
                char handler[4];
                if (file.read(handler, 4) == 4 && std::memcmp(handler, "vide", 4) == 0) {
                    return true;
                }
            }
        }

        offset = boxEnd;
    }
    return false;
}

QString folderCover(const QString &path)
{
    const QFileInfo info(path);
    const QFileInfoList entries = info.dir().entryInfoList(QDir::Files | QDir::Readable);
    int bestRank = -1;
    QString bestPath;
    for (const QFileInfo &candidate : entries) {
        if (!kImageExtensions.contains(candidate.suffix().toLower())) {
            continue;
        }
        const int rank = int(kFolderCovers.indexOf(candidate.completeBaseName().toLower()));
        if (rank >= 0 && (bestRank < 0 || rank < bestRank)) {
            bestRank = rank;
            bestPath = candidate.absoluteFilePath();
        }
    }
    return bestPath;
}

QString writeThumbnail(const QImage &source, const QString &artworkDirectory)
{
    if (source.isNull() || artworkDirectory.isEmpty()) {
        return {};
    }
    QImage image = source;
    if (std::max(image.width(), image.height()) > kMaxThumbnailSize) {
        image = image.scaled(kMaxThumbnailSize, kMaxThumbnailSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
    QByteArray encoded;
    QBuffer buffer(&encoded);
    if (!buffer.open(QIODevice::WriteOnly) || !image.save(&buffer, "JPEG", 85) || encoded.isEmpty()) {
        return {};
    }
    const QString hash = QString::fromLatin1(
        QCryptographicHash::hash(encoded, QCryptographicHash::Sha256).toHex().left(16));
    QDir().mkpath(artworkDirectory);
    const QString path = artworkDirectory + u'/' + hash + QStringLiteral(".jpg");
    if (!QFileInfo::exists(path)) {
        QSaveFile out(path);
        if (!out.open(QIODevice::WriteOnly) || out.write(encoded) != encoded.size() || !out.commit()) {
            return {};
        }
    }
    return path;
}

QString metadataString(const QMediaMetaData &meta, QMediaMetaData::Key key)
{
    const QVariant value = meta.value(key);
    if (!value.isValid()) {
        return {};
    }
    if (value.metaType().id() == QMetaType::QStringList) {
        const QStringList list = value.toStringList();
        QStringList cleaned;
        for (const QString &item : list) {
            const QString trimmed = item.trimmed();
            if (!trimmed.isEmpty()) {
                cleaned.append(trimmed);
            }
        }
        return cleaned.join(QStringLiteral(", "));
    }
    if (value.metaType().id() == QMetaType::QDate) {
        return value.toDate().toString(Qt::ISODate);
    }
    if (value.metaType().id() == QMetaType::QDateTime) {
        return value.toDateTime().date().toString(Qt::ISODate);
    }
    return value.toString().trimmed();
}

void mergeText(QJsonObject &tags, const char *jsonKey, const QString &value)
{
    if (value.isEmpty()) {
        return;
    }
    const QString key = QString::fromLatin1(jsonKey);
    if (tags.value(key).toString().trimmed().isEmpty()) {
        tags.insert(key, value);
    }
}

} // namespace

bool mp4HasVideoTrack(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }
    return scanIsoBmffContainer(file, 0, file.size(), 0);
}

QJsonObject probeVideoTags(const QString &path, const QString &artworkDirectory, const QJsonObject &baseTags)
{
    if (!QCoreApplication::instance()) {
        return baseTags;
    }

    QMediaPlayer player;
    QVideoSink sink;
    player.setVideoSink(&sink);

    bool loaded = false;
    bool failed = false;
    QEventLoop loadLoop;
    QTimer loadTimeout;
    loadTimeout.setSingleShot(true);
    loadTimeout.setInterval(kLoadTimeoutMs);
    QObject::connect(&loadTimeout, &QTimer::timeout, &loadLoop, [&] {
        failed = true;
        loadLoop.quit();
    });
    QObject::connect(&player, &QMediaPlayer::mediaStatusChanged, &loadLoop, [&](QMediaPlayer::MediaStatus status) {
        if (status == QMediaPlayer::LoadedMedia || status == QMediaPlayer::BufferedMedia) {
            loaded = true;
            loadLoop.quit();
        } else if (status == QMediaPlayer::InvalidMedia) {
            failed = true;
            loadLoop.quit();
        }
    });
    QObject::connect(&player, &QMediaPlayer::errorOccurred, &loadLoop, [&](QMediaPlayer::Error, const QString &err) {
        qCDebug(lcVideoProbe).noquote() << "probe error for" << path << ':' << err;
        failed = true;
        loadLoop.quit();
    });

    loadTimeout.start();
    player.setSource(QUrl::fromLocalFile(path));
    if (!loaded && !failed) {
        loadLoop.exec();
    }
    loadTimeout.stop();

    if (!loaded || failed) {
        player.stop();
        player.setVideoSink(nullptr);
        player.setSource({});
        return baseTags;
    }

    const bool hasVideo = player.hasVideo() || !player.videoTracks().isEmpty();
    const bool hasAudio = player.hasAudio() || !player.audioTracks().isEmpty();
    const qint64 durationMs = std::max<qint64>(0, player.duration());
    if (!hasVideo && !hasAudio) {
        player.stop();
        player.setVideoSink(nullptr);
        player.setSource({});
        return baseTags;
    }

    QJsonObject tags = baseTags;
    const QMediaMetaData meta = player.metaData();
    mergeText(tags, "title", metadataString(meta, QMediaMetaData::Title));
    QString artist = metadataString(meta, QMediaMetaData::ContributingArtist);
    if (artist.isEmpty()) {
        artist = metadataString(meta, QMediaMetaData::Author);
    }
    mergeText(tags, "artist", artist);
    mergeText(tags, "album", metadataString(meta, QMediaMetaData::AlbumTitle));
    mergeText(tags, "albumArtist", metadataString(meta, QMediaMetaData::AlbumArtist));
    mergeText(tags, "genre", metadataString(meta, QMediaMetaData::Genre));
    mergeText(tags, "date", metadataString(meta, QMediaMetaData::Date));
    if (!tags.contains(QStringLiteral("trackNumber"))) {
        const int track = meta.value(QMediaMetaData::TrackNumber).toInt();
        if (track > 0) {
            tags.insert(QStringLiteral("trackNumber"), track);
        }
    }
    if (tags.value(QStringLiteral("durationMs")).toInteger() <= 0 && durationMs > 0) {
        tags.insert(QStringLiteral("durationMs"), durationMs);
    } else if (!tags.contains(QStringLiteral("durationMs"))) {
        tags.insert(QStringLiteral("durationMs"), durationMs);
    }
    if (hasVideo) {
        tags.insert(QStringLiteral("isVideo"), true);
    }

    QSize resolution = meta.value(QMediaMetaData::Resolution).toSize();
    if (!resolution.isValid() && !player.videoTracks().isEmpty()) {
        resolution = player.videoTracks().first().value(QMediaMetaData::Resolution).toSize();
    }
    if (resolution.isValid() && resolution.width() > 0 && resolution.height() > 0) {
        tags.insert(QStringLiteral("videoWidth"), resolution.width());
        tags.insert(QStringLiteral("videoHeight"), resolution.height());
    }

    if (tags.value(QStringLiteral("artworkPath")).toString().trimmed().isEmpty()) {
        QString artworkPath;
        QImage embedded = meta.value(QMediaMetaData::CoverArtImage).value<QImage>();
        if (embedded.isNull()) {
            embedded = meta.value(QMediaMetaData::ThumbnailImage).value<QImage>();
        }
        if (!embedded.isNull()) {
            artworkPath = writeThumbnail(embedded, artworkDirectory);
        }
        if (artworkPath.isEmpty()) {
            artworkPath = folderCover(path);
        }
        if (artworkPath.isEmpty() && hasVideo && !artworkDirectory.isEmpty()) {
            QImage frameImage;
            QEventLoop frameLoop;
            QTimer frameTimeout;
            frameTimeout.setSingleShot(true);
            frameTimeout.setInterval(kThumbnailTimeoutMs);
            QObject::connect(&frameTimeout, &QTimer::timeout, &frameLoop, &QEventLoop::quit);
            QObject::connect(&sink, &QVideoSink::videoFrameChanged, &frameLoop, [&](const QVideoFrame &frame) {
                if (!frame.isValid() || !frameImage.isNull()) {
                    return;
                }
                QImage decoded = frame.toImage();
                if (!decoded.isNull()) {
                    frameImage = std::move(decoded);
                    frameLoop.quit();
                }
            });
            if (durationMs > 2'000) {
                player.setPosition(std::min<qint64>(durationMs / 10, 5'000));
            }
            frameTimeout.start();
            player.play();
            if (frameImage.isNull()) {
                frameLoop.exec();
            }
            frameTimeout.stop();
            if (!frameImage.isNull()) {
                if (!tags.contains(QStringLiteral("videoWidth")) && frameImage.width() > 0 && frameImage.height() > 0) {
                    tags.insert(QStringLiteral("videoWidth"), frameImage.width());
                    tags.insert(QStringLiteral("videoHeight"), frameImage.height());
                }
                artworkPath = writeThumbnail(frameImage, artworkDirectory);
            }
        }
        if (!artworkPath.isEmpty()) {
            tags.insert(QStringLiteral("artworkPath"), artworkPath);
        }
    }

    player.stop();
    player.setVideoSink(nullptr);
    player.setSource({});
    return tags;
}

} // namespace swiftify::localvideo
