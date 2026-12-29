#pragma once
#include "config.h"
#include <QJsonObject>
namespace glim {
QJsonObject command(const QString& verb);
QString runtimeDirectory();
bool readerActive();
bool initializeConfig(QString& error);
QString readerWarning(const QJsonObject& state);
QStringList applications();
QStringList profiles(const Config& cfg);
int terminal();
int cli(const QStringList& args);
} // namespace glim
