#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

struct Arguments
{
	// PNG files to process. When empty, the directory is scanned.
	std::vector<std::filesystem::path> files;

	// Directory to scan. The current directory when not set.
	std::optional<std::filesystem::path> directory;

	// Files are always processed in place, the flag is kept for backward compatibility.
	bool inplace;

	bool lossless;

	// Re-minify files carrying the marker without prompting.
	bool force;

	// Skip files carrying the marker without prompting.
	bool skip;

	// Lossy quality from 1 to 100. Higher means better quality and larger files.
	int quality;

	// One of auto, none, ordered, floyd or median.
	std::string dithering;

	// Gaussian blur radius applied before quantization, 0 turns it off.
	float smooth;

	// Removes dithering noise in gradient areas after quantization.
	bool denoise;
};

// Parses the command line. Prints help or version and exits for -h and -V. Throws on unknown options and missing or unreadable values.
Arguments parseArguments(int argc, char** argv);

// Throws when a value is out of range, options conflict or a given file is not an existing PNG file.
void validateArguments(const Arguments& arguments);

// True when the exact option appears on the command line.
bool isExplicitlySet(int argc, char** argv, const std::string& option);
