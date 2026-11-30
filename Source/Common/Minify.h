#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

enum class DitheringMode
{
	None, // Clean gradients, may show banding.
	FloydSteinberg, // Error diffusion, best for photos.
	Ordered, // Bayer pattern, balanced.
	MedianCut, // Median cut palette, excellent palette quality.
	Auto // Resolved per image by recommendDitheringMode.
};

// RGBA image, 4 bytes per pixel, rows top to bottom.
struct Image
{
	int width;
	int height;
	std::vector<uint8_t> pixels;

	uint8_t* at(int x, int y)
	{
		return &pixels[(static_cast<size_t>(y) * width + x) * 4];
	}

	const uint8_t* at(int x, int y) const
	{
		return &pixels[(static_cast<size_t>(y) * width + x) * 4];
	}
};

// Settings stored in the marker of a file this tool already minified.
struct MinificationInfo
{
	std::optional<int> quality;
	std::optional<DitheringMode> ditheringMode;
	bool lossless;
	double reductionPct;
	std::optional<std::string> timestamp;
};

struct ProcessingResult
{
	uint64_t originalSize;
	uint64_t newSize;

	// Set when the file was already minified and therefore left untouched.
	std::optional<MinificationInfo> previous;
};

// Minifies a PNG file in place. The file is only rewritten when the result is smaller. Unless force is set, a file carrying the marker is left untouched and its marker is returned. Throws on read, decode, encode or write failure.
ProcessingResult minifyPng(const std::filesystem::path& path, bool losslessOnly, int quality, DitheringMode ditheringMode, float smoothRadius, bool denoise, bool force);

// Returns the marker info when the PNG carries the marker of this tool.
std::optional<MinificationInfo> readMinificationInfo(const std::vector<uint8_t>& png);

// Inserts the marker as a tEXt chunk before IEND. Throws when the PNG structure is invalid.
std::vector<uint8_t> addMinificationMarker(const std::vector<uint8_t>& png, bool lossless, int quality, DitheringMode ditheringMode, double reductionPct);

// Accepts auto, none, ordered, floyd, floyd-steinberg, median and mediancut in any case.
std::optional<DitheringMode> parseDitheringMode(const std::string& text);

const char* ditheringModeToString(DitheringMode mode);
