#pragma once

#include <QImage>
#include <QString>

#include <vector>

namespace kaos::reactor {

// 3D colour tables for the LUT effect: size^3 RGBA texels, red fastest, then green,
// then blue (the .cube order). Inputs and outputs are display (sRGB-encoded) colours
// in 0..1, as the shader looks them up.

// The table that leaves every colour as it is.
std::vector<float> IdentityLut(int size);

// A table that moves the colours of `source` toward those of `reference`, matched in
// Oklab: the lightness by its distribution (histogram matching, kept monotonic and
// smooth), and the colour, at each lightness, by its mean and spread (a linear
// optimal-transport map of the a/b plane). Out-of-gamut results keep their lightness
// and hue and lose chroma. The same picture for both gives the identity table.
std::vector<float> MatchLut(const QImage& source, const QImage& reference, int size = 33);

// `full` mixed with the identity table, in Oklab: 0 is the identity, 1 is `full`.
std::vector<float> BlendLut(const std::vector<float>& full, int size, float amount);

// `image` through a table (trilinear, as in the shader), for previews.
QImage ApplyLut(const QImage& image, const std::vector<float>& rgba, int size);

// Reads a .cube 3D LUT into `rgba`. False on a bad file, with `error` set.
bool ReadCubeLut(const QString& path, std::vector<float>& rgba, int& size, QString& error);

// Writes a table as a .cube file (LUT_3D_SIZE, red-fastest rows). False if the file
// cannot be written.
bool WriteCubeLut(const QString& path, const std::vector<float>& rgba, int size,
                  const QString& title, QString& error);

// A table packed for a project file (16 bits per channel, base64) and back. Unpack
// gives an empty table on bad data.
QByteArray         PackLut(const std::vector<float>& rgba, int size);
std::vector<float> UnpackLut(const QByteArray& packed, int size);

} // namespace kaos::reactor
