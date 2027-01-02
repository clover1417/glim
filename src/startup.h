#pragma once
#include <QString>

namespace glim {
bool startsAtLogin();
// Empty on success. Registration must leave the running reader alone.
QString setStartAtLogin(bool enabled);
} // namespace glim
