#include "PCH.h"
#include "Localization.h"
#include "Settings.h"
#include "SettingsPreview.h"
#include "SettingsStore.h"

#include <utility>

namespace Settings
{
	namespace
	{
		using namespace Menu;
		using namespace ImGuiMCP;
		FloatingDamageSettings settings;
		Assets assets;
		Preview preview;
		bool refreshPresetPreview = true;
		std::size_t selectedKind = 0;
		bool dirty = false;
		const char* status = "";
		double statusUntil = 0.0;

		bool Dropdown(const char* label, int& value, std::span<const char* const> names, int first = 0)
		{
			if (!BeginCombo(Localization::Text(label), Localization::Text(names[static_cast<std::size_t>(value - first)]))) return false;
			bool changed = false;
			for (std::size_t i = 0; i < names.size(); ++i) {
				const int next = first + static_cast<int>(i);
				if (Selectable(Localization::Text(names[i]), next == value) && next != value) { value = next; changed = true; }
			}
			EndCombo();
			return changed;
		}

		template <class DrawControl>
		void ControlRow(const char* key, const char* label, DrawControl drawControl)
		{
			ImVec2 available;
			GetContentRegionAvail(&available);
			const float start = GetCursorPosX();
			const float labelWidth = available.x * 0.48f;
			PushID(key);
			BeginGroup();
			AlignTextToFramePadding();
			PushTextWrapPos(start + labelWidth - GetFontSize() * 0.6f);
			const std::string_view text = Localization::Text(label);
			const bool splitQualifier = std::string_view(label).ends_with(" (+ right)") ||
				std::string_view(label).ends_with(" (+ up)") || std::string_view(label).ends_with(" (none = text)") ||
				std::string_view(key) == "ScreenSmoothing";
			if (const auto open = text.rfind(" ("); splitQualifier && open != text.npos && text.ends_with(')')) {
				TextUnformatted(text.data(), text.data() + open);
				TextUnformatted(text.data() + open + 1, text.data() + text.size());
			} else {
				TextUnformatted(text.data(), text.data() + text.size());
			}
			PopTextWrapPos();
			EndGroup();
			SameLine(start + labelWidth);
			drawControl(std::max(1.f, available.x - labelWidth));
			PopID();
		}

		bool LineSlider(float& value, float low, float high, float width)
		{
			const float numberWidth = std::min(width * 0.45f, GetFontSize() * 4.5f);
			const float gap = GetFontSize() * 0.55f;
			BeginGroup();
			SetNextItemWidth(std::max(1.f, width - numberWidth - gap));
			PushStyleColor(ImGuiCol_FrameBg, ImU32{ 0 });
			PushStyleColor(ImGuiCol_FrameBgHovered, ImU32{ 0 });
			PushStyleColor(ImGuiCol_FrameBgActive, ImU32{ 0 });
			PushStyleColor(ImGuiCol_Border, ImU32{ 0 });
			PushStyleColor(ImGuiCol_Text, ImU32{ 0 });
			PushStyleColor(ImGuiCol_SliderGrab, ImU32{ 0 });
			PushStyleColor(ImGuiCol_SliderGrabActive, ImU32{ 0 });
			bool changed = SliderFloat("##slider", &value, low, high, "%.2f",
				ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_NoInput);
			PopStyleColor(7);
			ImVec2 min, max;
			GetItemRectMin(&min);
			GetItemRectMax(&max);
			const float radius = std::min(GetFontSize() * 0.28f, (max.x - min.x) * 0.25f);
			const float x0 = min.x + radius + 2.f;
			const float x1 = std::max(x0, max.x - radius - 2.f);
			const float y = (min.y + max.y) * 0.5f;
			auto* draw = GetWindowDrawList();
			Draw::AddLine(draw, { x0, y }, { x1, y }, Ink(0xA8A49A, 0.7f), 2.f);
			Draw::AddCircleFilled(draw, { std::lerp(x0, x1, (value - low) / (high - low)), y }, radius,
				Ink(IsItemActive() || IsItemHovered() || IsItemFocused() ? 0xFFFFFF : 0xD8D4C9), 16);
			SameLine(0.f, gap);
			SetNextItemWidth(numberWidth);
			float typed = value;
			if (InputFloat("##value", &typed, 0.f, 0.f, "%.2f") && std::isfinite(typed)) {
				value = std::clamp(typed, low, high);
				changed = true;
			}
			EndGroup();
			return changed;
		}

		struct Form
		{
			Fields::Page page;
			bool changed = false;
			bool Group(Fields::Page group) { return group == page; }
			bool Kind(std::size_t i) { return i == selectedKind; }
			void EndKind() {}
			bool When(bool condition) { return condition; }
			void Heading(const char* heading)
			{
				ImVec2 origin, available, min, max;
				GetCursorScreenPos(&origin);
				GetContentRegionAvail(&available);
				TextUnformatted(Localization::Text(heading));
				GetItemRectMin(&min);
				GetItemRectMax(&max);
				const float left = max.x + GetFontSize() * 0.6f;
				const float right = origin.x + available.x;
				const float y = (min.y + max.y) * 0.5f;
				if (right > left)
					Draw::AddLine(GetWindowDrawList(), { left, y }, { right, y }, Ink(0xD4D4D4, 0.28f), 1.f);
			}
			void Divider()
			{
				ImVec2 origin, available;
				GetCursorScreenPos(&origin);
				GetContentRegionAvail(&available);
				Draw::AddLine(GetWindowDrawList(), origin, { origin.x + available.x, origin.y },
					Ink(0xD4D4D4, 0.28f), 1.f);
				Dummy({ 0.f, 1.f });
			}
			void Note(const char* text) { TextWrapped("%s", Localization::Text(text)); }
			void Bool(const char*, const char* label, bool& value) { changed |= Checkbox(Localization::Text(label), &value); }
			void Float(const char* key, const char* label, float& value, float low, float high)
			{
				ControlRow(key, label, [&](float width) { changed |= LineSlider(value, low, high, width); });
			}
			void Choice(const char* key, const char* label, int& value, std::span<const char* const> names, int first)
			{
				ControlRow(key, label, [&](float width) {
					SetNextItemWidth(width);
					changed |= Dropdown("##choice", value, names, first);
				});
			}
			void Color(const char* key, const char* label, std::uint32_t& value)
			{
				float rgb[]{ ((value >> 16) & 255u) / 255.f, ((value >> 8) & 255u) / 255.f, (value & 255u) / 255.f };
				ControlRow(key, label, [&](float width) {
					SetNextItemWidth(width);
					if (!ColorEdit3("##color", rgb)) return;
					const auto channel = [](float n) { return static_cast<std::uint32_t>(std::clamp(n, 0.f, 1.f) * 255.f + 0.5f); };
					value = (channel(rgb[0]) << 16) | (channel(rgb[1]) << 8) | channel(rgb[2]);
					changed = true;
				});
			}
			void Text(const char* key, const char* label, std::string& value)
			{
				char buffer[256]{};
				const std::string_view text = std::string_view(key) == "BlockTag" ? Localization::BlockTagText(value) : value.c_str();
				text.copy(buffer, sizeof(buffer) - 1);
				ControlRow(key, label, [&](float width) {
					SetNextItemWidth(width);
					if (InputText("##text", buffer, sizeof(buffer))) { value = buffer; changed = true; }
				});
			}
			void Font(const char* key, const char* label, std::string& value)
			{
				ControlRow(key, label, [&](float width) {
					SetNextItemWidth(width);
					if (!BeginCombo("##font", value.c_str())) return;
					constexpr auto fallback = "$EverywhereMediumFont";
					if (Selectable(Localization::Text("Game default"), value == fallback)) { value = fallback; changed = true; }
					for (const auto& font : assets.fonts.options) {
						if (font.face != fallback && Selectable(font.label.c_str(), value == font.face)) { value = font.face; changed = true; }
					}
					EndCombo();
				});
			}
			void Icon(const char* key, const char* label, std::string& value)
			{
				ControlRow(key, label, [&](float width) {
					const char* none = Localization::Text("None");
					const float thumb = GetTextLineHeight();
					BeginGroup();
					if (const auto texture = assets.Texture(value)) {
						Image(texture, { thumb, thumb });
						SameLine();
						width = std::max(1.f, width - thumb - GetStyle()->ItemSpacing.x);
					}
					SetNextItemWidth(width);
					if (BeginCombo("##icon", value.empty() ? none : value.c_str())) {
						if (Selectable(none, value.empty())) { value.clear(); changed = true; }
						for (const auto& icon : assets.icons) {
							if (const auto texture = assets.Texture(icon)) {
								Image(texture, { thumb, thumb });
							} else {
								Dummy({ thumb, thumb });
							}
							SameLine();
							if (Selectable(icon.c_str(), value == icon)) { value = icon; changed = true; }
						}
						EndCombo();
					}
					EndGroup();
				});
			}
		};

		// Продолжаем ряд, если переведенная подпись целиком помещается в текущую колонку.
		bool NextButton(const char* key)
		{
			const char* label = Localization::Text(key);
			ImVec2 cursor, avail, last, text;
			GetCursorScreenPos(&cursor);
			GetContentRegionAvail(&avail);
			GetItemRectMax(&last);
			CalcTextSize(&text, label, nullptr, true, -1.f);
			const auto* style = GetStyle();
			if (last.x + style->ItemSpacing.x + text.x + 2.f * style->FramePadding.x <= cursor.x + avail.x)
				SameLine();
			return Button(label);
		}

		void RenderPresetGallery(const FloatingDamageSettings& preset)
		{
			using Fields::Page;
			ImVec2 available;
			GetContentRegionAvail(&available);
			TextUnformatted(Localization::Text("Preview"));
			const int columns = std::clamp(static_cast<int>(available.x / (6.f * GetFontSize())), 1, 6);
			if (!BeginTable("##presetGallery", columns, ImGuiTableFlags_SizingStretchSame)) return;
			struct Tile { const char* label; Page page; int kind; };
			static constexpr Tile specials[]{
				{ "On enemy", Page::EnemyPlacement, 0 }, { "On player", Page::PlayerPlacement, 0 },
				{ "Critical hits", Page::Critical, 0 }, { "Power attacks", Page::Power, 0 },
				{ "Block", Page::Block, 0 }, { "Sneak", Page::Sneak, 0 }, { "Headshot", Page::Headshot, 0 }
			};
			constexpr int kinds = static_cast<int>(Fields::FloatingDamageKindNames.size());
			constexpr int total = kinds + static_cast<int>(std::size(specials));
			const auto tileAt = [&](int i) -> Tile {
				return i < kinds ? Tile{ Fields::FloatingDamageKindNames[i], Page::Kinds, i } : specials[i - kinds];
			};
			for (int first = 0; first < total; first += columns) {
				const int count = std::min(columns, total - first);
				TableNextRow();
				for (int col = 0; col < count; ++col)
					if (TableSetColumnIndex(col)) TextWrapped("%s", Localization::Text(tileAt(first + col).label));
				TableNextRow();
				for (int col = 0; col < count; ++col) {
					if (!TableSetColumnIndex(col)) continue;
					const auto tile = tileAt(first + col);
					Preview sample;
					sample.kind = tile.kind;
					sample.critical = tile.page == Page::Critical;
					sample.power = tile.page == Page::Power;
					sample.blocked = tile.page == Page::Block;
					sample.sneak = tile.page == Page::Sneak;
					sample.Render(preset, assets, tile.page, Preview::Mode::Gallery);
				}
			}
			EndTable();
		}

		bool RenderPresets()
		{
			static auto names = Store::PresetNames();
			static std::string selected = Store::InitialPreset(names);
			static char nameInput[128]{};
			static bool confirmDelete = false;
			static const char* error = nullptr;
			static std::string previewName;
			static std::optional<FloatingDamageSettings> snapshot;
			TextUnformatted(Localization::Text("Preset"));
			SetNextItemWidth(-1.f);
			if (BeginCombo("##preset", Localization::Text(selected.empty() ? "No presets found." : selected.c_str()))) {
				if (IsWindowAppearing()) {
					names = Store::PresetNames();
					if (std::ranges::find(names, selected) == names.end()) selected = Store::InitialPreset(names);
					refreshPresetPreview = true;
				}
				for (const auto& name : names) {
					PushID(name.c_str());
					if (Selectable(Localization::Text(name.c_str()), name == selected)) {
						selected = name;
						confirmDelete = false;
						error = nullptr;
					}
					PopID();
				}
				EndCombo();
			}
			bool applied = false;
			if (!selected.empty()) {
				if (Button(Localization::Text("Apply preset"))) {
					applied = Store::ApplyPreset(selected, settings);
					error = applied ? nullptr : "Could not apply preset.";
				}
				if (NextButton("Update selected preset")) {
					confirmDelete = false;
					const bool saved = Store::UpdatePreset(selected, settings);
					error = saved ? nullptr : "Could not update preset.";
					if (saved) {
						refreshPresetPreview = true;
						status = Localization::Text("Preset updated.");
						statusUntil = GetTime() + 2.0;
					}
				}
				if (NextButton("Delete preset")) confirmDelete = true;
			}
			if (confirmDelete) {
				TextWrapped("%s %s", Localization::Text("Delete this preset?"), Localization::Text(selected.c_str()));
				if (Button(Localization::Text("Confirm deletion"))) {
					if (Store::DeletePreset(selected)) {
						names = Store::PresetNames();
						selected = Store::InitialPreset(names);
						error = nullptr;
					} else {
						error = "Could not delete preset.";
					}
					confirmDelete = false;
				}
				if (NextButton("Cancel")) confirmDelete = false;
			}
			if (refreshPresetPreview || previewName != selected) {
				refreshPresetPreview = false;
				previewName = selected;
				snapshot.reset();
				if (!selected.empty() && !Store::ApplyPreset(selected, snapshot.emplace(settings))) snapshot.reset();
			}
			if (snapshot) RenderPresetGallery(*snapshot);
			else if (!selected.empty() && !error) TextUnformatted(Localization::Text("Could not apply preset."));
			Separator();
			TextUnformatted(Localization::Text("New preset name"));
			const char* createLabel = Localization::Text("Create preset");
			ImVec2 buttonText, available;
			CalcTextSize(&buttonText, createLabel, nullptr, true, -1.f);
			GetContentRegionAvail(&available);
			const auto* style = GetStyle();
			SetNextItemWidth(std::max(1.f, available.x - buttonText.x - 2.f * style->FramePadding.x - style->ItemSpacing.x));
			InputText("##newPreset", nameInput, std::size(nameInput));
			SameLine();
			if (Button(createLabel)) {
				std::string_view name = nameInput;
				const auto first = name.find_first_not_of(" \t");
				if (first == name.npos || name.find_first_of("[]\r\n\t") != name.npos) {
					error = "Enter a valid preset name.";
				} else {
					name = name.substr(first, name.find_last_not_of(" \t") - first + 1);
					const std::string key(name);
					if (Store::CreatePreset(key, settings)) {
						names = Store::PresetNames();
						selected = key;
						nameInput[0] = '\0';
						confirmDelete = false;
						error = nullptr;
					} else {
						error = "Could not create preset. Use a unique name.";
					}
				}
			}
			if (error) TextWrapped("%s", Localization::Text(error));
			return applied;
		}

		void RenderPage(Fields::Page page)
		{
			if (!assets.loaded) assets.Scan();
			bool changed = false;
			const auto controls = [&] {
				refreshPresetPreview = true;
				if (page == Fields::Page::Font) Dummy({ 0.f, GetFrameHeight() });
				if (page == Fields::Page::Kinds) {
					int kind = static_cast<int>(selectedKind);
					ControlRow("kind", "Type", [&](float width) {
						SetNextItemWidth(width);
						Dropdown("##kind", kind, Fields::FloatingDamageKindNames);
					});
					selectedKind = static_cast<std::size_t>(kind);
				}
				Form form{ page };
				Fields::Visit(form, settings);
				changed |= form.changed;
			};
			const auto sample = [&] {
				TextUnformatted(Localization::Text("Preview"));
				preview.kind = page == Fields::Page::Kinds ? static_cast<int>(selectedKind) : 0;
				preview.critical = page == Fields::Page::Critical;
				preview.power = page == Fields::Page::Power;
				preview.blocked = page == Fields::Page::Block || page == Fields::Page::Icons;
				preview.sneak = page == Fields::Page::Sneak;
				preview.Render(settings, assets, page);
				if (page == Fields::Page::Icons && (settings.OutlineText || settings.OutlineIcons)) {
					TextUnformatted(Localization::Text("Without outlines"));
					preview.Render(settings, assets, page, Preview::Mode::WithoutOutlines);
				}
				if (Button(Localization::Text("Test on HUD"))) FloatingDamageUI::Preview(
					static_cast<FloatingDamageBridge::Kind>(preview.kind), preview.critical, preview.blocked, preview.sneak, preview.power,
					preview.player, page == Fields::Page::Headshot);
			};
			ImVec2 available;
			GetContentRegionAvail(&available);
			if (page == Fields::Page::Presets) {
				changed = RenderPresets();
			} else if (page == Fields::Page::Sources) {
				controls();
			} else if (BeginTable("##layout", 2, ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingStretchProp)) {
				const float previewWidth = std::clamp(available.x * 0.28f, 1.f, 250.f);
				TableSetupColumn("##fields", ImGuiTableColumnFlags_WidthStretch);
				TableSetupColumn("##sample", ImGuiTableColumnFlags_WidthFixed, previewWidth);
				TableNextColumn();
				controls();
				TableNextColumn();
				sample();
				EndTable();
			}
			Separator();
			const double now = GetTime();
			if (changed) dirty = true;
			const auto save = [&](const char* success, bool restoreDefaults = false) {
				const bool saved = Store::Save(settings, restoreDefaults);
				if (saved && restoreDefaults) changed = true;
				if (saved) dirty = false;
				status = Localization::Text(saved ? success : "Could not save settings. See the SKSE log.");
				statusUntil = now + (saved ? 2.0 : 4.0);
			};
			if (page != Fields::Page::Presets || dirty)
				if (Button(Localization::Text("Save settings"))) save("Saved.");
			if (page != Fields::Page::Presets) {
				if (NextButton("Restore defaults")) save("Defaults restored.", true);
				if (NextButton("Rescan fonts and icons")) assets.loaded = false;
			}
			if (now < statusUntil)
				TextWrapped("%s", status);
			else if (dirty)
				TextWrapped("%s", Localization::Text("Unsaved changes are active now. Save to keep them after exit."));
			if (changed) FloatingDamageUI::SetSettings(settings);
		}

		template <std::size_t... I>
		void RegisterPages(std::index_sequence<I...>)
		{
			static_assert(sizeof...(I) == static_cast<std::size_t>(Fields::Page::Headshot) + 1);
			(SKSEMenuFramework::AddSectionItem(Localization::Text(Fields::pages[I]),
				+[] { RenderPage(static_cast<Fields::Page>(I)); }), ...);
		}
	}

	void Initialize()
	{
		Store::Load(settings);
		FloatingDamageUI::SetSettings(settings);
		if (SKSEMenuFramework::IsInstalled()) {
			SKSEMenuFramework::SetSection("STB Floating Damage");
			RegisterPages(std::make_index_sequence<std::size(Fields::pages)>{});
		}
	}
}
