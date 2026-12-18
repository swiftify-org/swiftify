#pragma once

#include <QString>

namespace swiftify {

bool containsJapanese(const QString &text);
QString toRomaji(const QString &text);

} // namespace swiftify
