#include "Dithering.h"

#include <algorithm>
#include <bitset>
#include <cmath>
#include <cstdlib>
#include <vector>

static double brightness(const uint8_t* pixel)
{
	return pixel[0] * 0.299 + pixel[1] * 0.587 + pixel[2] * 0.114;
}

static int colorDistance(const uint8_t* first, const uint8_t* second)
{
	return std::abs(first[0] - second[0]) + std::abs(first[1] - second[1]) + std::abs(first[2] - second[2]);
}

// Average color change between horizontal neighbors, sampled every 4th pixel. Lower is smoother.
static double calculateGradientSmoothness(const Image& image)
{
	double totalGradient = 0.0;
	int count = 0;
	for (int y = 0; y < image.height; y += 4)
	{
		for (int x = 0; x + 1 < image.width; x += 4)
		{
			totalGradient += colorDistance(image.at(x, y), image.at(x + 1, y));
			count++;
		}
	}

	return count > 0 ? totalGradient / count : 0.0;
}

// Gradient magnitude of the brightness with simplified Sobel kernels.
static double calculatePixelGradient(const Image& image, int x, int y)
{
	const double gx = -brightness(image.at(x - 1, y - 1)) - 2.0 * brightness(image.at(x - 1, y)) - brightness(image.at(x - 1, y + 1)) + brightness(image.at(x + 1, y - 1)) + 2.0 * brightness(image.at(x + 1, y)) + brightness(image.at(x + 1, y + 1));
	const double gy = -brightness(image.at(x - 1, y - 1)) - 2.0 * brightness(image.at(x, y - 1)) - brightness(image.at(x + 1, y - 1)) + brightness(image.at(x - 1, y + 1)) + 2.0 * brightness(image.at(x, y + 1)) + brightness(image.at(x + 1, y + 1));
	return std::sqrt(gx * gx + gy * gy);
}

// Share of sampled pixels on an edge. Higher means more detail.
static double calculateEdgeDensity(const Image& image)
{
	int edgeCount = 0;
	int totalPixels = 0;
	for (int y = 1; y < image.height - 1; y += 4)
	{
		for (int x = 1; x < image.width - 1; x += 4)
		{
			if (calculatePixelGradient(image, x, y) > 30.0)
			{
				edgeCount++;
			}

			totalPixels++;
		}
	}

	return totalPixels > 0 ? static_cast<double>(edgeCount) / totalPixels : 0.0;
}

// Unique colors after bucketing each channel to 16 levels.
static int calculateColorDiversity(const Image& image)
{
	std::bitset<4096> colors;
	for (size_t i = 0; i < image.pixels.size(); i += 4)
	{
		colors.set((image.pixels[i] / 16) * 256 + (image.pixels[i + 1] / 16) * 16 + image.pixels[i + 2] / 16);
	}

	return static_cast<int>(colors.count());
}

// Brightness variance of the pixels inside one block.
static double calculateBlockVariance(const Image& image, int startX, int startY, int endX, int endY)
{
	double sum = 0.0;
	for (int y = startY; y < endY; y++)
	{
		for (int x = startX; x < endX; x++)
		{
			sum += brightness(image.at(x, y));
		}
	}

	const double count = static_cast<double>((endX - startX) * (endY - startY));
	const double mean = sum / count;
	double varianceSum = 0.0;
	for (int y = startY; y < endY; y++)
	{
		for (int x = startX; x < endX; x++)
		{
			const double difference = brightness(image.at(x, y)) - mean;
			varianceSum += difference * difference;
		}
	}

	return varianceSum / count;
}

// Median brightness variance of 8x8 blocks. Lower means a more uniform image.
static double calculateLocalVariance(const Image& image)
{
	std::vector<double> variances;
	variances.reserve(static_cast<size_t>((image.width + 7) / 8) * ((image.height + 7) / 8));
	for (int blockY = 0; blockY < image.height; blockY += 8)
	{
		for (int blockX = 0; blockX < image.width; blockX += 8)
		{
			variances.push_back(calculateBlockVariance(image, blockX, blockY, std::min(blockX + 8, image.width), std::min(blockY + 8, image.height)));
		}
	}

	if (variances.empty())
	{
		return 0.0;
	}

	std::sort(variances.begin(), variances.end());
	return variances[variances.size() / 2];
}

// Share of sampled pixels differing strongly from at least 2 of their 4 neighbors. Higher means more photo like.
static double calculateDetailFrequency(const Image& image)
{
	int highFrequencyCount = 0;
	int totalSamples = 0;
	for (int y = 2; y < image.height - 2; y += 4)
	{
		for (int x = 2; x < image.width - 2; x += 4)
		{
			const uint8_t* center = image.at(x, y);
			const uint8_t* neighbors[4] = {image.at(x - 1, y), image.at(x + 1, y), image.at(x, y - 1), image.at(x, y + 1)};
			int changes = 0;
			for (const uint8_t* neighbor : neighbors)
			{
				if (colorDistance(center, neighbor) > 20)
				{
					changes++;
				}
			}

			if (changes >= 2)
			{
				highFrequencyCount++;
			}

			totalSamples++;
		}
	}

	return totalSamples > 0 ? static_cast<double>(highFrequencyCount) / totalSamples : 0.0;
}

DitheringMode recommendDitheringMode(const Image& image)
{
	const double gradientSmoothness = calculateGradientSmoothness(image);
	const double edgeDensity = calculateEdgeDensity(image);
	const int colorDiversity = calculateColorDiversity(image);
	const double localVariance = calculateLocalVariance(image);
	const double detailFrequency = calculateDetailFrequency(image);

	// Thresholds tuned for optimal results.
	const double SMOOTH_GRADIENT_THRESHOLD = 5.0;
	const double LOW_EDGE_THRESHOLD = 0.15;
	const double LOW_VARIANCE_THRESHOLD = 200.0;
	const int LOW_COLOR_DIVERSITY = 100;
	const int MODERATE_COLOR_DIVERSITY = 300;
	const int HIGH_COLOR_DIVERSITY = 500;
	const double HIGH_DETAIL_FREQUENCY = 0.25;
	const double PHOTO_EDGE_THRESHOLD = 0.35;

	// Very smooth gradient with low complexity: no dithering is cleanest.
	if (gradientSmoothness < SMOOTH_GRADIENT_THRESHOLD && edgeDensity < LOW_EDGE_THRESHOLD && localVariance < LOW_VARIANCE_THRESHOLD)
	{
		return DitheringMode::None;
	}

	// Simple image with few colors.
	if (colorDiversity < LOW_COLOR_DIVERSITY && edgeDensity < LOW_EDGE_THRESHOLD)
	{
		return DitheringMode::None;
	}

	// Many distinct color regions but not photo like, such as logos, illustrations and UI.
	if (colorDiversity > MODERATE_COLOR_DIVERSITY && colorDiversity < HIGH_COLOR_DIVERSITY && edgeDensity > LOW_EDGE_THRESHOLD && edgeDensity < PHOTO_EDGE_THRESHOLD && detailFrequency < HIGH_DETAIL_FREQUENCY)
	{
		return DitheringMode::MedianCut;
	}

	// Photo like with high detail frequency.
	if (detailFrequency > HIGH_DETAIL_FREQUENCY && edgeDensity > PHOTO_EDGE_THRESHOLD && colorDiversity > MODERATE_COLOR_DIVERSITY)
	{
		return DitheringMode::FloydSteinberg;
	}

	// High complexity photo like content.
	if (edgeDensity > 0.4 && localVariance > 600.0 && colorDiversity > HIGH_COLOR_DIVERSITY)
	{
		return DitheringMode::FloydSteinberg;
	}

	// Moderately complex but still fairly smooth images, and everything else, get the balanced ordered pattern.
	return DitheringMode::Ordered;
}
