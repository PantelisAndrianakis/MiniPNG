#pragma once

#include <cstddef>

#include "Minify.h"

// Reduces the image to at most maxColors colors with the median cut algorithm. Every output pixel gets alpha 255.
Image quantizeImageWithMedian(const Image& image, size_t maxColors);
