#pragma once
#include <QString>

namespace glim {
enum class Startup { Off, On, Pending, Unavailable };
Startup startupState();
// Empty on success. Registration must leave the running reader alone.
QString setStartAtLogin(bool enabled);
} // namespace glim
