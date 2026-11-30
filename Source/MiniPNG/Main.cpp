#include <cstdint>
#include <filesystem>
#include <iostream>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

#include "Arguments.h"
#include "Minify.h"
#include "Utility.h"

static const char* SEPARATOR = "----------------------------------------";
static const char* DOUBLE_SEPARATOR = "========================================";

// Short form for progress lines.
static std::string formatBytes(uint64_t size)
{
	if (size < 1024)
	{
		return std::to_string(size) + " B";
	}

	if (size < 1024 * 1024)
	{
		return formatFixed(size / 1024.0, 1) + " KB";
	}

	return formatFixed(size / (1024.0 * 1024.0), 2) + " MB";
}

// Long form for the summary.
static std::string formatSize(uint64_t size)
{
	if (size < 1024)
	{
		return std::to_string(size) + " bytes";
	}

	if (size < 1024 * 1024)
	{
		return formatFixed(size / 1024.0, 2) + " KB";
	}

	return formatFixed(size / (1024.0 * 1024.0), 2) + " MB";
}

static double calculateReductionPct(uint64_t originalSize, uint64_t newSize)
{
	return originalSize > 0 ? (1.0 - (static_cast<double>(newSize) / static_cast<double>(originalSize))) * 100.0 : 0.0;
}

static void printResultMessage(const std::string& prefix, const std::string& file, uint64_t originalSize, uint64_t newSize)
{
	if (newSize < originalSize)
	{
		std::cout << prefix << ": " << file << " | " << formatBytes(originalSize) << " -> " << formatBytes(newSize) << " (" << formatFixed(calculateReductionPct(originalSize, newSize), 1) << "% smaller)\n";
	}
	else
	{
		std::cout << prefix << ": " << file << " (file couldn't be minified further)\n";
	}
}

// Reconstructs the size before the earlier minification from the stored reduction.
static uint64_t sizeBeforeMinification(uint64_t currentSize, const MinificationInfo& info)
{
	return info.reductionPct > 0.0 ? static_cast<uint64_t>(currentSize / (1.0 - info.reductionPct / 100.0)) : currentSize;
}

static std::string describeMinification(const MinificationInfo& info)
{
	if (info.lossless)
	{
		return "Lossless";
	}

	return "Quality " + std::to_string(info.quality.value_or(0)) + " (" + (info.ditheringMode ? ditheringModeToString(*info.ditheringMode) : "no dithering") + ")";
}

static int run(int argc, char** argv)
{
	const Arguments arguments = parseArguments(argc, argv);
	validateArguments(arguments);
	const DitheringMode ditheringMode = *parseDitheringMode(arguments.dithering);
	const bool explicitFiles = !arguments.files.empty();

	std::cout << "Settings:\n";
	std::cout << SEPARATOR << "\n";

	std::cout << "INPUT/OUTPUT:\n";
	if (arguments.directory)
	{
		std::cout << "  - Directory: " << arguments.directory->u8string() << "\n";
	}

	std::cout << "  - Mode: " << (explicitFiles ? "Specific Files Mode" : "Directory Mode") << "\n";
	std::cout << "  - In-place: " << (arguments.inplace ? "Yes" : "No") << "\n";

	std::cout << "\nOPERATION:\n";
	std::cout << "  - Lossless: " << (arguments.lossless ? "Yes" : "Off") << "\n";
	std::cout << "  - Force re-minify: " << (arguments.force ? "Yes" : "Off") << "\n";
	std::cout << "  - Skip already-minified: " << (arguments.skip ? "Yes" : "Off") << "\n";

	std::cout << "\nIMAGE QUALITY:\n";
	if (!arguments.lossless)
	{
		std::cout << "  - Quality: " << arguments.quality << "\n";

		const char* qualityDescription = "Maximum quality - largest files, perfect quality";
		if (arguments.quality <= 40)
		{
			qualityDescription = "Aggressive minification - smallest files, good quality (DEFAULT)";
		}
		else if (arguments.quality <= 55)
		{
			qualityDescription = "Balanced minification - small files, very good quality";
		}
		else if (arguments.quality <= 65)
		{
			qualityDescription = "High quality minification - medium files, excellent quality";
		}
		else if (arguments.quality <= 75)
		{
			qualityDescription = "Very high quality - larger files, near-perfect quality";
		}

		std::cout << "    (" << qualityDescription << "\n";

		int downsamplingFactor = 8;
		if (arguments.quality <= 40)
		{
			downsamplingFactor = 32;
		}
		else if (arguments.quality <= 55)
		{
			downsamplingFactor = 16;
		}
		else if (arguments.quality <= 70)
		{
			downsamplingFactor = 12;
		}

		std::cout << "     Downsampling: \xC3\xB7" << downsamplingFactor << ", Colors reduced for minification)\n";

		const char* ditheringDescription = "Auto (analyzes image to select best mode)";
		switch (ditheringMode)
		{
			case DitheringMode::None:
			{
				ditheringDescription = "None (clean gradients, may show banding)";
				break;
			}
			case DitheringMode::Ordered:
			{
				ditheringDescription = "Ordered/Bayer (balanced pattern)";
				break;
			}
			case DitheringMode::FloydSteinberg:
			{
				ditheringDescription = "Floyd-Steinberg (best for photos)";
				break;
			}
			case DitheringMode::MedianCut:
			{
				ditheringDescription = "Median Cut (excellent palette quality)";
				break;
			}
			default:
			{
				break;
			}
		}

		std::cout << "  - Dithering: " << ditheringDescription << "\n";
	}
	else
	{
		std::cout << "  - Quality: Perfect (lossless PNG optimization only)\n";
		std::cout << "  - Dithering: N/A (lossless mode)\n";
	}

	std::cout << "\nADVANCED PROCESSING:\n";
	if (arguments.smooth > 0.0f)
	{
		std::cout << "  - Smoothing: " << formatFixed(arguments.smooth, 1) << " (Gaussian blur before quantization)\n";
	}
	else
	{
		std::cout << "  - Smoothing: Off\n";
	}

	if (arguments.denoise)
	{
		std::cout << "  - Denoising: Yes (removes dithering artifacts in gradients)\n";
	}
	else
	{
		std::cout << "  - Denoising: Off\n";
	}

	std::cout << SEPARATOR << "\n";

	std::cout << "\n";
	if (arguments.lossless)
	{
		std::cout << "Minification mode: Lossless optimization\n";
		std::cout << "  - Removes unnecessary metadata.\n";
		std::cout << "  - Optimizes PNG compression (Zopfli algorithm).\n";
		std::cout << "  - Preserves perfect image quality.\n";
		std::cout << "  - Expected reduction: 10-30%.\n";
	}
	else
	{
		std::cout << "Minification mode: Lossy (Quality " << arguments.quality << ")\n";
		std::cout << "  - Reduces color palette through quantization.\n";
		std::cout << "  - Applies aggressive PNG optimization.\n";
		std::cout << "  - Maintains excellent visual quality.\n";

		const char* expectedReduction = "30-50%";
		if (arguments.quality <= 40)
		{
			expectedReduction = "70-77%";
		}
		else if (arguments.quality <= 55)
		{
			expectedReduction = "63-73%";
		}
		else if (arguments.quality <= 65)
		{
			expectedReduction = "57-70%";
		}
		else if (arguments.quality <= 75)
		{
			expectedReduction = "43-60%";
		}

		std::cout << "  - Expected reduction: " << expectedReduction << ".\n";
	}

	std::cout << "  - Files already minified by this tool will be skipped.\n";
	std::cout << "\n";

	std::vector<std::filesystem::path> files;
	if (explicitFiles)
	{
		std::cout << "Processing " << arguments.files.size() << " specified PNG files...\n";
		files = arguments.files;
	}
	else
	{
		if (arguments.directory)
		{
			std::cout << "Scanning directory '" << arguments.directory->u8string() << "' for PNG files...\n";
		}
		else
		{
			std::cout << "Scanning current directory for PNG files...\n";
		}

		files = findPngFiles(arguments.directory.value_or(std::filesystem::path(".")));
	}

	std::cout << "Found " << files.size() << " PNG files to process:\n";
	for (const std::filesystem::path& file : files)
	{
		std::cout << "  - " << file.u8string() << " (in-place)\n";
	}

	std::cout << "\n";
	std::cout << "Processing files...\n";

	// Prompt only for a single file the user pointed at, by name or by explicit quality or lossless settings, and never with --force or --skip.
	const size_t totalFiles = files.size();
	const bool singleFile = totalFiles == 1;
	const bool parametersExplicitlySet = isExplicitlySet(argc, argv, "--quality") || isExplicitlySet(argc, argv, "-q") || isExplicitlySet(argc, argv, "--lossless");
	const bool shouldPrompt = !arguments.force && !arguments.skip && singleFile && (explicitFiles || parametersExplicitlySet);
	if (shouldPrompt || (arguments.force && singleFile))
	{
		std::cout << "Processing file...\n";
		const std::filesystem::path& file = files[0];
		const std::string fileName = file.u8string();
		try
		{
			const ProcessingResult result = minifyPng(file, arguments.lossless, arguments.quality, ditheringMode, arguments.smooth, arguments.denoise, arguments.force);
			if (!result.previous)
			{
				printResultMessage("Minified", fileName, result.originalSize, result.newSize);
				return 0;
			}

			const MinificationInfo& info = *result.previous;
			std::cout << "File already minified:\n";
			std::cout << "  Mode: " << describeMinification(info) << "\n";
			std::cout << "  Original size: " << formatBytes(sizeBeforeMinification(result.originalSize, info)) << "\n";
			std::cout << "  Current size: " << formatBytes(result.originalSize) << " (" << formatFixed(info.reductionPct, 1) << "% reduction)\n";
			if (info.timestamp)
			{
				std::cout << "  Minified on: " << formatTimestamp(*info.timestamp) << "\n";
			}

			std::cout << "\nRe-minify? [y/N]: \n";
			std::string input;
			std::getline(std::cin, input);
			const std::string answer = toLower(trim(input));
			if (answer != "y" && answer != "yes")
			{
				std::cout << "Skipped.\n";
				return 0;
			}

			try
			{
				const ProcessingResult reminified = minifyPng(file, arguments.lossless, arguments.quality, ditheringMode, arguments.smooth, arguments.denoise, true);
				printResultMessage("Re-minified", fileName, reminified.originalSize, reminified.newSize);
			}
			catch (const std::exception& e)
			{
				std::cerr << "Error re-minifying " << fileName << ": " << e.what() << "\n";
			}
		}
		catch (const std::exception& e)
		{
			std::cerr << "Error processing " << fileName << ": " << e.what() << "\n";
		}

		return 0;
	}

	// Batch mode: files run in parallel and already minified files are skipped unless --force is set.
	std::vector<ProcessingResult> results;
	results.reserve(totalFiles);
	std::vector<std::pair<std::string, std::string>> errors;
	std::mutex outputMutex;
	size_t processed = 0;
	parallelFor(totalFiles, [&](size_t index)
	{
		const std::string fileName = files[index].u8string();
		try
		{
			ProcessingResult result = minifyPng(files[index], arguments.lossless, arguments.quality, ditheringMode, arguments.smooth, arguments.denoise, arguments.force);

			std::lock_guard<std::mutex> lock(outputMutex);
			processed++;
			const std::string progress = "[" + std::to_string(processed) + "/" + std::to_string(totalFiles) + "] ";
			if (result.previous)
			{
				const MinificationInfo& info = *result.previous;
				std::cout << progress << "Skipped: " << fileName << "\n";
				std::cout << "    Already minified | " << describeMinification(info) << " | Reduction: " << formatFixed(info.reductionPct, 1) << "%\n";
				std::cout << "    Original: " << formatBytes(sizeBeforeMinification(result.originalSize, info)) << " -> Minified: " << formatBytes(result.originalSize) << "\n";
				if (info.timestamp)
				{
					std::cout << "    Minified on: " << formatTimestamp(*info.timestamp) << "\n";
				}
			}
			else if (result.newSize == result.originalSize)
			{
				std::cout << progress << "No reduction: " << fileName << " (file couldn't be minified further)\n";
			}
			else
			{
				std::cout << progress << "Minified: " << fileName << " | " << formatBytes(result.originalSize) << " -> " << formatBytes(result.newSize) << " (" << formatFixed(calculateReductionPct(result.originalSize, result.newSize), 1) << "% smaller)\n";
			}

			results.push_back(std::move(result));
		}
		catch (const std::exception& e)
		{
			std::lock_guard<std::mutex> lock(outputMutex);
			std::cerr << "Error processing " << fileName << ": " << e.what() << "\n";
			errors.push_back(std::make_pair(fileName, std::string(e.what())));
		}
	});

	std::cout << "\n" << DOUBLE_SEPARATOR << "\n";
	std::cout << "MINIFICATION SUMMARY\n";
	std::cout << DOUBLE_SEPARATOR << "\n";
	std::cout << "Total files processed successfully: " << results.size() << "\n";

	if (!errors.empty())
	{
		std::cout << "Files with errors: " << errors.size() << "\n";
		std::cout << "\nErrors:\n";
		for (const std::pair<std::string, std::string>& error : errors)
		{
			std::cout << "  " << error.first << ": " << error.second << "\n";
		}
	}

	if (results.empty())
	{
		return 0;
	}

	size_t minifiedCount = 0;
	size_t skippedCount = 0;
	uint64_t totalOriginalSize = 0;
	uint64_t totalNewSize = 0;
	uint64_t minifiedOriginalSize = 0;
	uint64_t minifiedNewSize = 0;
	for (const ProcessingResult& result : results)
	{
		totalOriginalSize += result.originalSize;
		totalNewSize += result.newSize;
		if (result.newSize < result.originalSize)
		{
			minifiedCount++;
			minifiedOriginalSize += result.originalSize;
			minifiedNewSize += result.newSize;
		}
		else
		{
			skippedCount++;
		}
	}

	std::cout << "\nFiles minified: " << minifiedCount << "\n";
	std::cout << "Files skipped (already minified): " << skippedCount << "\n";

	const uint64_t totalSaved = totalOriginalSize > totalNewSize ? totalOriginalSize - totalNewSize : 0;
	const double totalSavedPct = totalOriginalSize > 0 ? (static_cast<double>(totalSaved) / static_cast<double>(totalOriginalSize)) * 100.0 : 0.0;

	std::cout << "\n" << SEPARATOR << "\n";
	std::cout << "SIZE STATISTICS\n";
	std::cout << SEPARATOR << "\n";
	std::cout << "Total original size:  " << formatSize(totalOriginalSize) << "\n";
	std::cout << "Total final size:     " << formatSize(totalNewSize) << "\n";
	std::cout << "Total space saved:    " << formatSize(totalSaved) << " (" << formatFixed(totalSavedPct, 1) << "%)\n";
	if (minifiedCount > 0)
	{
		std::cout << "Average compression (minified files only): " << formatFixed(calculateReductionPct(minifiedOriginalSize, minifiedNewSize), 1) << "%\n";
	}

	std::cout << DOUBLE_SEPARATOR << "\n";
	return 0;
}

int main(int argc, char** argv)
{
#ifdef _WIN32
	// The output contains UTF-8, for example the division sign.
	SetConsoleOutputCP(CP_UTF8);
#endif

	// Progress lines appear as they happen and keep their order relative to error output.
	std::cout.setf(std::ios::unitbuf);

	try
	{
		return run(argc, argv);
	}
	catch (const std::exception& e)
	{
		std::cerr << "Error: " << e.what() << "\n";
		return 1;
	}
}
