#pragma once

#include <string>
#include <vector>

namespace FontCatalog
{
	struct Option
	{
		std::string face;
		std::string label;
		std::string family;
		unsigned style{};  // 1 — полужирный, 2 — курсив.
	};

	struct Catalog
	{
		std::vector<Option> options;
		std::vector<std::string> libraries;
	};

	Catalog Read();
}
