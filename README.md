# STB Floating Damage

![STB Floating Damage showcase](docs/cover.jpg)

Highly customizable, standalone floating combat text for Skyrim Special Edition and Anniversary Edition. Choose how damage, healing and special hits appear on the HUD, with independent controls for the player and enemies.

## Features

- Distinct colors and icons for physical, elemental and other damage types, healing and damage reflection.
- Indicators for critical hits, blocks, sneak attacks and supported locational hits.
- Customizable fonts, colors, icons, outlines, animations, size, opacity and placement.
- Separate settings for incoming and outgoing damage, first-person placement and distance scaling.
- Four built-in presets, custom preset creation and live in-game previews.
- English and Russian in-game configuration.

## Requirements and installation

- [Skyrim Script Extender (SKSE64)](https://skse.silverlock.org/)
- [Address Library for SKSE Plugins](https://www.nexusmods.com/skyrimspecialedition/mods/32444)
- [SKSE Menu Framework](https://www.nexusmods.com/skyrimspecialedition/mods/120352) (optional, for in-game configuration)

Install the SKSE and Address Library versions that match your Skyrim runtime. Use your mod manager of choice to install the mod, then launch the game through SKSE.

No ESP, SkyUI, PrismaUI or STB installation required.

## Compatibility

Supports **Skyrim SE 1.5.97 and AE 1.6.x / 1.7.x**, with one DLL for Steam and GOG. Tested on SE 1.5.97 and AE 1.7.104. Skyrim VR is not supported.

Do not enable alongside the integrated STB widget or [Floating Damage](https://www.nexusmods.com/skyrimspecialedition/mods/14332): they use the same Scaleform menu. With `STB.dll` loaded, the standalone plugin intentionally stays inactive. [Archery Locational Damage](https://www.nexusmods.com/skyrimspecialedition/mods/63863) can send its notifications to this menu. The SKSE log directory contains `STB_FloatingDamage.log`.

## In-game settings

Select **Font**, **Motion**, **Enemy placement** or **Player placement** under **STB Floating Damage** in SKSE Menu Framework 3. The **Font** card renders the selected embedded SWF glyphs with antialiasing at the card's framebuffer size. For an unsupported font format, **Test on HUD** shows a sample through Scaleform. The preview reflects the settings but does not edit them. Changes apply immediately. The buttons below each page save settings, restore defaults or rescan fonts and icons. Without the framework, edit `Data/SKSE/Plugins/STBFloatingDamage.ini`.

Icon selectors show a thumbnail beside the selected DDS and each option when a matching PNG is available.
The **Icons and outlines** preview shows one enlarged sample with the current text and icon outline settings.
In **Damage and healing types**, turn off **Tint type icons with the final number color** to set icon colors individually.
In **Headshot integration**, **Recolor the damage type icon** overrides the icon color without changing the number or hit-location tag. Turn it off to use the regular icon color settings.
**Block**, **Sneak** and **Critical hits** each have their own **Label position**. Block and sneak tags can appear below the number or on either side; CRIT can appear inline or on either side. Side labels have their own alignment. Automatic critical alignment uses the bottom edge unless a block or sneak tag already occupies it on the same side. Existing settings and presets keep their previous placement when loaded.

The placement preview follows the selected page. **Test on HUD** uses the player's incoming color, size, animation and camera-dependent placement when previewing the player.

Instant potion healing received while gameplay is paused is displayed when the HUD returns, subject to the configured healing filter and minimum.

The first tab, **Presets**, includes four styles adapted from STB Widgets. Choose and apply a preset, then use **Save settings** to keep it active after restarting. Create a named preset from the current settings or delete the selected preset after confirmation. Creation and deletion are saved immediately in `Data/SKSE/Plugins/STBFloatingDamagePresets.ini`. Applying a preset does not change the global enable switch or `[Defaults]`.

**Update selected preset** writes the current settings into the selected preset. **Save settings** writes only the active configuration and does not change any preset.

The Presets page shows **Save settings** only when the active configuration has unsaved changes. Restore defaults and rescan assets are available on the other pages.

Selecting a preset previews its damage and healing types, placement and special hits in a full-width gallery below the buttons. Browsing does not apply the preset or send samples to the HUD.

Edit `[Defaults]` in `Data/SKSE/Plugins/STBFloatingDamage.ini` to change what **Restore defaults** applies and saves. `[FloatingDamage]` holds current settings and overrides `[Defaults]` on startup. Saving or restoring in the menu does not overwrite `[Defaults]`. Older INIs get a `[Defaults]` section on first launch without resetting current settings.

New defaults use `Preset=STB original` under `[Defaults]`: the named preset overrides matching default fields, and `[FloatingDamage]` still overrides the result on startup. An empty `Preset` uses only the explicit defaults. Existing `[Defaults]` sections are preserved; add `Preset=STB original` there to opt in, then use **Restore defaults** on any non-preset page to replace the active configuration.

The menu follows Skyrim's `sLanguage` setting. English and Russian dictionaries are included in `Data/Interface`; missing translations fall back to English. To add another language, copy `STB_FloatingDamage_english.txt` to `STB_FloatingDamage_<language>.txt` and translate the second column. Keep the English keys, tab separators and UTF-8 encoding.

## Reading the numbers

A critical indicator means Skyrim flagged the actual weapon hit as critical, not merely that the attacker owns a critical perk. In `Skyrim.esm`, Bladesman and Critical Shot are examples. A sneak attack is a separate indicator. The bleeding icon identifies ticks from the bleeding effects of Hack and Slash, Limbsplitter, and shield bashes with Targe of the Blooded, not every spell without elemental resistance. Resistance icons describe the damage channel, not the number of points negated.

**Include self-inflicted damage** controls whether damage the player deals to themselves is eligible for display. NPC self-damage is shown without this toggle, including effects Skyrim applies as a self-cast on the hit victim. Damage type, range and minimum damage filters still apply.

Damage from running out of air underwater is grouped as **Drowning**. Its bubble icon and appearance are configurable under **Damage and healing types**.

## Building

Use MSVC x64 with C++23, CMake 3.28+ and vcpkg. Set `CommonLibSSEPath_NG` to the same CommonLibSSE-NG checkout used by STB Projectile Control, with AE 1.7 classification and Address Library format 5 support. With `VCPKG_ROOT` set, from PowerShell:

```powershell
cmake -S . -B build -A x64 "-DCMAKE_TOOLCHAIN_FILE=$env:VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" -DVCPKG_TARGET_TRIPLET=x64-windows-static "-DCommonLibSSEPath_NG=$env:CommonLibSSEPath_NG"
cmake --build build --config Release --target STB_FloatingDamage
cpack --config build/CPackConfig.cmake -C Release -B package
```

To stage the DLL, matching PDB and runtime assets into a separate mod directory, use `cmake --install build --config Release --prefix "<mod directory>"`. This does not edit any mod-manager profile. Third-party notices are embedded as named `RCDATA` resources in `STB_FloatingDamage.dll`; no documentation directory is installed.

## Credits and thanks

- **Felisky384** for creating the original [Floating Damage](https://www.nexusmods.com/skyrimspecialedition/mods/14332) mod, which inspired this project.
- **SKSE Team** for Skyrim Script Extender.
- **CommonLibSSE-NG contributors**.
- **meh321** for Address Library for SKSE Plugins.
- **SkyrimThiago** for creating SKSE Menu Framework.

Created by the **STB Team**.
