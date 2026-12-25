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

#include <QByteArray>
#include <QString>

namespace swiftify::logging {

/// sets the required logging environment variables for the respective OS:
/// - QT_FORCE_STDERR_LOGGING = 1 (forces Qt logs to stderr on all platforms)
/// - QT_LOGGING_RULES = swiftify.*=true (enables all swiftify categories)
/// - RUST_LOG = info,spotify_core=debug,librespot=info (rust core and librespot)
/// - QT_MESSAGE_PATTERN (timestamp, level, category, and message)
/// - QT_ASSUME_STDERR_HAS_CONSOLE = 1 (on Windows)
void applyEnvironmentVariables();

/// whether a SWIFTIFY_LOG value requests logging (non-empty and not 0/false/no/off)
bool isTruthyEnvValue(const QByteArray &value);

/// whether the command-line arguments request logging (--log)
bool hasLogArgument(int argc, const char *const *argv);

/// checks if logging is requested (via --log, SWIFTIFY_LOG, or settings), sets
/// the OS variables, rotates old logs, redirects stderr/stdout to swiftify.log
/// in the log directory, installs the formatted message handler and crash hooks.
void setupLogging(int argc = 0, char *argv[] = nullptr);

/// whether logging is active for the current process session
bool isActive();

} // namespace swiftify::logging
