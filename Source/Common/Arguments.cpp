#include "Arguments.h"

#include <cstdlib>
#include <iostream>
#include <stdexcept>

#include "Minify.h"
#include "Utility.h"

static const char* PROGRAM_NAME = "minipng";
static const char* PROGRAM_VERSION = "1.0.0";
static const char* PROGRAM_AUTHOR = "Pantelis Andrianakis";
static const char* PROGRAM_ABOUT = "Minify PNG files with imperceptible quality loss.";

static void printHelp()
{
	std::cout << PROGRAM_ABOUT << " - " << PROGRAM_VERSION << "\n";
	std::cout << "By " << PROGRAM_AUTHOR << "\n";
	std::cout << "\nUSAGE:\n";
	std::cout << "    minipng [OPTIONS] [FILES...]\n";
	std::cout << "\nOPTIONS:\n";
	std::cout << "  INPUT/OUTPUT:\n";
	std::cout << "    -D, --dir <DIR>              Directory to scan for PNG files\n";
	std::cout << "    -i, --inplace                Process files in-place (default)\n";
	std::cout << "\n";
	std::cout << "  OPERATION MODE:\n";
	std::cout << "    -L, --lossless               Use lossless compression only\n";
	std::cout << "    -F, --force                  Force re-minification of already-minified files\n";
	std::cout << "    -S, --skip                   Skip already-minified files\n";
	std::cout << "\n";
	std::cout << "  IMAGE QUALITY:\n";
	std::cout << "    -q, --quality <QUALITY>      Quality level (1-100, default: 40)\n";
	std::cout << "    -d, --dithering <MODE>       Dithering mode (auto, none, ordered, floyd, median)\n";
	std::cout << "\n";
	std::cout << "  ADVANCED PROCESSING:\n";
	std::cout << "    -s, --smooth <RADIUS>        Pre-quantization smoothing radius (0.0-5.0)\n";
	std::cout << "    -N, --denoise                Apply post-processing denoising\n";
	std::cout << "\n";
	std::cout << "  GENERAL:\n";
	std::cout << "    -h, --help                   Show help information\n";
	std::cout << "    -V, --version                Display version information\n";
}

Arguments parseArguments(int argc, char** argv)
{
	Arguments arguments = {{}, std::nullopt, true, false, false, false, 40, "floyd", 0.0f, false};
	for (int i = 1; i < argc; i++)
	{
		const std::string argument = argv[i];
		const bool hasValue = i + 1 < argc;
		const bool takesValue = argument == "--dir" || argument == "-D" || argument == "--quality" || argument == "-q" || argument == "--dithering" || argument == "-d" || argument == "-m" || argument == "--smooth" || argument == "-s" || argument == "-r";
		if (takesValue && !hasValue)
		{
			throw std::runtime_error("Missing value for " + argument + " argument");
		}

		if (argument == "--dir" || argument == "-D")
		{
			arguments.directory = std::filesystem::path(argv[++i]);
		}
		else if (argument == "--inplace" || argument == "-i")
		{
			arguments.inplace = true;
		}
		else if (argument == "--lossless" || argument == "-L")
		{
			arguments.lossless = true;
		}
		else if (argument == "--force" || argument == "-F")
		{
			arguments.force = true;
		}
		else if (argument == "--skip" || argument == "-S")
		{
			arguments.skip = true;
		}
		else if (argument == "--quality" || argument == "-q")
		{
			if (!parseByte(argv[++i], arguments.quality))
			{
				throw std::runtime_error("Invalid quality value: must be an integer between 1 and 100");
			}
		}
		else if (argument == "--dithering" || argument == "-d" || argument == "-m") // The -m alias is kept for backward compatibility.
		{
			arguments.dithering = argv[++i];
		}
		else if (argument == "--smooth" || argument == "-s" || argument == "-r") // The -r alias is kept for backward compatibility.
		{
			double smooth = 0.0;
			if (!parseDouble(argv[++i], smooth))
			{
				throw std::runtime_error("Invalid smooth value: must be a number between 0.0 and 5.0");
			}

			arguments.smooth = static_cast<float>(smooth);
		}
		else if (argument == "--denoise" || argument == "-N")
		{
			arguments.denoise = true;
		}
		else if (argument == "--help" || argument == "-h")
		{
			printHelp();
			std::exit(0);
		}
		else if (argument == "--version" || argument == "-V")
		{
			std::cout << PROGRAM_NAME << " " << PROGRAM_VERSION << "\n";
			std::exit(0);
		}
		else if (argument.empty() || argument[0] != '-')
		{
			arguments.files.push_back(std::filesystem::path(argument));
		}
		else
		{
			throw std::runtime_error("Unknown option: " + argument);
		}
	}

	return arguments;
}

void validateArguments(const Arguments& arguments)
{
	if (arguments.quality == 0 || arguments.quality > 100)
	{
		throw std::runtime_error("Quality must be between 1 and 100");
	}

	if (arguments.smooth < 0.0f || arguments.smooth > 5.0f)
	{
		throw std::runtime_error("Smooth radius must be between 0.0 and 5.0");
	}

	if (arguments.force && arguments.skip)
	{
		throw std::runtime_error("Cannot use --force and --skip together");
	}

	if (!parseDitheringMode(arguments.dithering))
	{
		throw std::runtime_error("Invalid dithering mode. Use: auto, none, ordered, floyd, or median");
	}

	for (const std::filesystem::path& file : arguments.files)
	{
		std::error_code error;
		if (!std::filesystem::is_regular_file(file, error) || !isPngFile(file))
		{
			throw std::runtime_error("Input '" + file.u8string() + "' is not a PNG file.");
		}
	}
}

bool isExplicitlySet(int argc, char** argv, const std::string& option)
{
	for (int i = 0; i < argc; i++)
	{
		if (option == argv[i])
		{
			return true;
		}
	}

	return false;
}
