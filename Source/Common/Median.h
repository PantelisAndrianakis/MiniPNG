#pragma once

#include <cstddef>

#include "Minify.h"

// Reduces the image to at most maxColors colors with the median cut algorithm. Alpha is kept per pixel.
Image quantizeImageWithMedian(const Image& image, size_t maxColors);
