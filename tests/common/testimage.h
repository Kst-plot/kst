/***************************************************************************
 *                                                                         *
 *   copyright : (C) 2026 C. Barth Netterfield                             *
 *                   netterfield@astro.utoronto.ca                         *
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 ***************************************************************************/

#ifndef TESTIMAGE_H
#define TESTIMAGE_H

#include <QImage>
#include <QString>

// A 32x32 gray PNG with known pixels, for tests of the QImage data source. (They used to read the
// application icon, whose pixels changed when the icon was redrawn.)
//
// Pixel (px, py), py counted down from the top row as in QImage, has gray value
// (px + 32*py) & 0xff: every value 0..255 appears 4 times. Red, green and blue are equal, so
// qGray() returns the value exactly.
//
// As a matrix the image is flipped so y points up: matrix (x, y) is pixel (x, 31 - y).
// As a vector it is read row by row from the top: sample i is pixel (i % 32, i / 32), value i & 0xff.

namespace TestImage {

const int size = 32;

inline int gray(int px, int py) {
  return (px + size * py) & 0xff;
}

// the value of matrix element (x, y)
inline double matrixValue(int x, int y) {
  return gray(x, size - 1 - y);
}

// writes the image into dir and returns its path (empty on failure)
inline QString write(const QString &dir) {
  QImage image(size, size, QImage::Format_RGB32);
  for (int py = 0; py < size; ++py) {
    for (int px = 0; px < size; ++px) {
      const int v = gray(px, py);
      image.setPixel(px, py, qRgb(v, v, v));
    }
  }
  const QString path = dir + "/testimage.png";
  return image.save(path, "PNG") ? path : QString();
}

}

#endif
