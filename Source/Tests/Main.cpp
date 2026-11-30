#include <cstdint>
#include <filesystem>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

#include <lodepng.h>

#include "Dithering.h"
#include "Median.h"
#include "Minify.h"
#include "Utility.h"

static int failures = 0;

static void check(bool condition, const char* description)
{
	if (!condition)
	{
		std::cerr << "FAIL: " << description << "\n";
		failures++;
	}
}

// Encodes with stored deflate blocks so any real optimization shrinks the file.
static std::vector<uint8_t> encodeUncompressed(const Image& image)
{
	lodepng::State state;
	state.encoder.auto_convert = 0;
	state.encoder.zlibsettings.btype = 0;
	std::vector<uint8_t> png;
	lodepng::encode(png, image.pixels, static_cast<unsigned>(image.width), static_cast<unsigned>(image.height), state);
	return png;
}

static Image makeImage(int width, int height)
{
	Image image = {width, height, std::vector<uint8_t>(static_cast<size_t>(width) * height * 4)};
	for (int y = 0; y < height; y++)
	{
		for (int x = 0; x < width; x++)
		{
			uint8_t* pixel = image.at(x, y);
			pixel[0] = static_cast<uint8_t>(x * 4);
			pixel[1] = static_cast<uint8_t>(y * 4);
			pixel[2] = static_cast<uint8_t>((x * y) % 256);
			pixel[3] = 255;
		}
	}

	return image;
}

int main()
{
	int byte = 0;
	check(parseByte("40", byte) && byte == 40, "byte parsed");
	check(parseByte("+7", byte) && byte == 7, "byte with plus parsed");
	check(!parseByte("256", byte) && !parseByte("4a", byte) && !parseByte("", byte) && !parseByte("-1", byte), "invalid bytes rejected");

	double number = 0.0;
	check(parseDouble("1.5", number) && number == 1.5, "double parsed");
	check(!parseDouble(" 1", number) && !parseDouble("1x", number), "invalid doubles rejected");

	check(formatTimestamp("2026-02-06T20:15:30Z") == "2026-02-06 at 20:15", "timestamp formatted");
	check(formatTimestamp("garbage") == "garbage", "unknown timestamp unchanged");

	check(parseDitheringMode("Floyd-Steinberg") == DitheringMode::FloydSteinberg, "dithering alias parsed");
	check(!parseDitheringMode("bogus"), "invalid dithering rejected");

	check(isPngFile("a/B.PNG") && !isPngFile("a/b.jpg") && !isPngFile(".png"), "png extension detected");

	// The marker survives a round trip and keeps the CRC valid.
	const Image small = makeImage(2, 2);
	const std::vector<uint8_t> plain = encodeUncompressed(small);
	check(!readMinificationInfo(plain), "plain png has no marker");
	const std::vector<uint8_t> marked = addMinificationMarker(plain, false, 55, DitheringMode::Ordered, 61.27);
	const std::optional<MinificationInfo> info = readMinificationInfo(marked);
	check(info && info->quality == 55 && info->ditheringMode == DitheringMode::Ordered && !info->lossless && info->reductionPct == 61.3 && info->timestamp, "marker round trip");
	std::vector<uint8_t> decoded;
	unsigned width = 0;
	unsigned height = 0;
	check(lodepng::decode(decoded, width, height, marked) == 0 && decoded == small.pixels, "marked png decodes");

	// Median cut keeps an image that already fits the palette. It samples every 4th pixel, so the left half differs.
	Image twoColors = {8, 8, std::vector<uint8_t>(8 * 8 * 4, 255)};
	for (int y = 0; y < 8; y++)
	{
		for (int x = 0; x < 4; x++)
		{
			twoColors.at(x, y)[0] = 0;
			twoColors.at(x, y)[1] = 0;
		}
	}

	check(quantizeImageWithMedian(twoColors, 128).pixels == twoColors.pixels, "median cut keeps two colors");
	twoColors.at(1, 1)[3] = 128;
	twoColors.at(6, 6)[3] = 0;
	const Image translucent = quantizeImageWithMedian(twoColors, 128);
	check(translucent.at(1, 1)[3] == 128 && translucent.at(6, 6)[3] == 0 && translucent.at(0, 0)[3] == 255, "median cut keeps alpha");

	const Image flat = {16, 16, std::vector<uint8_t>(16 * 16 * 4, 128)};
	check(recommendDitheringMode(flat) == DitheringMode::None, "flat image needs no dithering");

	// End to end: lossy shrinks and marks the file, lossless keeps every pixel.
	const std::filesystem::path directory = std::filesystem::temp_directory_path() / "MiniPNGTests";
	std::filesystem::create_directories(directory);
	const std::filesystem::path lossyFile = directory / "Lossy.png";
	const std::filesystem::path losslessFile = directory / "Lossless.png";
	const Image gradient = makeImage(64, 64);
	writeFile(lossyFile, encodeUncompressed(gradient));
	writeFile(losslessFile, encodeUncompressed(gradient));

	const ProcessingResult lossy = minifyPng(lossyFile, false, 40, DitheringMode::FloydSteinberg, 1.0f, true, false);
	check(!lossy.previous && lossy.newSize < lossy.originalSize, "lossy run shrinks the file");
	const ProcessingResult again = minifyPng(lossyFile, false, 40, DitheringMode::FloydSteinberg, 0.0f, false, false);
	check(again.previous && again.previous->quality == 40 && again.previous->ditheringMode == DitheringMode::FloydSteinberg && again.newSize == again.originalSize, "second run skips the marked file");
	check(!minifyPng(lossyFile, false, 40, DitheringMode::Auto, 0.0f, false, true).previous, "force ignores the marker");

	const ProcessingResult lossless = minifyPng(losslessFile, true, 40, DitheringMode::FloydSteinberg, 0.0f, false, false);
	std::vector<uint8_t> losslessBytes;
	readFile(losslessFile, losslessBytes);
	decoded.clear();
	check(lossless.newSize < lossless.originalSize && lodepng::decode(decoded, width, height, losslessBytes) == 0 && decoded == gradient.pixels, "lossless run keeps pixels");

	std::filesystem::remove_all(directory);

	if (failures > 0)
	{
		std::cerr << failures << " test(s) failed.\n";
		return 1;
	}

	std::cout << "All tests passed.\n";
	return 0;
}
