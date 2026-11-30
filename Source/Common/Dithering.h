#pragma once

#include "Minify.h"

// Analyzes gradients, edges, color diversity, local variance and detail frequency to pick None, Ordered, FloydSteinberg or MedianCut.
DitheringMode recommendDitheringMode(const Image& image);
