#pragma once
#include "config.h"
#include <QJsonObject>
namespace glim {
QJsonObject command(const QString& verb);
QStringList applications();
QStringList profiles(const Config& cfg);
QHash<QString, QString> profileFields(const Profile& p, const QString& section);
bool commit(const QString& before, const QString& next, QString& error);
int terminal();
int cli(const QStringList& args);
} // namespace glim
