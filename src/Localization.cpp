#include "PCH.h"
#include "Localization.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <map>

namespace Localization
{
	namespace
	{
		std::map<std::string, std::string, std::less<>> strings;

		std::string GameLanguage()
		{
			if (const auto* setting = RE::GetINISetting("sLanguage:General")) {
				if (const auto* value = setting->GetString(); value && *value) {
					std::string language(value);
					std::ranges::transform(language, language.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
					if (std::ranges::all_of(language, [](char c) { return (c >= 'a' && c <= 'z') || c == '-' || c == '_'; }))
						return language;
				}
			}
			return "english";
		}

		void ReadDictionary(std::string_view language)
		{
			std::ifstream file(std::format("Data/Interface/STB_FloatingDamage_{}.txt", language), std::ios::binary);
			if (!file) return;

			bool first = true;
			for (std::string line; std::getline(file, line);) {
				std::string_view row = line;
				if (first && row.starts_with("\xEF\xBB\xBF")) row.remove_prefix(3);
				first = false;
				if (row.ends_with('\r')) row.remove_suffix(1);
				if (row.empty() || row.front() == '#') continue;
				const auto tab = row.find('\t');
				if (tab == 0 || tab == row.npos || tab + 1 == row.size()) continue;
				strings.insert_or_assign(std::string(row.substr(0, tab)), std::string(row.substr(tab + 1)));
			}
		}
	}

	void Load()
	{
		const auto language = GameLanguage();
		ReadDictionary("english");
		if (language != "english") ReadDictionary(language);
		logger::info("Floating Damage localization: language {}, {} translations (English fallback)", language, strings.size());
	}

	const char* Text(const char* english)
	{
		const auto it = strings.find(english);
		return it == strings.end() ? english : it->second.c_str();
	}

	const char* BlockTagText(const std::string& text)
	{
		// В старых заводских пресетах метка хранилась по-русски.
		return text == "Block" || text == "Блок" ? Text("Block") : text.c_str();
	}
}
