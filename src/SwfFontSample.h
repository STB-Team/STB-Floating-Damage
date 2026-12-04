#pragma once

#include <string_view>
#include <vector>

namespace SwfFontSample
{
	struct Edge
	{
		float x0, y0, x1, y1;
	};

	// Контуры ASCII-строки в em, ось Y направлена вниз. Пусто, если нет полной маски.
	std::vector<Edge> Read(std::string_view library, std::string_view family, unsigned style, std::string_view sample);
}
