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

pragma Singleton
pragma ComponentBehavior: Bound
import QtQuick
import Swiftify

// opens the one song options menu the window keeps, from any row, card or button.
QtObject {
    signal requested(song song, bool allowsPlaylistRemoval, bool allowsQueueRemoval, Item anchor)

    function open(song: song, allowsPlaylistRemoval: bool) {
        requested(song, allowsPlaylistRemoval, false, null)
    }

    function openAt(song: song, allowsPlaylistRemoval: bool, anchor: Item) {
        requested(song, allowsPlaylistRemoval, false, anchor)
    }

    function openFromQueue(song: song, allowsQueueRemoval: bool) {
        requested(song, false, allowsQueueRemoval, null)
    }
}
