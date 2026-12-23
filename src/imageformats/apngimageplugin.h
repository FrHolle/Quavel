/*
 * Strawberry Music Player
 * Copyright 2026, Strawberrytag contributors
 *
 * Strawberry is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * Strawberry is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with Strawberry.  If not, see <http://www.gnu.org/licenses/>.
 *
 */

#ifndef APNGIMAGEPLUGIN_H
#define APNGIMAGEPLUGIN_H

#include <QByteArray>
#include <QImageIOPlugin>

class QIODevice;

// The plugin is linked into Strawberry and imported in main.cpp, the moc output is built with QT_STATICPLUGIN for that.
class StrawberryApngImagePlugin : public QImageIOPlugin {
  Q_OBJECT
  Q_PLUGIN_METADATA(IID "org.qt-project.Qt.QImageIOHandlerFactoryInterface" FILE "apngimageplugin.json")

 public:
  Capabilities capabilities(QIODevice *device, const QByteArray &format) const override;
  QImageIOHandler *create(QIODevice *device, const QByteArray &format) const override;
};

#endif  // APNGIMAGEPLUGIN_H
