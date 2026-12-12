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

#include <QJsonObject>
#include <QString>

namespace swiftify::localvideo {

/// fast ISO BMFF header scan: true when an mp4/m4v/mov file contains a track
/// whose media handler (`moov` -> `trak` -> `mdia` -> `hdlr`) is `vide`.
/// ignores embedded cover art (`covr` atoms) and skips `mdat` payloads.
bool mp4HasVideoTrack(const QString &path);

/// probes a local video file for metadata, duration, video presence and a
/// cover thumbnail (written into `artworkDirectory` when needed). merges into
/// `baseTags` so existing tags read by the audio tagger win. returns an empty
/// object if the file cannot be read as playable media.
QJsonObject probeVideoTags(const QString &path, const QString &artworkDirectory,
                           const QJsonObject &baseTags = {});

} // namespace swiftify::localvideo
