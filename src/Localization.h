#pragma once

#include <string>

namespace Localization
{
	// Загружается один раз на kDataLoaded до регистрации меню.
	void Load();
	// При отсутствии перевода возвращает исходную английскую строку.
	[[nodiscard]] const char* Text(const char* english);
	[[nodiscard]] const char* BlockTagText(const std::string& text);
}
