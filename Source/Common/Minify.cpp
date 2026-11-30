#include "Minify.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <stdexcept>

#include <lodepng.h>
#include <zopflipng_lib.h>

#include "Dithering.h"
#include "Median.h"
#include "Utility.h"

// The trailing null of the literal is part of the marker, it separates the tEXt keyword from its text.
static const char MARKER_STRING[] = "MiniPNG by P. Andrian.";
static const size_t MARKER_SIZE = sizeof(MARKER_STRING);
static const uint8_t PNG_SIGNATURE[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
static const size_t MAX_CHUNK_LENGTH = 10'000'000;
static const float PI = 3.14159265358979323846f;

// Bayer matrix centered around zero to avoid brightness bias.
static const int BAYER_MATRIX[4][4] = {{-8, 0, -6, 2}, {4, -4, 6, -2}, {-5, 3, -7, 1}, {7, -1, 5, -3}};

static uint32_t readBigEndian(const uint8_t* data)
{
	return (static_cast<uint32_t>(data[0]) << 24) | (static_cast<uint32_t>(data[1]) << 16) | (static_cast<uint32_t>(data[2]) << 8) | data[3];
}

static void appendBigEndian(std::vector<uint8_t>& output, uint32_t value)
{
	output.push_back(static_cast<uint8_t>(value >> 24));
	output.push_back(static_cast<uint8_t>(value >> 16));
	output.push_back(static_cast<uint8_t>(value >> 8));
	output.push_back(static_cast<uint8_t>(value));
}

static bool hasPngSignature(const std::vector<uint8_t>& png)
{
	return png.size() >= 8 && std::memcmp(png.data(), PNG_SIGNATURE, 8) == 0;
}

std::optional<DitheringMode> parseDitheringMode(const std::string& text)
{
	const std::string mode = toLower(text);
	if (mode == "auto")
	{
		return DitheringMode::Auto;
	}

	if (mode == "none")
	{
		return DitheringMode::None;
	}

	if (mode == "ordered")
	{
		return DitheringMode::Ordered;
	}

	if (mode == "floyd" || mode == "floyd-steinberg")
	{
		return DitheringMode::FloydSteinberg;
	}

	if (mode == "median" || mode == "mediancut")
	{
		return DitheringMode::MedianCut;
	}

	return std::nullopt;
}

const char* ditheringModeToString(DitheringMode mode)
{
	switch (mode)
	{
		case DitheringMode::None:
		{
			return "none";
		}
		case DitheringMode::Ordered:
		{
			return "ordered";
		}
		case DitheringMode::FloydSteinberg:
		{
			return "floyd";
		}
		case DitheringMode::MedianCut:
		{
			return "median";
		}
		default:
		{
			return "auto";
		}
	}
}

// Parses the text after the marker, for example quality=40,dithering=floyd,lossless=false,reduction=73.0,timestamp=2026-02-06T20:15:30Z.
static MinificationInfo parseMarkerText(const std::string& text)
{
	MinificationInfo info = {std::nullopt, std::nullopt, false, 0.0, std::nullopt};
	size_t start = 0;
	while (start <= text.size())
	{
		const size_t comma = std::min(text.find(',', start), text.size());
		const std::string pair = text.substr(start, comma - start);
		start = comma + 1;

		// Only exact key=value pairs count.
		const size_t equals = pair.find('=');
		if (equals == std::string::npos || pair.find('=', equals + 1) != std::string::npos)
		{
			continue;
		}

		const std::string key = pair.substr(0, equals);
		const std::string value = pair.substr(equals + 1);
		if (key == "quality")
		{
			int quality = 0;
			info.quality = parseByte(value, quality) ? std::optional<int>(quality) : std::nullopt;
		}
		else if (key == "dithering")
		{
			info.ditheringMode = parseDitheringMode(value);
		}
		else if (key == "lossless")
		{
			info.lossless = value == "true";
		}
		else if (key == "reduction")
		{
			double reduction = 0.0;
			info.reductionPct = parseDouble(value, reduction) ? reduction : 0.0;
		}
		else if (key == "timestamp")
		{
			info.timestamp = value;
		}
	}

	return info;
}

std::optional<MinificationInfo> readMinificationInfo(const std::vector<uint8_t>& png)
{
	if (!hasPngSignature(png))
	{
		return std::nullopt;
	}

	size_t position = 8;
	while (position + 12 <= png.size())
	{
		const size_t length = readBigEndian(&png[position]);
		const size_t dataEnd = position + 8 + length;
		if (std::memcmp(&png[position + 4], "tEXt", 4) == 0 && dataEnd <= png.size() && length >= MARKER_SIZE && std::memcmp(&png[position + 8], MARKER_STRING, MARKER_SIZE) == 0)
		{
			return parseMarkerText(std::string(png.begin() + position + 8 + MARKER_SIZE, png.begin() + dataEnd));
		}

		if (length > MAX_CHUNK_LENGTH)
		{
			break;
		}

		// Length, type, data and CRC.
		position += 12 + length;
	}

	return std::nullopt;
}

std::vector<uint8_t> addMinificationMarker(const std::vector<uint8_t>& png, bool lossless, int quality, DitheringMode ditheringMode, double reductionPct)
{
	if (!hasPngSignature(png))
	{
		throw std::runtime_error("Invalid PNG signature");
	}

	size_t iendPosition = std::string::npos;
	size_t position = 8;
	while (position + 12 <= png.size())
	{
		const size_t length = readBigEndian(&png[position]);
		if (std::memcmp(&png[position + 4], "IEND", 4) == 0)
		{
			iendPosition = position;
			break;
		}

		if (length > MAX_CHUNK_LENGTH)
		{
			throw std::runtime_error("Invalid PNG chunk length");
		}

		position += 12 + length;
	}

	if (iendPosition == std::string::npos)
	{
		throw std::runtime_error("IEND chunk not found");
	}

	const std::string reduction = formatFixed(reductionPct, 1);
	const std::string timestamp = iso8601Timestamp();
	const std::string info = lossless ? "lossless=true,reduction=" + reduction + ",timestamp=" + timestamp : "quality=" + std::to_string(quality) + ",dithering=" + ditheringModeToString(ditheringMode) + ",lossless=false,reduction=" + reduction + ",timestamp=" + timestamp;

	// The CRC covers the chunk type and data.
	std::vector<uint8_t> chunk = {'t', 'E', 'X', 't'};
	chunk.insert(chunk.end(), MARKER_STRING, MARKER_STRING + MARKER_SIZE);
	chunk.insert(chunk.end(), info.begin(), info.end());

	std::vector<uint8_t> result;
	result.reserve(png.size() + chunk.size() + 8);
	result.insert(result.end(), png.begin(), png.begin() + iendPosition);
	appendBigEndian(result, static_cast<uint32_t>(chunk.size() - 4));
	result.insert(result.end(), chunk.begin(), chunk.end());
	appendBigEndian(result, lodepng_crc32(chunk.data(), chunk.size()));
	result.insert(result.end(), png.begin() + iendPosition, png.end());
	return result;
}

// Lossless optimization matching the oxipng settings of the Rust version: safe chunk stripping, hidden colors of transparent pixels cleaned, no interlacing, bit depth, color type and palette reduction (LodePNG auto convert) and Zopfli deflate.
static std::vector<uint8_t> optimizePng(const std::vector<uint8_t>& png, const std::string& errorPrefix)
{
	ZopfliPNGOptions options;
	options.lossy_transparent = true;
	options.keepchunks = {"cICP", "iCCP", "sRGB", "pHYs"};

	std::vector<uint8_t> result;
	const int error = ZopfliPNGOptimize(png, options, false, &result);
	if (error != 0)
	{
		throw std::runtime_error(errorPrefix + lodepng_error_text(error));
	}

	return result;
}

static Image decodePng(const std::vector<uint8_t>& png)
{
	Image image = {0, 0, {}};
	unsigned width = 0;
	unsigned height = 0;
	const unsigned error = lodepng::decode(image.pixels, width, height, png);
	if (error != 0)
	{
		throw std::runtime_error(std::string("Failed to decode PNG: ") + lodepng_error_text(error));
	}

	image.width = static_cast<int>(width);
	image.height = static_cast<int>(height);
	return image;
}

static std::vector<uint8_t> encodePng(const Image& image)
{
	// Stored deflate blocks keep this fast, ZopfliPNG recompresses the result anyway.
	lodepng::State state;
	state.encoder.auto_convert = 0;
	state.encoder.zlibsettings.btype = 0;

	std::vector<uint8_t> png;
	const unsigned error = lodepng::encode(png, image.pixels, static_cast<unsigned>(image.width), static_cast<unsigned>(image.height), state);
	if (error != 0)
	{
		throw std::runtime_error(std::string("Failed to encode quantized image: ") + lodepng_error_text(error));
	}

	return png;
}

// Darkens shadows before quantization. Highlights and alpha stay unchanged.
static void applyDarkening(Image& image)
{
	for (size_t i = 0; i < image.pixels.size(); i += 4)
	{
		for (size_t c = i; c < i + 3; c++)
		{
			const uint8_t value = image.pixels[c];
			if (value < 16)
			{
				image.pixels[c] = static_cast<uint8_t>(value * 0.8f);
			}
			else if (value < 32)
			{
				image.pixels[c] = static_cast<uint8_t>(value * 0.9f);
			}
		}
	}
}

static float gaussian(float x, float sigma)
{
	return (1.0f / (std::sqrt(2.0f * PI) * sigma)) * std::exp(-(x * x) / (2.0f * (sigma * sigma)));
}

// Weights of one output position for a blur pass along a line of the given size, as image 0.23 resampling computes them.
static void blurWeights(int position, int size, float sigma, int& left, std::vector<float>& weights, float& sum)
{
	const float support = 2.0f * sigma;
	const float center = static_cast<float>(position) + 0.5f;
	left = static_cast<int>(std::clamp(static_cast<long long>(std::floor(center - support)), 0LL, static_cast<long long>(size - 1)));
	const int right = static_cast<int>(std::clamp(static_cast<long long>(std::ceil(center + support)), static_cast<long long>(left + 1), static_cast<long long>(size)));

	weights.clear();
	sum = 0.0f;
	for (int i = left; i < right; i++)
	{
		const float weight = gaussian(static_cast<float>(i) - (center - 0.5f), sigma);
		weights.push_back(weight);
		sum += weight;
	}
}

static uint8_t roundChannel(float value)
{
	return static_cast<uint8_t>(std::round(std::clamp(value, 0.0f, 255.0f)));
}

// Gaussian blur identical to image::imageops::blur of image 0.23: a vertical pass, then a horizontal pass, rounding to 8 bits after each.
static Image gaussianBlur(const Image& image, float sigma)
{
	std::vector<float> weights;
	int left = 0;
	float sum = 0.0f;

	Image vertical = image;
	for (int y = 0; y < image.height; y++)
	{
		blurWeights(y, image.height, sigma, left, weights, sum);
		for (int x = 0; x < image.width; x++)
		{
			float total[4] = {0.0f, 0.0f, 0.0f, 0.0f};
			for (size_t i = 0; i < weights.size(); i++)
			{
				const uint8_t* source = image.at(x, left + static_cast<int>(i));
				for (int c = 0; c < 4; c++)
				{
					total[c] += static_cast<float>(source[c]) * weights[i];
				}
			}

			uint8_t* target = vertical.at(x, y);
			for (int c = 0; c < 4; c++)
			{
				target[c] = roundChannel(total[c] / sum);
			}
		}
	}

	Image result = vertical;
	for (int x = 0; x < image.width; x++)
	{
		blurWeights(x, image.width, sigma, left, weights, sum);
		for (int y = 0; y < image.height; y++)
		{
			float total[4] = {0.0f, 0.0f, 0.0f, 0.0f};
			for (size_t i = 0; i < weights.size(); i++)
			{
				const uint8_t* source = vertical.at(left + static_cast<int>(i), y);
				for (int c = 0; c < 4; c++)
				{
					total[c] += static_cast<float>(source[c]) * weights[i];
				}
			}

			uint8_t* target = result.at(x, y);
			for (int c = 0; c < 4; c++)
			{
				target[c] = roundChannel(total[c] / sum);
			}
		}
	}

	return result;
}

// Rounds a channel to the nearest multiple of factor.
static uint8_t quantizeChannel(int value, int factor)
{
	const int clamped = std::clamp(value, 0, 255);
	const int quantized = ((clamped + factor / 2) / factor) * factor;
	return static_cast<uint8_t>(std::min(quantized, 255));
}

static Image applyNoDithering(const Image& image, int factor)
{
	Image result = image;
	parallelFor(static_cast<size_t>(image.height), [&](size_t row)
	{
		const int y = static_cast<int>(row);
		for (int x = 0; x < image.width; x++)
		{
			const uint8_t* source = image.at(x, y);
			uint8_t* target = result.at(x, y);
			for (int c = 0; c < 3; c++)
			{
				target[c] = quantizeChannel(source[c], factor);
			}
		}
	});

	return result;
}

static int* bufferPixel(std::vector<int>& buffer, int width, int x, int y)
{
	return &buffer[(static_cast<size_t>(y) * width + x) * 4];
}

// Serpentine scan (alternating direction per row) avoids worm artifacts, and only 7/8 of the error is diffused for softer gradients.
static Image applyFloydSteinbergDithering(const Image& image, int factor)
{
	// Diffused error pushes values outside 0 to 255, so work in int.
	std::vector<int> buffer(image.pixels.begin(), image.pixels.end());
	const int width = image.width;
	const int height = image.height;
	for (int y = 0; y < height; y++)
	{
		const bool forward = y % 2 == 0;
		for (int i = 0; i < width; i++)
		{
			const int x = forward ? i : width - 1 - i;
			int* pixel = bufferPixel(buffer, width, x, y);
			int error[3];
			for (int c = 0; c < 3; c++)
			{
				const int quantized = quantizeChannel(pixel[c], factor);
				error[c] = ((pixel[c] - quantized) * 7) / 8;
				pixel[c] = quantized;
			}

			// Ahead is the next pixel in scan direction: 7/16 ahead, then 3/16 below behind, 5/16 below and 1/16 below ahead.
			const int ahead = forward ? x + 1 : x - 1;
			const int behind = forward ? x - 1 : x + 1;
			const bool aheadInside = ahead >= 0 && ahead < width;
			const bool behindInside = behind >= 0 && behind < width;
			const bool belowInside = y + 1 < height;
			for (int c = 0; c < 3; c++)
			{
				if (aheadInside)
				{
					bufferPixel(buffer, width, ahead, y)[c] += (error[c] * 7) / 16;
				}

				if (belowInside && behindInside)
				{
					bufferPixel(buffer, width, behind, y + 1)[c] += (error[c] * 3) / 16;
				}

				if (belowInside)
				{
					bufferPixel(buffer, width, x, y + 1)[c] += (error[c] * 5) / 16;
				}

				if (belowInside && aheadInside)
				{
					bufferPixel(buffer, width, ahead, y + 1)[c] += error[c] / 16;
				}
			}
		}
	}

	// Every color channel now holds a quantized value and alpha is untouched, so all values fit a byte.
	Image result = {width, height, std::vector<uint8_t>(buffer.size())};
	for (size_t i = 0; i < buffer.size(); i++)
	{
		result.pixels[i] = static_cast<uint8_t>(buffer[i]);
	}

	return result;
}

static Image applyOrderedDithering(const Image& image, int factor)
{
	Image result = image;
	parallelFor(static_cast<size_t>(image.height), [&](size_t row)
	{
		const int y = static_cast<int>(row);
		for (int x = 0; x < image.width; x++)
		{
			// The threshold scales with the quantization step.
			const int threshold = (BAYER_MATRIX[y % 4][x % 4] * factor) / 32;
			const uint8_t* source = image.at(x, y);
			uint8_t* target = result.at(x, y);
			for (int c = 0; c < 3; c++)
			{
				target[c] = quantizeChannel(source[c] + threshold, factor);
			}
		}
	});

	return result;
}

static double pixelDiff(const uint8_t* first, const uint8_t* second)
{
	return (std::abs(first[0] - second[0]) + std::abs(first[1] - second[1]) + std::abs(first[2] - second[2])) / 3.0;
}

// A noisy gradient has few edges (under 15%) but an average neighbor difference above 15, typically dithering noise. Block border pixels are skipped.
static bool isNoisyGradientBlock(const Image& image, int startX, int startY, int endX, int endY)
{
	int edgeCount = 0;
	int totalPixels = 0;
	double varianceSum = 0.0;
	for (int y = std::max(startY, 1); y < endY - 1; y++)
	{
		for (int x = std::max(startX, 1); x < endX - 1; x++)
		{
			const uint8_t* center = image.at(x, y);
			const uint8_t* rightPixel = image.at(x + 1, y);
			const uint8_t* bottomPixel = image.at(x, y + 1);
			if (pixelDiff(center, rightPixel) > 30.0 || pixelDiff(center, bottomPixel) > 30.0)
			{
				edgeCount++;
			}

			const double neighborDiffs = pixelDiff(center, image.at(x - 1, y)) + pixelDiff(center, rightPixel) + pixelDiff(center, image.at(x, y - 1)) + pixelDiff(center, bottomPixel);
			varianceSum += neighborDiffs / 4.0;
			totalPixels++;
		}
	}

	const double edgeDensity = totalPixels > 0 ? static_cast<double>(edgeCount) / totalPixels : 0.0;
	const double averageVariance = totalPixels > 0 ? varianceSum / totalPixels : 0.0;
	return edgeDensity < 0.15 && averageVariance > 15.0;
}

// Replaces each inner pixel of the block with the 3x3 median of the source, alpha kept.
static void applyMedianFilterToBlock(const Image& source, Image& target, int startX, int startY, int endX, int endY)
{
	uint8_t values[3][9];
	for (int y = std::max(startY, 1); y < endY - 1; y++)
	{
		for (int x = std::max(startX, 1); x < endX - 1; x++)
		{
			int count = 0;
			for (int dy = -1; dy <= 1; dy++)
			{
				for (int dx = -1; dx <= 1; dx++)
				{
					const uint8_t* pixel = source.at(x + dx, y + dy);
					for (int c = 0; c < 3; c++)
					{
						values[c][count] = pixel[c];
					}

					count++;
				}
			}

			uint8_t* pixel = target.at(x, y);
			for (int c = 0; c < 3; c++)
			{
				std::sort(values[c], values[c] + 9);
				pixel[c] = values[c][4];
			}
		}
	}
}

// Removes dithering noise in gradient areas and leaves detailed areas untouched, judged per 8x8 block.
static Image applySelectiveDenoising(const Image& image)
{
	const int blockSize = 8;
	Image result = image;
	for (int blockY = 0; blockY < image.height; blockY += blockSize)
	{
		for (int blockX = 0; blockX < image.width; blockX += blockSize)
		{
			const int endX = std::min(blockX + blockSize, image.width);
			const int endY = std::min(blockY + blockSize, image.height);
			if (isNoisyGradientBlock(image, blockX, blockY, endX, endY))
			{
				applyMedianFilterToBlock(image, result, blockX, blockY, endX, endY);
			}
		}
	}

	return result;
}

// Quantizes colors with the chosen dithering and returns the result encoded as PNG.
static std::vector<uint8_t> applyQuantization(Image& image, int quality, DitheringMode ditheringMode, float smoothRadius, bool denoise)
{
	applyDarkening(image);

	// Smoothing before quantization reduces banding, especially without dithering.
	if (smoothRadius > 0.0f)
	{
		image = gaussianBlur(image, smoothRadius);
	}

	// Higher quality, smaller quantization step.
	int factor = 8;
	if (quality <= 40)
	{
		factor = 32;
	}
	else if (quality <= 55)
	{
		factor = 16;
	}
	else if (quality <= 70)
	{
		factor = 12;
	}

	Image quantized;
	switch (ditheringMode)
	{
		case DitheringMode::None:
		{
			quantized = applyNoDithering(image, factor);
			break;
		}
		case DitheringMode::FloydSteinberg:
		{
			quantized = applyFloydSteinbergDithering(image, factor);
			break;
		}
		case DitheringMode::Ordered:
		{
			quantized = applyOrderedDithering(image, factor);
			break;
		}
		case DitheringMode::MedianCut:
		{
			// Smaller quantization step, more palette colors.
			const size_t maxColors = factor == 32 ? 128 : factor == 16 ? 256 : factor == 12 ? 512 : 1024;
			quantized = quantizeImageWithMedian(image, maxColors);
			break;
		}
		default:
		{
			throw std::runtime_error("Auto dithering mode should be resolved before quantization");
		}
	}

	if (denoise)
	{
		quantized = applySelectiveDenoising(quantized);
	}

	return encodePng(quantized);
}

ProcessingResult minifyPng(const std::filesystem::path& path, bool losslessOnly, int quality, DitheringMode ditheringMode, float smoothRadius, bool denoise, bool force)
{
	std::error_code error;
	const uint64_t originalSize = std::filesystem::file_size(path, error);
	if (error)
	{
		throw std::runtime_error("Failed to get file metadata: " + error.message());
	}

	std::vector<uint8_t> source;
	if (!readFile(path, source))
	{
		throw std::runtime_error("Failed to read source file: " + path.u8string());
	}

	if (!force)
	{
		const std::optional<MinificationInfo> previous = readMinificationInfo(source);
		if (previous)
		{
			return ProcessingResult{originalSize, originalSize, previous};
		}
	}

	DitheringMode effectiveDithering = ditheringMode;
	std::vector<uint8_t> minified;
	if (losslessOnly)
	{
		minified = optimizePng(source, "Failed to optimize PNG: ");
	}
	else
	{
		Image image = decodePng(source);
		if (ditheringMode == DitheringMode::Auto)
		{
			effectiveDithering = recommendDitheringMode(image);
		}

		minified = optimizePng(applyQuantization(image, quality, effectiveDithering, smoothRadius, denoise), "Failed to optimize quantized PNG: ");
	}

	// The file keeps its original content unless the result is smaller.
	const uint64_t newSize = minified.size();
	if (newSize >= originalSize)
	{
		return ProcessingResult{originalSize, originalSize, std::nullopt};
	}

	const double reductionPct = (1.0 - (static_cast<double>(newSize) / static_cast<double>(originalSize))) * 100.0;
	if (!writeFile(path, addMinificationMarker(minified, losslessOnly, quality, effectiveDithering, reductionPct)))
	{
		throw std::runtime_error("Failed to write to target file: " + path.u8string());
	}

	return ProcessingResult{originalSize, newSize, std::nullopt};
}
