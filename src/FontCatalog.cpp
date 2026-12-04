#include "PCH.h"
#include "FontCatalog.h"

#include <algorithm>
#include <array>
#include <string_view>
#include <utility>

namespace FontCatalog
{
	namespace
	{
		constexpr auto kDefaultConfig = "Interface\\fontconfig.txt";
		constexpr std::string_view kSpace = " \t\r\n\f\v";
		constexpr std::array<std::pair<std::string_view, const char*>, 9> kLocalizedConfigs{{
			{ "english", "Interface\\fontconfig_en.txt" },
			{ "russian", "Interface\\fontconfig_ru.txt" },
			{ "german", "Interface\\fontconfig_de.txt" },
			{ "french", "Interface\\fontconfig_fr.txt" },
			{ "italian", "Interface\\fontconfig_it.txt" },
			{ "spanish", "Interface\\fontconfig_es.txt" },
			{ "polish", "Interface\\fontconfig_pl.txt" },
			{ "japanese", "Interface\\fontconfig_ja.txt" },
			{ "chinese", "Interface\\fontconfig_cn.txt" },
		}};

		char AsciiLower(char ch)
		{
			return ch >= 'A' && ch <= 'Z' ? static_cast<char>(ch + ('a' - 'A')) : ch;
		}

		bool AsciiSame(char left, char right)
		{
			return AsciiLower(left) == AsciiLower(right);
		}

		bool AsciiEqual(std::string_view left, std::string_view right)
		{
			return std::ranges::equal(left, right, AsciiSame);
		}

		void SkipSpace(std::string_view& row)
		{
			row.remove_prefix(std::min(row.find_first_not_of(kSpace), row.size()));
		}

		std::string_view Word(std::string_view& row)
		{
			SkipSpace(row);
			const auto word = row.substr(0, row.find_first_of(" \t\r\n\f\v/;#"));
			row.remove_prefix(word.size());
			return word;
		}

		std::string_view Quoted(std::string_view& row)
		{
			SkipSpace(row);
			if (!row.starts_with('"'))
				return {};
			const auto end = row.find('"', 1);
			if (end == row.npos)
				return {};
			const auto value = row.substr(1, end - 1);
			row.remove_prefix(end + 1);
			return value;
		}

		unsigned MapStyle(std::string_view row)
		{
			unsigned style = 0;
			for (auto word = Word(row); !word.empty(); word = Word(row)) {
				if (AsciiEqual(word, "Bold"))
					style |= 1;
				else if (AsciiEqual(word, "Italic"))
					style |= 2;
				else if (AsciiEqual(word, "BoldItalic") || AsciiEqual(word, "ItalicBold"))
					style |= 3;
				else
					break;
			}
			return style;
		}

		bool IsSymbolFont(std::string_view name)
		{
			// Рунические и символьные шрифты: цифр в них нет.
			constexpr std::array<std::string_view, 9> symbols{ "dragon", "daedric", "dwemer", "falmer", "mage", "symbol",
				"unreadable", "controller", "gaelic" };
			return std::ranges::any_of(symbols, [&](auto symbol) { return !std::ranges::search(name, symbol, AsciiSame).empty(); });
		}

		void ParseLine(std::string_view row, Catalog& catalog)
		{
			const auto directive = Word(row);
			if (AsciiEqual(directive, "fontlib")) {
				const auto path = Quoted(row);
				if (!path.empty() && std::ranges::none_of(catalog.libraries, [&](const auto& library) { return AsciiEqual(library, path); }))
					catalog.libraries.emplace_back(path);
				return;
			}
			if (!AsciiEqual(directive, "map"))
				return;

			const auto face = Quoted(row);
			SkipSpace(row);
			if (!face.starts_with('$') || !row.starts_with('='))
				return;
			row.remove_prefix(1);
			const auto family = Quoted(row);
			if (family.empty() || IsSymbolFont(face) || IsSymbolFont(family))
				return;

			std::string label;
			label.reserve(face.size() + 3 + family.size());
			label.append(face).append(" - ").append(family);
			catalog.options.push_back({ std::string(face), std::move(label), std::string(family), MapStyle(row) });
		}

		bool ReadConfig(const char* path, Catalog& catalog)
		{
			// Поток ресурсов учитывает BSA и свободные файлы, в том числе из MO2.
			RE::BSResourceNiBinaryStream config{ path };
			if (!config.good())
				return false;

			bool first = true;
			for (std::string line; std::getline(config, line, '\n');) {
				std::string_view row = line;
				if (first && row.starts_with("\xEF\xBB\xBF"))
					row.remove_prefix(3);
				first = false;
				ParseLine(row, catalog);
			}
			return true;
		}

		const char* IniString(const char* key)
		{
			const auto* setting = RE::GetINISetting(key);
			return setting ? setting->GetString() : nullptr;
		}
	}

	Catalog Read()
	{
		Catalog catalog;
		const auto* configured = IniString("sFontConfigFile:Fonts");
		if (configured && *configured && ReadConfig(configured, catalog))
			return catalog;

		const auto* language = IniString("sLanguage:General");
		const auto localized = std::ranges::find_if(kLocalizedConfigs, [&](const auto& entry) {
			return AsciiEqual(entry.first, language ? language : "english");
		});
		if (localized != kLocalizedConfigs.end() && (!configured || !AsciiEqual(configured, localized->second)) &&
			ReadConfig(localized->second, catalog))
			return catalog;

		if (!configured || !AsciiEqual(configured, kDefaultConfig))
			ReadConfig(kDefaultConfig, catalog);
		return catalog;
	}
}
