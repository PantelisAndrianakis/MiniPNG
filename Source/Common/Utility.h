#pragma once

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

// Reads a whole file. Returns false when the file cannot be opened.
bool readFile(const std::filesystem::path& path, std::vector<uint8_t>& bytes);

// Writes a whole file, replacing it. Returns false on any write failure.
bool writeFile(const std::filesystem::path& path, const std::vector<uint8_t>& bytes);

std::string toLower(const std::string& text);

std::string trim(const std::string& text);

// Parses a whole string as an integer from 0 to 255, an optional leading plus allowed.
bool parseByte(const std::string& text, int& value);

// Parses a whole string as a decimal number. Leading whitespace and trailing garbage are rejected.
bool parseDouble(const std::string& text, double& value);

// Formats a number with a fixed count of decimals.
std::string formatFixed(double value, int decimals);

// Checks the extension only, case insensitive.
bool isPngFile(const std::filesystem::path& path);

// Recursively collects PNG files. Unreadable subdirectories are reported and skipped. Throws when the directory itself fails or holds no PNG file.
std::vector<std::filesystem::path> findPngFiles(const std::filesystem::path& directory);

// Returns the current UTC time as 2026-02-06T20:15:30Z.
std::string iso8601Timestamp();

// Converts 2026-02-06T20:15:30Z to 2026-02-06 at 20:15. Returns the input unchanged when it does not match.
std::string formatTimestamp(const std::string& isoTimestamp);

// Set on worker threads so nested parallelFor calls run serially instead of oversubscribing the CPU.
extern thread_local bool insideParallelWorker;

// Runs body(index) for every index below count on all hardware threads.
template<typename Body>
void parallelFor(size_t count, const Body& body)
{
	const unsigned int hardwareThreads = std::thread::hardware_concurrency();
	const size_t threadCount = std::min<size_t>(hardwareThreads > 0 ? hardwareThreads : 4, count);
	if (insideParallelWorker || threadCount <= 1)
	{
		for (size_t index = 0; index < count; index++)
		{
			body(index);
		}

		return;
	}

	std::atomic<size_t> next(0);
	std::vector<std::thread> workers;
	workers.reserve(threadCount);
	for (size_t t = 0; t < threadCount; t++)
	{
		workers.emplace_back([&]()
		{
			insideParallelWorker = true;
			while (true)
			{
				const size_t index = next++;
				if (index >= count)
				{
					return;
				}

				body(index);
			}
		});
	}

	for (std::thread& thread : workers)
	{
		thread.join();
	}
}
