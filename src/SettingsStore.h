#pragma once

#include "SettingsFields.h"
#include "vendor/SimpleIni.hpp"

#include <charconv>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <span>
#include <optional>

#include <Windows.h>
extern "C" IMAGE_DOS_HEADER __ImageBase;

namespace Settings::Store
{
	using Fields::FloatingDamageSettings;
	inline constexpr auto configPath = "Data/SKSE/Plugins/STBFloatingDamage.ini";
	inline constexpr auto presetsPath = "Data/SKSE/Plugins/STBFloatingDamagePresets.ini";
	inline constexpr auto configSection = "FloatingDamage";
	inline constexpr auto defaultsSection = "Defaults";

	enum class Result { Ok, Missing, Error };
	inline Result Open(const char* path, CSimpleIniA& file)
	{
		file.Reset();
		file.SetUnicode();
		if (file.LoadFile(path) >= 0) return Result::Ok;
		std::error_code ec;
		if (!std::filesystem::exists(path, ec) && !ec) return Result::Missing;
		logger::warn("Floating Damage: cannot read {}", path);
		return Result::Error;
	}

	inline bool Commit(const char* path, const CSimpleIniA& file)
	{
		// Fully write a sibling before replacing the last usable configuration.
		std::string bytes;
		if (file.Save(bytes, false) < 0) return false;
		const auto tmp = std::filesystem::path(path).concat(".tmp");
		std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
		out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
		out.close();
		if (out && ::MoveFileExW(tmp.c_str(), std::filesystem::path(path).c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
		logger::warn("Floating Damage: cannot save {}", path);
		std::error_code ec;
		std::filesystem::remove(tmp, ec);
		return false;
	}

	inline bool IsIconName(std::string_view value)
	{
		return value.empty() || (value.size() >= 5 && value.size() < 256 && value.find_first_of("/\\:\r\n") == value.npos &&
			_stricmp(value.data() + value.size() - 4, ".dds") == 0);
	}

	template <bool writing>
	struct Transfer
	{
		CSimpleIniA& file;
		const char* section;
		std::string prefixed;
		std::size_t prefixSize{};
		bool valid{ true };
		static bool Group(Fields::Page) { return true; }
		static void Divider() {}
		static bool When(bool) { return true; }
		static void Heading(const char*) {}
		static void Note(const char*) {}
		bool Kind(std::size_t i) { prefixed = Fields::FloatingDamageKindIds[i]; prefixed += '_'; prefixSize = prefixed.size(); return true; }
		void EndKind() { prefixSize = 0; }
		const char* Key(const char* key) { if (!prefixSize) return key; prefixed.resize(prefixSize); prefixed += key; return prefixed.c_str(); }
		std::string_view Get(const char* key) { return file.GetValue(section, Key(key), ""); }
		void Put(const char* key, const char* value) { valid &= file.SetValue(section, Key(key), value) >= 0; }
		void Bool(const char* key, const char*, bool& value)
		{
			if constexpr (writing) Put(key, value ? "true" : "false");
			else value = file.GetBoolValue(section, Key(key), value);
		}
		template <class T>
		void Number(const char* key, T& value, T min, T max)
		{
			if constexpr (writing) {
				char buf[48];
				const auto res = std::to_chars(buf, std::end(buf) - 1, value);
				if (res.ec != std::errc{}) { valid = false; return; }
				*res.ptr = '\0'; Put(key, buf);
			} else {
				const auto text = Get(key);
				T parsed{};
				const auto res = std::from_chars(text.data(), text.data() + text.size(), parsed);
				if (res.ec == std::errc{} && res.ptr == text.data() + text.size() && std::isfinite(static_cast<double>(parsed))) value = std::clamp(parsed, min, max);
			}
		}
		void Float(const char* key, const char*, float& value, float min, float max) { Number(key, value, min, max); }
		void Choice(const char* key, const char*, int& value, std::span<const char* const> names, int first) { Number(key, value, first, first + static_cast<int>(names.size()) - 1); }
		void Color(const char* key, const char*, std::uint32_t& value)
		{
			if constexpr (writing) Put(key, std::format("{:06X}", value & 0xFFFFFFu).c_str());
			else {
				auto text = Get(key);
				if (text.starts_with('#')) text.remove_prefix(1);
				if (text.size() != 6) return;
				std::uint32_t parsed{};
				const auto res = std::from_chars(text.data(), text.data() + text.size(), parsed, 16);
				if (res.ec == std::errc{} && res.ptr == text.data() + text.size()) value = parsed;
			}
		}
		void Text(const char* key, const char*, std::string& value)
		{
			if constexpr (writing) Put(key, value.c_str());
			else if (const char* text = file.GetValue(section, Key(key), nullptr); text && std::strlen(text) < 256) value = text;
		}
		void Font(const char* key, const char* label, std::string& value) { Text(key, label, value); }
		void Icon(const char* key, const char*, std::string& value)
		{
			if constexpr (writing) Put(key, value.c_str());
			else if (const char* text = file.GetValue(section, Key(key), nullptr); text && IsIconName(text))
				value = _stricmp(text, "stb-sneak.dds") == 0 ? "stb-sneak-white.dds" : text;
		}
	};

	inline bool WriteSection(CSimpleIniA& file, const char* section, FloatingDamageSettings& s)
	{
		Transfer<true> writer{ file, section, {} };
		Fields::Visit(writer, s);
		if (writer.valid) {
			for (auto key : { "TagsRight", "TagsLeft", "TagsVAlign" }) file.Delete(section, key);
		}
		return writer.valid;
	}
	inline void ReadSection(CSimpleIniA& file, const char* section, FloatingDamageSettings& settings)
	{
		if (!file.SectionExists(section)) return;
		Transfer<false> reader{ file, section, {} };
		// Старые ключи дают начальные значения; новые поля в той же секции имеют приоритет.
		if (file.GetValue(section, "TagsRight") || file.GetValue(section, "TagsLeft")) {
			for (auto place : { &settings.BlockPlace, &settings.SneakPlace, &settings.CritPlace }) {
				const bool side = file.GetBoolValue(section, "TagsRight", *place != 0);
				const bool left = file.GetBoolValue(section, "TagsLeft", *place == 2);
				*place = side ? (left ? 2 : 1) : 0;
			}
			settings.CritVAlign = -1;
		}
		reader.Number("TagsVAlign", settings.BlockVAlign, 0, 1);
		reader.Number("TagsVAlign", settings.SneakVAlign, 0, 1);
		Fields::Visit(reader, settings);
	}

	inline bool OpenPresets(CSimpleIniA& file)
	{
		const auto result = Open(presetsPath, file);
		if (result != Result::Missing) return result == Result::Ok;
		// Только для отсутствующего файла: пустой список после удаления не восстанавливаем.
		auto module = reinterpret_cast<HMODULE>(&__ImageBase);
		auto resource = ::FindResourceW(module, MAKEINTRESOURCEW(101), MAKEINTRESOURCEW(10));
		if (!resource) return false;
		const auto* bytes = static_cast<const char*>(::LockResource(::LoadResource(module, resource)));
		return bytes && file.LoadData(bytes, ::SizeofResource(module, resource)) >= 0;
	}

	inline std::string InitialPreset(const std::vector<std::string>& names)
	{
		if (names.empty()) return {};
		CSimpleIniA config(true);
		Open(configPath, config);
		const char* preferred = config.GetValue(defaultsSection, "Preset", "STB original");
		const auto found = std::ranges::find_if(names, [&](const auto& name) { return _stricmp(name.c_str(), preferred) == 0; });
		return found == names.end() ? names.front() : *found;
	}

	inline std::vector<std::string> PresetNames()
	{
		CSimpleIniA file(true);
		if (!OpenPresets(file)) return {};
		CSimpleIniA::TNamesDepend sections;
		file.GetAllSections(sections);
		sections.sort(CSimpleIniA::Entry::LoadOrder());
		std::vector<std::string> names;
		names.reserve(sections.size());
		for (const auto& section : sections)
			if (*section.pItem) names.emplace_back(section.pItem);
		return names;
	}

	inline bool ApplyPreset(const std::string& name, FloatingDamageSettings& settings)
	{
		CSimpleIniA file(true);
		if (!OpenPresets(file) || !file.SectionExists(name.c_str())) return false;
		const bool enabled = settings.Enabled;
		ReadSection(file, name.c_str(), settings);
		settings.Enabled = enabled;
		return true;
	}

	inline bool CreatePreset(const std::string& name, FloatingDamageSettings& settings)
	{
		CSimpleIniA file(true);
		if (!OpenPresets(file) || file.SectionExists(name.c_str())) return false;
		return WriteSection(file, name.c_str(), settings) && Commit(presetsPath, file);
	}

	inline bool UpdatePreset(const std::string& name, FloatingDamageSettings& settings)
	{
		CSimpleIniA file(true);
		if (!OpenPresets(file) || !file.SectionExists(name.c_str())) return false;
		return WriteSection(file, name.c_str(), settings) && Commit(presetsPath, file);
	}

	inline bool DeletePreset(const std::string& name)
	{
		CSimpleIniA file(true);
		return OpenPresets(file) && file.Delete(name.c_str(), nullptr) && Commit(presetsPath, file);
	}

	inline bool EnsureDefaults(CSimpleIniA& file)
	{
		if (file.SectionExists(defaultsSection)) return true;
		// Совместимость со старыми INI, где секции дефолтов еще не было.
		FloatingDamageSettings baseline;
		return WriteSection(file, defaultsSection, baseline) &&
			file.SetValue(defaultsSection, "Preset", "STB original") >= 0;
	}

	inline void ReadDefaults(CSimpleIniA& file, FloatingDamageSettings& settings)
	{
		ReadSection(file, defaultsSection, settings);
		if (const auto* preset = file.GetValue(defaultsSection, "Preset"); preset && *preset &&
			!ApplyPreset(preset, settings))
			logger::warn("Floating Damage: defaults preset '{}' not found; using explicit defaults", preset);
	}

	inline void Load(FloatingDamageSettings& settings)
	{
		CSimpleIniA file(true);
		if (Open(configPath, file) == Result::Error) return;
		if (!file.SectionExists(defaultsSection) && EnsureDefaults(file))
			Commit(configPath, file);
		ReadDefaults(file, settings);
		ReadSection(file, configSection, settings);
	}

	inline bool Save(FloatingDamageSettings& settings, bool restoreDefaults)
	{
		CSimpleIniA file(true);
		if (Open(configPath, file) == Result::Error || !EnsureDefaults(file)) return false;
		std::optional<FloatingDamageSettings> restored;
		if (restoreDefaults)
			ReadDefaults(file, restored.emplace());
		auto& toSave = restored ? *restored : settings;
		if (!WriteSection(file, configSection, toSave) || !Commit(configPath, file)) return false;
		if (restored) settings = std::move(*restored);
		return true;
	}
}
