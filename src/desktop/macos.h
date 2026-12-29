#pragma once
#include <QImage>
namespace glim {
QImage macSnapshot(quint32 window, int pid, QRect frame, QString& error);
} // namespace glim
