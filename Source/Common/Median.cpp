#include "Median.h"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <map>
#include <unordered_map>
#include <utility>
#include <vector>

#include "Utility.h"

// Colors are packed as 0xRRGGBBAA.
struct ColorCount
{
	uint32_t color;
	uint32_t count;
};

// A box in RGB space holding sampled colors with their frequencies.
struct ColorBox
{
	std::vector<ColorCount> colors;
	int minimum[3];
	int maximum[3];
};

static uint32_t packColor(const uint8_t* pixel)
{
	return (static_cast<uint32_t>(pixel[0]) << 24) | (static_cast<uint32_t>(pixel[1]) << 16) | (static_cast<uint32_t>(pixel[2]) << 8) | pixel[3];
}

// Channel 0 is red, 1 green, 2 blue, 3 alpha.
static int colorChannel(uint32_t color, int channel)
{
	return static_cast<int>((color >> (24 - channel * 8)) & 0xFF);
}

static void updateBounds(ColorBox& box)
{
	for (int c = 0; c < 3; c++)
	{
		box.minimum[c] = 255;
		box.maximum[c] = 0;
	}

	for (const ColorCount& entry : box.colors)
	{
		for (int c = 0; c < 3; c++)
		{
			box.minimum[c] = std::min(box.minimum[c], colorChannel(entry.color, c));
			box.maximum[c] = std::max(box.maximum[c], colorChannel(entry.color, c));
		}
	}
}

static int boxRange(const ColorBox& box, int channel)
{
	return box.maximum[channel] - box.minimum[channel];
}

// Cuts the box at the median of its widest channel. The upper half moves to upper. Returns false when the box holds fewer than 2 colors.
static bool splitBox(ColorBox& box, ColorBox& upper)
{
	if (box.colors.size() < 2)
	{
		return false;
	}

	int channel = 2;
	if (boxRange(box, 0) >= boxRange(box, 1) && boxRange(box, 0) >= boxRange(box, 2))
	{
		channel = 0;
	}
	else if (boxRange(box, 1) >= boxRange(box, 2))
	{
		channel = 1;
	}

	std::stable_sort(box.colors.begin(), box.colors.end(), [channel](const ColorCount& first, const ColorCount& second) { return colorChannel(first.color, channel) < colorChannel(second.color, channel); });

	const size_t middle = box.colors.size() / 2;
	upper.colors.assign(box.colors.begin() + middle, box.colors.end());
	box.colors.resize(middle);
	updateBounds(box);
	updateBounds(upper);
	return true;
}

// Frequency weighted average color of the box. Its alpha is unused, output pixels keep their own.
static uint32_t averageColor(const ColorBox& box)
{
	uint64_t sum[3] = {0, 0, 0};
	uint64_t totalCount = 0;
	for (const ColorCount& entry : box.colors)
	{
		for (int c = 0; c < 3; c++)
		{
			sum[c] += static_cast<uint64_t>(colorChannel(entry.color, c)) * entry.count;
		}

		totalCount += entry.count;
	}

	if (totalCount == 0)
	{
		return 0x000000FF;
	}

	return (static_cast<uint32_t>(sum[0] / totalCount) << 24) | (static_cast<uint32_t>(sum[1] / totalCount) << 16) | (static_cast<uint32_t>(sum[2] / totalCount) << 8) | 0xFF;
}

// Nearest palette color by squared RGB distance.
static uint32_t findClosestPaletteColor(uint32_t color, const std::vector<uint32_t>& palette)
{
	uint32_t bestColor = palette[0];
	int bestDistance = std::numeric_limits<int>::max();
	for (uint32_t paletteColor : palette)
	{
		int distance = 0;
		for (int c = 0; c < 3; c++)
		{
			const int difference = colorChannel(color, c) - colorChannel(paletteColor, c);
			distance += difference * difference;
		}

		if (distance < bestDistance)
		{
			bestDistance = distance;
			bestColor = paletteColor;
			if (distance == 0)
			{
				break;
			}
		}
	}

	return bestColor;
}

Image quantizeImageWithMedian(const Image& image, size_t maxColors)
{
	// Every 4th pixel in both directions is enough, median cut needs color variety, not every pixel. Invisible pixels would only waste palette entries. The ordered map keeps the result deterministic.
	std::map<uint32_t, uint32_t> colorCounts;
	for (int y = 0; y < image.height; y += 4)
	{
		for (int x = 0; x < image.width; x += 4)
		{
			if (image.at(x, y)[3] > 0)
			{
				colorCounts[packColor(image.at(x, y))]++;
			}
		}
	}

	std::vector<ColorBox> boxes(1);
	boxes[0].colors.reserve(colorCounts.size());
	for (const std::pair<const uint32_t, uint32_t>& entry : colorCounts)
	{
		boxes[0].colors.push_back(ColorCount{entry.first, entry.second});
	}

	updateBounds(boxes[0]);

	// Split the box with the largest total range until the palette is full or the largest box cannot be split.
	boxes.reserve(maxColors);
	while (boxes.size() < maxColors)
	{
		size_t largestIndex = 0;
		int largestRange = 0;
		for (size_t i = 0; i < boxes.size(); i++)
		{
			const int range = boxRange(boxes[i], 0) + boxRange(boxes[i], 1) + boxRange(boxes[i], 2);
			if (range > largestRange)
			{
				largestRange = range;
				largestIndex = i;
			}
		}

		ColorBox upper;
		if (!splitBox(boxes[largestIndex], upper))
		{
			break;
		}

		boxes.push_back(std::move(upper));
	}

	std::vector<uint32_t> palette;
	palette.reserve(boxes.size());
	for (const ColorBox& box : boxes)
	{
		palette.push_back(averageColor(box));
	}

	Image result = {image.width, image.height, std::vector<uint8_t>(image.pixels.size())};
	parallelFor(static_cast<size_t>(image.height), [&](size_t row)
	{
		// Neighboring pixels often repeat, so each row caches its lookups.
		std::unordered_map<uint32_t, uint32_t> cache;
		const int y = static_cast<int>(row);
		for (int x = 0; x < image.width; x++)
		{
			const uint32_t color = packColor(image.at(x, y));
			std::unordered_map<uint32_t, uint32_t>::iterator cached = cache.find(color);
			const uint32_t quantized = cached != cache.end() ? cached->second : cache.emplace(color, findClosestPaletteColor(color, palette)).first->second;
			// The palette only replaces the color, alpha stays as it was.
			uint8_t* target = result.at(x, y);
			for (int c = 0; c < 3; c++)
			{
				target[c] = static_cast<uint8_t>(colorChannel(quantized, c));
			}

			target[3] = image.at(x, y)[3];
		}
	});

	return result;
}
