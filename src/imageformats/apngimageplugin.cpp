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

#include <QByteArray>
#include <QIODevice>
#include <QImageIOPlugin>

#include "apngimagehandler.h"
#include "apngimageplugin.h"

QImageIOPlugin::Capabilities StrawberryApngImagePlugin::capabilities(QIODevice *device, const QByteArray &format) const {

  if (format == "apng") return Capabilities(CanRead);
  if (!format.isEmpty() || !device || !device->isOpen()) return Capabilities();

  // Without a format, the plugin is only used for animated PNG images, Qt asks it before its own PNG reader, which reads still images.
  if (device->isReadable() && ApngImageHandler::CanRead(device)) return Capabilities(CanRead);

  return Capabilities();

}

QImageIOHandler *StrawberryApngImagePlugin::create(QIODevice *device, const QByteArray &format) const {

  QImageIOHandler *handler = new ApngImageHandler;
  handler->setDevice(device);
  handler->setFormat(format.isEmpty() ? QByteArray("apng") : format);

  return handler;

}
