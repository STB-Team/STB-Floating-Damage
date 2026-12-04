#include "SwfFontSample.h"

#include <RE/B/BSResourceNiBinaryStream.h>
#include <zlib.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <span>
#include <string>

namespace SwfFontSample
{
	namespace
	{
		using Bytes = std::span<const std::uint8_t>;
		constexpr unsigned kDefineFont2 = 48;
		constexpr unsigned kDefineFont3 = 75;
		constexpr std::uint32_t kMaxSwfSize = 64 * 1024 * 1024;
		constexpr std::size_t kMaxEdges = 64 * 1024;

		std::uint32_t LittleEndian(Bytes bytes, std::size_t offset, unsigned width)
		{
			std::uint32_t value = 0;
			for (unsigned i = 0; i < width; ++i)
				value |= static_cast<std::uint32_t>(bytes[offset + i]) << (8 * i);
			return value;
		}

		std::int32_t SignExtend(std::uint32_t value, unsigned width)
		{
			if (width == 0)
				return 0;
			const auto sign = 1u << (width - 1);
			return static_cast<std::int32_t>(value ^ sign) - static_cast<std::int32_t>(sign);
		}

		// Последний байт буфера позволяет отличить точный размер тела от заниженного FileLength.
		bool InflateBody(RE::BSResourceNiBinaryStream& file, std::uint32_t remaining, std::span<std::uint8_t> output)
		{
			z_stream stream{};
			if (inflateInit(&stream) != Z_OK)
				return false;

			stream.next_out = output.data();
			stream.avail_out = static_cast<uInt>(output.size());
			std::array<std::uint8_t, 16 * 1024> input;
			bool ok = false;
			for (;;) {
				if (stream.avail_in == 0 && remaining != 0) {
					const auto count = std::min(remaining, static_cast<std::uint32_t>(input.size()));
					if (!file.read(input.data(), count))
						break;
					remaining -= count;
					stream.next_in = input.data();
					stream.avail_in = count;
				}

				const int status = inflate(&stream, Z_NO_FLUSH);
				if (status == Z_STREAM_END) {
					ok = remaining == 0 && stream.avail_in == 0 && stream.avail_out == 1;
					break;
				}
				if (status != Z_OK || stream.avail_out == 0)
					break;
			}
			inflateEnd(&stream);
			return ok;
		}

		bool SkipRectangle(Bytes& bytes)
		{
			if (bytes.empty())
				return false;
			const std::size_t length = (5 + 4 * (bytes.front() >> 3) + 7) / 8;
			if (length > bytes.size())
				return false;
			bytes = bytes.subspan(length);
			return true;
		}

		class BitReader
		{
		public:
			explicit BitReader(Bytes bytes) : _bytes(bytes) {}

			std::uint32_t Read(unsigned width)
			{
				if (width > _bytes.size() * 8 - _position) {
					_ok = false;
					return 0;
				}
				std::uint32_t value = 0;
				while (width != 0) {
					const auto available = 8 - static_cast<unsigned>(_position % 8);
					const auto count = std::min(width, available);
					const auto byte = _bytes[_position / 8];
					value = (value << count) | ((byte >> (available - count)) & ((1u << count) - 1));
					_position += count;
					width -= count;
				}
				return value;
			}

			std::int32_t Signed(unsigned width) { return SignExtend(Read(width), width); }
			bool Good() const { return _ok; }
			bool AtEnd() const { return (_position + 7) / 8 == _bytes.size(); }

		private:
			Bytes _bytes;
			std::size_t _position = 0;
			bool _ok = true;
		};

		struct Point
		{
			float x, y;
		};

		bool AppendGlyph(Bytes shape, float scale, std::int32_t pen, std::vector<Edge>& edges)
		{
			BitReader bits(shape);
			const auto fillWidth = bits.Read(4);
			const auto lineWidth = bits.Read(4);
			unsigned fill0 = 0;
			unsigned fill1 = 0;
			std::int64_t x = 0;
			std::int64_t y = 0;
			const auto point = [=](std::int64_t px, std::int64_t py) {
				return Point{ static_cast<float>(px + pen) * scale, static_cast<float>(py) * scale };
			};
			const auto emit = [&](Point a, Point b) {
				if (a.x == b.x && a.y == b.y)
					return;
				if (fill1 != 0)
					std::swap(a, b);
				edges.push_back({ a.x, a.y, b.x, b.y });
			};
			while (bits.Good()) {
				if (bits.Read(1) == 0) {
					const auto flags = bits.Read(5);
					if (flags == 0)
						return bits.Good() && bits.AtEnd();
					if (flags & 0x10)  // В контурах шрифтов нет таблиц новых стилей.
						return false;
					if (flags & 0x01) {
						const auto width = bits.Read(5);
						x = bits.Signed(width);
						y = bits.Signed(width);
					}
					if (flags & 0x02)
						fill0 = bits.Read(fillWidth);
					if (flags & 0x04)
						fill1 = bits.Read(fillWidth);
					if ((flags & 0x08) && bits.Read(lineWidth) != 0)
						return false;
					if (fill0 > 1 || fill1 > 1)
						return false;
					continue;
				}

				const bool straight = bits.Read(1) != 0;
				const auto width = bits.Read(4) + 2;
				std::int32_t dx = 0, dy = 0, ax = 0, ay = 0;
				if (straight) {
					if (bits.Read(1) != 0) {
						dx = bits.Signed(width);
						dy = bits.Signed(width);
					} else if (bits.Read(1) != 0) {
						dy = bits.Signed(width);
					} else {
						dx = bits.Signed(width);
					}
				} else {
					dx = bits.Signed(width);
					dy = bits.Signed(width);
					ax = bits.Signed(width);
					ay = bits.Signed(width);
				}
				if (!bits.Good())
					return false;

				const auto nextX = x + dx + ax;
				const auto nextY = y + dy + ay;
				if (fill0 != fill1) {
					unsigned segments = 1;
					float qx = 0.0f, qy = 0.0f;
					if (!straight) {
						qx = static_cast<float>(ax - dx) * scale;
						qy = static_cast<float>(ay - dy) * scale;
						// Для n отрезков отклонение параболы от хорд не больше (|qx| + |qy|) / (4 n²).
						const float errorRatio = (std::abs(qx) + std::abs(qy)) * 512.0f;  // Допуск 1/2048 em.
						if (errorRatio > 1.0f)
							segments = static_cast<unsigned>(std::ceil(std::sqrt(errorRatio)));
					}
					if (segments > kMaxEdges - edges.size())
						return false;
					const Point start = point(x, y);
					Point last = start;
					if (segments > 1) {
						const float step = 1.0f / static_cast<float>(segments);
						const float cx = static_cast<float>(dx) * (2.0f * scale);
						const float cy = static_cast<float>(dy) * (2.0f * scale);
						for (unsigned i = 1; i < segments; ++i) {
							const float t = step * static_cast<float>(i);
							const Point next{ start.x + t * (cx + t * qx), start.y + t * (cy + t * qy) };
							emit(last, next);
							last = next;
						}
					}
					emit(last, point(nextX, nextY));
				}
				x = nextX;
				y = nextY;
			}
			return false;
		}

		// true также означает, что тег корректен, но не содержит запрошенного шрифта или знаков.
		bool ReadFont(Bytes font, unsigned tag, std::string_view family, unsigned style, std::string_view sample, std::vector<Edge>& edges)
		{
			if (font.size() < 5)
				return false;
			const auto flags = font[2];
			const std::size_t nameSize = font[4];
			if (font.size() < 7 + nameSize)
				return false;
			std::string_view name(reinterpret_cast<const char*>(font.data() + 5), nameSize);
			while (!name.empty() && name.back() == '\0')
				name.remove_suffix(1);
			const auto fold = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : c; };
			if (!std::ranges::equal(name, family, {}, fold, fold) || ((flags ^ style) & 3) != 0)
				return true;

			const std::size_t count = LittleEndian(font, 5 + nameSize, 2);
			if (count == 0 || (flags & 0x80) == 0)
				return true;
			const auto tables = font.subspan(7 + nameSize);
			const unsigned offsetWidth = (flags & 0x08) ? 4 : 2;
			const unsigned codeWidth = (flags & 0x04) ? 2 : 1;
			const auto offsetsSize = (count + 1) * offsetWidth;
			if (offsetsSize > tables.size() || (tag == kDefineFont3 && codeWidth != 2))
				return false;

			// Смещения глифов и CodeTableOffset отсчитываются от начала OffsetTable.
			const auto codeOffset = LittleEndian(tables, count * offsetWidth, offsetWidth);
			if (codeOffset > tables.size() || LittleEndian(tables, 0, offsetWidth) != offsetsSize)
				return false;
			std::size_t previous = offsetsSize;
			for (std::size_t i = 1; i <= count; ++i) {
				const auto offset = LittleEndian(tables, i * offsetWidth, offsetWidth);
				if (offset < previous + 2 || offset > codeOffset)
					return false;
				previous = offset;
			}

			const auto codeAndLayout = tables.subspan(codeOffset);
			const auto layoutOffset = count * codeWidth;
			constexpr std::size_t metricsSize = 6;  // Ascent, Descent, Leading.
			const auto boundsOffset = layoutOffset + metricsSize + count * 2;
			if (boundsOffset > codeAndLayout.size())
				return false;
			std::array<std::size_t, 128> glyphs;
			glyphs.fill(count);
			for (std::size_t i = 0; i < count; ++i) {
				const auto code = LittleEndian(codeAndLayout, i * codeWidth, codeWidth);
				if (code < glyphs.size() && glyphs[code] == count)
					glyphs[code] = i;
			}
			for (const unsigned char code : sample)
				if (glyphs[code] == count)
					return true;

			auto bounds = codeAndLayout.subspan(boundsOffset);
			for (std::size_t i = 0; i < count; ++i) {
				if (!SkipRectangle(bounds))
					return false;
			}
			if (bounds.size() < 2)
				return false;
			const auto kerningCount = LittleEndian(bounds, 0, 2);
			const auto kerning = bounds.subspan(2);
			const auto recordSize = 2 * codeWidth + 2;
			if (kerning.size() != kerningCount * recordSize)
				return false;

			const auto shape = [&](std::size_t i) {
				const auto start = LittleEndian(tables, i * offsetWidth, offsetWidth);
				const auto end = LittleEndian(tables, (i + 1) * offsetWidth, offsetWidth);
				return tables.subspan(start, end - start);
			};
			const float scale = tag == kDefineFont3 ? 1.0f / 20480.0f : 1.0f / 1024.0f;
			std::int32_t pen = 0;
			unsigned char previousCode = 0;
			for (const unsigned char code : sample) {
				if (previousCode) {
					for (std::size_t i = 0; i < kerning.size(); i += recordSize) {
						if (LittleEndian(kerning, i, codeWidth) == previousCode && LittleEndian(kerning, i + codeWidth, codeWidth) == code) {
							pen += SignExtend(LittleEndian(kerning, i + 2 * codeWidth, 2), 16);
							break;
						}
					}
				}
				const auto glyph = glyphs[code];
				const auto edgeCount = edges.size();
				if (!AppendGlyph(shape(glyph), scale, pen, edges))
					return false;
				if (edges.size() == edgeCount && code != ' ') {
					edges.clear();
					return true;
				}
				pen += SignExtend(LittleEndian(codeAndLayout, layoutOffset + metricsSize + 2 * glyph, 2), 16);
				previousCode = code;
			}
			return true;
		}
	}

	std::vector<Edge> Read(std::string_view library, std::string_view family, unsigned style, std::string_view sample)
	{
		if (library.empty() || family.empty() || sample.empty() || sample.size() > 128 ||
		    std::ranges::any_of(sample, [](unsigned char c) { return c < 32 || c > 126; }))
			return {};
		RE::BSResourceNiBinaryStream file{ std::string(library) };
		std::array<std::uint8_t, 8> header;
		if (!file.good())
			return {};
		const auto fileSize = file.stream->totalSize;
		if (fileSize < header.size() || fileSize > kMaxSwfSize || !file.read(header.data(), static_cast<std::uint32_t>(header.size())))
			return {};
		if ((header[0] != 'F' && header[0] != 'C') || header[1] != 'W' || header[2] != 'S')
			return {};
		const auto swfSize = LittleEndian(header, 4, 4);
		const bool compressed = header[0] == 'C';
		if (swfSize <= header.size() || swfSize > kMaxSwfSize || (!compressed && swfSize != fileSize))
			return {};
		const auto bodySize = swfSize - static_cast<std::uint32_t>(header.size());
		const auto storageSize = bodySize + (compressed ? 1 : 0);
		const auto storage = std::make_unique_for_overwrite<std::uint8_t[]>(storageSize);
		if (compressed ? !InflateBody(file, fileSize - static_cast<std::uint32_t>(header.size()), { storage.get(), storageSize }) :
		                 !file.read(storage.get(), bodySize))
			return {};

		Bytes bytes{ storage.get(), bodySize };
		if (!SkipRectangle(bytes) || bytes.size() < 4)
			return {};
		bytes = bytes.subspan(4);  // FrameRate и FrameCount.
		std::vector<Edge> edges;
		while (bytes.size() >= 2) {
			const auto record = LittleEndian(bytes, 0, 2);
			const auto tag = record >> 6;
			auto length = record & 0x3F;
			bytes = bytes.subspan(2);
			if (length == 0x3F) {
				if (bytes.size() < 4)
					return {};
				length = LittleEndian(bytes, 0, 4);
				bytes = bytes.subspan(4);
			}
			if (tag == 0) {
				if (length != 0 || !bytes.empty())
					return {};
				return edges;
			}
			if (length > bytes.size())
				return {};
			if (edges.empty() && (tag == kDefineFont2 || tag == kDefineFont3) &&
			    !ReadFont(bytes.first(length), tag, family, style, sample, edges))
				return {};
			bytes = bytes.subspan(length);
		}
		return {};
	}
}
