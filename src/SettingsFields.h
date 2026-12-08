#pragma once

#include "FloatingDamageUI.h"

namespace Settings::Fields
{
	using namespace PrismaWidgets::Api;
	enum class Page { Presets, Font, Movement, EnemyPlacement, PlayerPlacement, Sources, Kinds, Icons, Critical, Power, Block, Sneak, Headshot };
	inline constexpr const char* pages[]{ "Presets", "Font", "Motion", "Enemy placement", "Player placement", "Whose numbers to show",
		"Damage and healing types", "Icons and outlines", "Critical hits", "Power attacks", "Block", "Sneak",
		"Headshot integration" };
	inline constexpr const char* motions[]{ "Rise", "Stay in place", "Accelerate upward", "Arc", "Fall" };
	inline constexpr const char* playerMotions[]{ "Same as other actors", "Rise", "Stay in place", "Accelerate upward", "Arc", "Fall" };
	inline constexpr const char* anchors[]{ "Hit position", "Body", "Head", "Feet" };
	inline constexpr const char* inheritAnchors[]{ "Use damage type", "Hit position", "Body", "Head", "Feet" };
	inline constexpr const char* edges[]{ "Top", "Bottom" };
	inline constexpr const char* valign[]{ "Center", "Top", "Bottom" };
	inline constexpr const char* sides[]{ "Left", "Right" };
	inline constexpr const char* places[]{ "Below", "Right", "Left" };
	inline constexpr const char* critPlaces[]{ "Inline", "Right", "Left" };
	inline constexpr const char* critEdges[]{ "Automatic", "Top", "Bottom" };

	// UI, INI and presets traverse the same fields and bounds. Storage visitors always
	// visit conditional fields, even when their parent switch is currently off.
	template <class Visitor>
	void Visit(Visitor& v, FloatingDamageSettings& s)
	{
#define FD_BOOL(field, label) v.Bool(#field, label, s.field)
#define FD_FLOAT(field, label, min, max) v.Float(#field, label, s.field, min, max)
#define FD_COLOR(field, label) v.Color(#field, label, s.field)
#define FD_CHOICE(field, label, choices, first) v.Choice(#field, label, s.field, choices, first)
#define FD_TEXT(field, label) v.Text(#field, label, s.field)
#define FD_ICON(field, label) v.Icon(#field, label, s.field)
		if (v.Group(Page::Font)) {
			v.Font("FontFace", "HUD font", s.FontFace);
			FD_FLOAT(FontSize, "Number size", 0.5f, 5.f);
			FD_FLOAT(Opacity, "Number opacity", 0.1f, 1.f);
			FD_BOOL(Enabled, "Enable floating numbers");
		}
		if (v.Group(Page::Movement)) {
			FD_FLOAT(Lifetime, "Time on screen (seconds)", 0.3f, 6.f);
			FD_CHOICE(Animation, "Motion on enemy", motions, 0);
			FD_CHOICE(PlayerAnimation, "Motion on player", playerMotions, -1);
			FD_FLOAT(Rise, "Travel distance", 0.f, 20.f);
			FD_FLOAT(Spread, "Horizontal spread", 0.f, 10.f);
			FD_FLOAT(PopScale, "Starting size multiplier", 1.f, 2.5f);
			FD_FLOAT(PopDuration, "Shrink to normal size (seconds)", 0.05f, 1.f);
		}
		if (v.Group(Page::EnemyPlacement)) {
			FD_CHOICE(AllKindsAnchor, "Anchor override", inheritAnchors, -1);
			FD_FLOAT(OffsetX, "Horizontal offset (+ right)", -20.f, 20.f);
			FD_FLOAT(OffsetY, "Vertical offset (+ up)", -20.f, 20.f);
			FD_FLOAT(OffsetZ, "World height offset (game units)", -100.f, 200.f);
			FD_FLOAT(BodyHeight, "Fallback body height (fraction of actor height)", 0.f, 1.2f);
			v.Divider();
			FD_BOOL(Track, "Follow the moving target");
			FD_FLOAT(ScreenSmoothing, "Tracking smoothing (0 = off)", 0.f, 0.95f);
			v.Divider();
			FD_BOOL(DistanceScaling, "Shrink distant numbers");
			if (v.When(s.DistanceScaling)) {
				FD_FLOAT(DistanceFull, "Full size within (game units)", 100.f, 3000.f);
				FD_FLOAT(DistanceMinScale, "Smallest distance multiplier", 0.1f, 1.f);
			}
		}
		if (v.Group(Page::PlayerPlacement)) {
			FD_FLOAT(PlayerScale, "Player size multiplier", 0.3f, 3.f);
			FD_CHOICE(PlayerAnchor, "Anchor point", inheritAnchors, -1);
			FD_BOOL(FirstPersonFixed, "Use a fixed screen position in first person");
			if (v.When(s.FirstPersonFixed)) {
				FD_FLOAT(FirstPersonX, "Screen X", 0.f, 100.f);
				FD_FLOAT(FirstPersonY, "Screen Y", 0.f, 100.f);
			}
		}
		if (v.Group(Page::Sources)) {
			v.Heading("Damage");
			FD_BOOL(ShowPlayerDealt, "Damage dealt by the player");
			FD_BOOL(ShowPlayerTaken, "Damage taken by the player");
			FD_BOOL(ShowSelfDamage, "Include self-inflicted damage");
			FD_BOOL(ShowFollowers, "Followers and player summons");
			FD_BOOL(ShowNpcVsNpc, "Other NPCs fighting each other");
			FD_FLOAT(MinDamage, "Minimum damage to display", 0.f, 50.f);
			FD_BOOL(IncomingRecolor, "Use a distinct color for damage to player or allies");
			if (v.When(s.IncomingRecolor)) FD_COLOR(IncomingColor, "Incoming damage color");
			v.Heading("Healing");
			FD_BOOL(HealOnPlayer, "Healing on player"); FD_BOOL(HealOnFollowers, "Healing on followers"); FD_BOOL(HealOnOthers, "Healing on other actors");
			FD_FLOAT(MinHeal, "Minimum healing to display", 0.f, 200.f);
			v.Heading("Range and repeated effects");
			FD_FLOAT(MaxDistance, "Maximum range (game units, 0 = unlimited)", 0.f, 20000.f);
			FD_FLOAT(DotTicksPerSecond, "Numbers per second for ongoing effects", 0.2f, 10.f);
			FD_BOOL(DotFirstFast, "Show the first ongoing tick after 0.2 seconds");
			v.Note("An ongoing spell or poison adds its ticks together. Lower the rate to show fewer, larger numbers.");
		}
		if (v.Group(Page::Kinds)) {
			FD_BOOL(IconsNumberColor, "Tint type icons with the final number color");
			for (std::size_t i = 0; i < s.Kinds.size(); ++i) {
				if (!v.Kind(i)) continue;
				auto& k = s.Kinds[i];
				v.Bool("Enabled", "Show this type", k.Enabled);
				v.Color("Color", "Number color", k.Color);
				v.Float("Scale", "Size multiplier", k.Scale, 0.3f, 3.f);
				v.Icon("Icon", "Type icon", k.Icon);
				v.Float("IconScale", "Icon size relative to digits", k.IconScale, 0.3f, 3.f);
				if (v.When(!s.IconsNumberColor)) {
					v.Bool("IconTint", "Tint the icon", k.IconTint);
					if (v.When(k.IconTint)) v.Color("IconColor", "Icon tint", k.IconColor);
				}
				v.Float("MergeWindow", "Group hits from one source (seconds)", k.MergeWindow, 0.f, 3.f);
				v.Note("Zero shows each hit immediately. Ongoing effects use the tick rate under Whose numbers to show.");
				if (v.When(s.AllKindsAnchor < 0)) v.Choice("Anchor", "Target anchor", k.Anchor, anchors, 0);
				v.EndKind();
			}
		}
		if (v.Group(Page::Icons)) {
			FD_BOOL(ShowIcons, "Show type icons on other actors"); FD_BOOL(ShowIconsOnPlayer, "Show type icons on player");
			FD_CHOICE(IconSide, "Type icon side", sides, 0); FD_CHOICE(IconVAlign, "Type icon alignment", valign, 0);
			FD_FLOAT(IconOffsetX, "Icon horizontal offset (+ right)", -5.f, 5.f);
			FD_FLOAT(IconOffsetY, "Icon vertical offset (+ up)", -5.f, 5.f);
			FD_FLOAT(IconOpacity, "Icon opacity", 0.1f, 1.f);
			v.Heading("Contrast");
			FD_BOOL(OutlineText, "Outline text");
			if (v.When(s.OutlineText)) { FD_FLOAT(OutlineBlur, "Text outline width", 0.5f, 8.f); FD_FLOAT(OutlineStrength, "Text outline strength", 0.5f, 10.f); }
			FD_BOOL(OutlineIcons, "Outline icons");
			if (v.When(s.OutlineIcons)) { FD_FLOAT(IconOutlineBlur, "Icon outline width", 0.5f, 8.f); FD_FLOAT(IconOutlineStrength, "Icon outline strength", 0.5f, 10.f); }
		}
		if (v.Group(Page::Critical)) {
			FD_BOOL(ShowCritMult, "Show critical label");
			if (v.When(s.ShowCritMult)) {
				FD_BOOL(CritMultNumberColor, "Use number color for label");
				if (v.When(!s.CritMultNumberColor)) FD_COLOR(CritMultColor, "Critical label color");
				FD_FLOAT(CritMultScale, "Critical label size", 0.3f, 1.5f); FD_FLOAT(CritMultOpacity, "Critical label opacity", 0.1f, 1.f);
				FD_FLOAT(CritMultOffsetX, "Label horizontal offset (+ right)", -5.f, 5.f); FD_FLOAT(CritMultOffsetY, "Label vertical offset (+ up)", -5.f, 5.f);
			}
			FD_FLOAT(CriticalScale, "Critical number size multiplier", 0.3f, 4.f);
			FD_FLOAT(CritPopScale, "Critical starting size", 1.f, 3.f); FD_BOOL(CritRecolor, "Use a distinct number color for criticals");
			if (v.When(s.CritRecolor)) FD_COLOR(CritColor, "Critical number color");
			if (v.When(s.ShowCritMult)) {
				v.Divider();
				FD_CHOICE(CritPlace, "Label position", critPlaces, 0);
				if (v.When(s.CritPlace != 0)) FD_CHOICE(CritVAlign, "Tag alignment", critEdges, -1);
			}
		}
		if (v.Group(Page::Power)) {
			FD_FLOAT(PowerScale, "Power attack size multiplier", 1.f, 3.f); FD_FLOAT(PowerPopScale, "Power attack starting size", 1.f, 3.f);
			FD_BOOL(PowerRecolor, "Use a distinct number color for power attacks"); if (v.When(s.PowerRecolor)) FD_COLOR(PowerColor, "Power attack color");
		}
#define FD_TAG(prefix, show, name) \
			FD_BOOL(show, "Show " name " tag"); \
			if (v.When(s.show)) { FD_ICON(prefix##Icon, name " tag icon (none = text)"); \
				if (v.When(!s.prefix##Icon.empty())) { FD_BOOL(prefix##IconTint, "Tint " name " tag icon"); if (v.When(s.prefix##IconTint)) FD_COLOR(prefix##IconColor, name " tag icon tint"); } \
				if (v.When(s.prefix##Icon.empty())) { FD_TEXT(prefix##Tag, name " tag text"); FD_COLOR(prefix##Color, name " text color"); } \
				FD_FLOAT(prefix##TagScale, name " tag size", 0.3f, 3.f); } \
			FD_FLOAT(prefix##Scale, name " number size", 0.3f, 3.f); FD_BOOL(prefix##Recolor, "Recolor " name " numbers"); \
			if (v.When(s.prefix##Recolor)) FD_COLOR(prefix##NumberColor, name " number color"); \
			FD_BOOL(prefix##IconRecolor, "Recolor the damage type icon on " name); \
			if (v.When(s.prefix##IconRecolor)) FD_COLOR(prefix##KindIconColor, name " damage icon color"); \
			if (v.When(s.show)) { \
				v.Divider(); \
				FD_CHOICE(prefix##Place, "Label position", places, 0); \
				if (v.When(s.prefix##Place != 0)) FD_CHOICE(prefix##VAlign, "Tag alignment", edges, 0); \
			}
		if (v.Group(Page::Block)) {
			FD_TAG(Block, ShowBlockTag, "block");
		}
		if (v.Group(Page::Sneak)) {
			FD_TAG(Sneak, ShowSneakTag, "sneak");
		}
#undef FD_TAG
		if (v.Group(Page::Headshot)) {
			v.Note("These controls style hit-location messages from Archery Locational Damage. They do not add headshot detection to vanilla Skyrim.");
			v.Divider();
			FD_BOOL(ShowLocational, "Show hit-location tags");
			if (v.When(s.ShowLocational)) {
				FD_ICON(LocationalIcon, "Headshot icon (none = text)");
				if (v.When(!s.LocationalIcon.empty())) { FD_BOOL(LocationalIconTint, "Tint the tag icon"); if (v.When(s.LocationalIconTint)) FD_COLOR(LocationalIconColor, "Tag icon tint"); FD_FLOAT(LocationalIconScale, "Tag icon size", 0.3f, 3.f); }
				if (v.When(s.LocationalIcon.empty())) { FD_TEXT(LocationalText, "Tag text (empty = supplied message)"); FD_BOOL(LocationalOwnColor, "Override supplied text color"); if (v.When(s.LocationalOwnColor)) FD_COLOR(LocationalColor, "Tag text color"); FD_FLOAT(LocationalScale, "Tag text size", 0.3f, 3.f); }
				FD_FLOAT(LocationalNumberScale, "Headshot number size", 0.3f, 3.f); FD_BOOL(LocationalRecolor, "Recolor headshot numbers"); if (v.When(s.LocationalRecolor)) FD_COLOR(LocationalNumberColor, "Headshot number color");
				FD_BOOL(LocationalIconRecolor, "Recolor the damage type icon"); if (v.When(s.LocationalIconRecolor)) FD_COLOR(LocationalKindIconColor, "Damage icon color");
				v.Heading("Number position"); FD_CHOICE(LocationalNumberAnchor, "Headshot number anchor", inheritAnchors, -1);
				FD_FLOAT(LocationalNumberOffsetX, "Additional horizontal number offset", -20.f, 20.f); FD_FLOAT(LocationalNumberOffsetY, "Additional upward number offset", -20.f, 20.f); FD_FLOAT(LocationalNumberOffsetZ, "Additional world height (game units)", -100.f, 200.f);
				v.Heading("Tag position"); FD_BOOL(LocationalAttached, "Attach tag to number");
				if (v.When(s.LocationalAttached)) { FD_CHOICE(LocationalPlace, "Tag side", places, 0); if (v.When(s.LocationalPlace != 0)) FD_CHOICE(LocationalVAlign, "Tag alignment", edges, 0); }
				if (v.When(!s.LocationalAttached)) { FD_CHOICE(LocationalAnchor, "Separate tag anchor", anchors, 0); FD_FLOAT(LocationalOffsetX, "Tag horizontal offset", -20.f, 20.f); FD_FLOAT(LocationalOffsetY, "Tag upward offset", -20.f, 20.f); FD_FLOAT(LocationalOffsetZ, "Tag world height (game units)", -100.f, 200.f); }
			}
		}
#undef FD_BOOL
#undef FD_FLOAT
#undef FD_COLOR
#undef FD_CHOICE
#undef FD_TEXT
#undef FD_ICON
	}
}
