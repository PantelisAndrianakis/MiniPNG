#include "Utility.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

thread_local bool insideParallelWorker = false;

bool readFile(const std::filesystem::path& path, std::vector<uint8_t>& bytes)
{
	std::ifstream input(path, std::ios::binary);
	if (!input)
	{
		return false;
	}

	bytes.assign(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
	return !input.bad();
}

bool writeFile(const std::filesystem::path& path, const std::vector<uint8_t>& bytes)
{
	std::ofstream output(path, std::ios::binary | std::ios::trunc);
	if (!output)
	{
		return false;
	}

	output.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
	output.close();
	return !output.fail();
}

std::string toLower(const std::string& text)
{
	std::string result = text;
	for (char& c : result)
	{
		if (c >= 'A' && c <= 'Z')
		{
			c = static_cast<char>(c - 'A' + 'a');
		}
	}

	return result;
}

std::string trim(const std::string& text)
{
	const size_t first = text.find_first_not_of(" \t\r\n");
	if (first == std::string::npos)
	{
		return std::string();
	}

	const size_t last = text.find_last_not_of(" \t\r\n");
	return text.substr(first, last - first + 1);
}

bool parseByte(const std::string& text, int& value)
{
	const size_t start = !text.empty() && text[0] == '+' ? 1 : 0;
	if (start == text.size())
	{
		return false;
	}

	int result = 0;
	for (size_t i = start; i < text.size(); i++)
	{
		if (text[i] < '0' || text[i] > '9')
		{
			return false;
		}

		result = result * 10 + (text[i] - '0');
		if (result > 255)
		{
			return false;
		}
	}

	value = result;
	return true;
}

bool parseDouble(const std::string& text, double& value)
{
	if (text.empty() || std::isspace(static_cast<unsigned char>(text[0])))
	{
		return false;
	}

	char* end = nullptr;
	const double result = std::strtod(text.c_str(), &end);
	if (*end != '\0')
	{
		return false;
	}

	value = result;
	return true;
}

std::string formatFixed(double value, int decimals)
{
	char buffer[64];
	std::snprintf(buffer, sizeof(buffer), "%.*f", decimals, value);
	return buffer;
}

bool isPngFile(const std::filesystem::path& path)
{
	return toLower(path.extension().u8string()) == ".png";
}

static void collectPngFiles(const std::filesystem::path& directory, std::vector<std::filesystem::path>& files)
{
	std::error_code error;
	if (!std::filesystem::is_directory(directory, error))
	{
		throw std::runtime_error("Not a directory: " + directory.u8string());
	}

	for (const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator(directory))
	{
		const std::filesystem::path& path = entry.path();
		if (std::filesystem::is_directory(path, error))
		{
			// A failing subdirectory is reported and the scan continues with the others.
			try
			{
				collectPngFiles(path, files);
			}
			catch (const std::exception& e)
			{
				std::cerr << "Error processing directory " << path.u8string() << ": " << e.what() << "\n";
			}
		}
		else if (isPngFile(path))
		{
			files.push_back(path);
		}
	}
}

std::vector<std::filesystem::path> findPngFiles(const std::filesystem::path& directory)
{
	std::vector<std::filesystem::path> files;
	collectPngFiles(directory, files);
	if (files.empty())
	{
		throw std::runtime_error("No matching files found in the directory or subdirectories.");
	}

	return files;
}

std::string iso8601Timestamp()
{
	const std::time_t now = std::time(nullptr);
	std::tm utc = {};
#ifdef _WIN32
	gmtime_s(&utc, &now);
#else
	gmtime_r(&now, &utc);
#endif
	char buffer[32];
	std::strftime(buffer, sizeof(buffer), "%Y-%m-%dT%H:%M:%SZ", &utc);
	return buffer;
}

std::string formatTimestamp(const std::string& isoTimestamp)
{
	const size_t separator = isoTimestamp.find('T');
	if (separator == std::string::npos)
	{
		return isoTimestamp;
	}

	const size_t nextSeparator = isoTimestamp.find('T', separator + 1);
	std::string time = isoTimestamp.substr(separator + 1, nextSeparator == std::string::npos ? std::string::npos : nextSeparator - separator - 1);
	while (!time.empty() && time.back() == 'Z')
	{
		time.pop_back();
	}

	const size_t firstColon = time.find(':');
	if (firstColon == std::string::npos)
	{
		return isoTimestamp;
	}

	const size_t secondColon = time.find(':', firstColon + 1);
	const std::string minutes = time.substr(firstColon + 1, secondColon == std::string::npos ? std::string::npos : secondColon - firstColon - 1);
	return isoTimestamp.substr(0, separator) + " at " + time.substr(0, firstColon) + ":" + minutes;
}
