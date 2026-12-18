# Personal fork — notes for upstream

This repository is a **personal fork** of [SkyDwemerForge/Integrated-Magics](https://github.com/SkyDwemerForge/Integrated-Magics).
It is published so the upstream author can look at the changes made for personal use and cherry-pick
whatever is useful. Nothing here is meant as a demand — take only what fits.

## Base

- The first commit `db23bae` is a snapshot of the personal source tree dated **2026-09-08**
  (it includes earlier personal edits made with an assistant, so it does not correspond to a
  single upstream commit).
- The upstream repository has moved a long way since then (63 commits at `cc9340a`), and parts of
  the personal tree were restructured, so this is **not** a clean patch series against current
  `main`. Treat it as a reference implementation; the commit messages and the list below say what
  each change does and where it lives.

## Personal work in the first commit (vs. the author's 1.5.1 source)

The first commit `db23bae` is not a plain copy of upstream: it is the author's **1.5.1** source (the
`Integrated-Magics-feat-patch-for-spell-channeling-skip` package) with personal work merged in
during August–September 2026. Compared file-for-file against that 1.5.1 source, the snapshot adds
**7 new files** and modifies **35 files** (`src/` + `include/`: +2942 / −358 lines; the current
tree including the October fixes below is +3256 / −363 and adds `include/UI/KeyBadge.h`). No 1.5.1
file was removed. Grouped by feature:

### Custom spell icons and the icon editor
- `SpellSettings::icon` (`include/Shared/SpellSettings.h`), persisted by `SpellSettingsDB`
  (`src/Persistence/SpellSettingsDB.cpp`, JSON version 3 → 4). Values: empty = automatic
  (per-spell SVG override → school classification), `school:<name>`,
  `atlas:<csvStem>/<IconName>`.
- Icon editor tab and picker in `src/UI/MENU.cpp`: `DrawIconEditorTab`, `IconSelectButton`,
  `DrawIconGrid`, `DrawSpellIconPreview`, `DrawMagnifyPopup`, double-click magnifier, manual
  hit-testing clamped to the picker's visible area (fixes the misclicks after scrolling).
- `TextureManager` (`src/UI/TextureManager.cpp`, `include/UI/TextureManager.h`): `GetCustomIcon`,
  `GetSpellIcon` / `GetSchoolIcon` preference order (user icon → per-spell SVG → school),
  `ReloadAtlasIcons`, on-demand DDS atlas loading (DXT1/3/5, BC4/5/6H/7, 32-bit RGBA), both known
  CSV atlas layouts, UI-overlay atlases filtered out, built-in school icons scaled 0.95.
  Atlas and icon display names go through `Strings::Get("Atlas_<stem>")` /
  `"AtlasIcon_<name>"`.

### Search
- `include/UI/PinyinInitials.h` (CJK → pinyin-initial table) and `ToPinyinSearchKey` in
  `src/UI/MENU.cpp`: the spell list and the icon-atlas picker accept pinyin initials
  (e.g. `hs` → 火舌术), Chinese and English; display names come from
  `IntegratedMagic_Strings.txt`.

### Presets: export / import / preview / auto-switch
- `include/Persistence/PresetDB.h` + `src/Persistence/PresetDB.cpp` (new): a preset is a full
  snapshot — slot count, hotkeys, modifier keys and ranges, HUD layout + grid columns, the whole
  `styles.ini` text (visual theme), slot spells by stable key `plugin|localFormID`, per-spell
  settings (mode / autoAttack / icon) and an auto-switch stance condition. JSON files under
  `overwrite/SKSE/Plugins/Presets/<name>.json`; export, overwrite, import, delete; spells whose
  plugin is not installed are skipped and counted.
- `MENU.cpp`: `DrawPresetsTab`, `DrawPresetExportPopup`, `DrawPresetPreviewPopup`,
  `DrawPresetMessagePopup`, `ExportCurrentToPreset`; the preview is laid out like the in-game HUD
  (no scaling, spell name beside the slot, hotkey inside the border, lock overlay for spells the
  player has not learned); preset popups are draggable.
- `include/Shared/StanceType.h` (new): 19 auto-switch conditions (8 base stances × sneak toggle,
  weapon sheathed, werewolf, vampire lord). `HudController` checks the stance twice a second
  (paused while the menu is open) and applies a matching auto-switch preset's gameplay + layout
  only — not its theme/icons — so it does not restyle mid-combat.
- Save persistence: `include/Persistence/SaveSpellBridge.h` (new) + `src/plugin.cpp`
  (`GetCurrentSaveKey`, `SaveCurrentSlotsToCurrentSave`, `ApplyAndPersistSlots`): slot changes are
  written immediately to the current save's `SaveSpells.json`. `SpellSettingsDB::GetAllEntries` /
  `SetByStableKey` back preset import; `SetByStableKey` keeps the player's current icon for a
  spell (icons are only changed in the icon editor).

### Modifier keys
- `include/Config/ModifierBinding.h` (new) `{code, rangeStart, rangeEnd}`;
  `include/Config/Config.h` replaces the single `modifierKeyboardPosition` /
  `modifierGamepadPosition` with `modifierKeyboard[]` / `modifierGamepad[]` of
  `kMaxModifiers = 4` (`include/Config/Limits.h`). INI keys `KeyboardModifier1..4` plus
  `...Start` / `...End` (`src/Config/Config.cpp`). `include/Config/Ports/InputBindings.h`
  exposes `ModifierKb()` / `ModifierGp()`.
- `include/Input/HotkeyMatcher.h`: `SlotInModifierRange`, `IsModifierCode`, `SlotGated` — several
  modifiers AND together, a held modifier freezes slots outside its range, and a modifier code
  inside a combo is skipped as a normal key.
- `src/Input/ExclusiveTracker.cpp`: per-slot modifier gating (`SlotGated`), longest-match-first
  (`ComboIsStrictSubset`), the `RequireWeaponDrawnPatch` option (`requireWeaponDrawnPatch`,
  `IsPlayerWeaponDrawn`, `MagicConfigAdapter::RequireWeaponDrawn()`).
- `include/UI/HudView.h` + `src/UI/HudFrameLogic.cpp`: per-slot gating lists and modifier-down
  state (`FillHudViewFromConfig(v, keys)`); `src/UI/Slotdrawer.cpp` draws gating icons.
- `src/UI/MENU.cpp`: modifier detail panel, range picker, modifier list (reworked further in the
  October commits listed below).

### HUD / style / fonts
- `include/Config/StyleConfig.h` + `src/Config/StyleConfig.cpp`: `slotSpacingX`,
  `slotSpacingY`, `spellNameFontScale`, `HudLayoutType::Follow` (popup follows the HUD layout),
  and `StyleConfig::IniPath()` shared by load/save/preset code. The default font path points at
  the bundled `resources/fonts/AlibabaPuHuiTi-Regular.otf`; Simplified-Chinese range defaults on.
- `src/UI/Popupdrawer.cpp`: `Follow` resolves to the HUD layout; spacing X/Y passed to the layout.
- `src/UI/Slotdrawer.cpp`: two-spell slots drawn as a 2×2 grid (spells on top, school icons
  below); spells the player has not learned get a lock overlay (`DrawLockedOverlay`,
  `IsSpellKnown`, `include/Shared/KnownSpells.h` — collects race/base/added spells like
  SpellHotbar2 instead of `HasSpell`); hotkey icon row extracted into `DrawSlotHotkeyIcons`.
- `src/UI/FontLoader.cpp`: 4096-px font atlas width for the full CJK range, fallback to the
  bundled CJK fonts when the configured font is missing, per-font logging.

### Localization
- `assets/strings/IntegratedMagic_Strings.txt` (2584 keys; 37 `Atlas_*` group names and 2207
  `AtlasIcon_*` icon names): every UI/atlas/icon label is looked up through `Strings::Get` with
  an English fallback; no Chinese literals remain in `src/`/`include/`. Key names are localized
  through `KeyNameFromCode` (`Key_*` keys).

To reproduce this comparison, take the author's 1.5.1 source package and diff its `src/` and
`include/` against `db23bae` (or against `HEAD` to include the October fixes). The package itself
is not vendored in this repo.

## What changed after the first commit (newest last)

| Commit | Summary |
|---|---|
| `8e53b4f` | Hotkey bind/clear row: snapshot the disabled state before the button, fixing the `BeginDisabled` / `EndDisabled` imbalance that multiplied the menu's `Style.Alpha` on every click and made the whole window fade away. (`src/UI/MENU.cpp`) |
| `13e6455` | Mouse side buttons (M4/M5) were shown nowhere: the settings row printed the raw code `260`, and the HUD/preview drew no icon because the texture lookup fell through to `104.svg`. They now have a compact name (`M4` / `M5`) and a keycap fallback. (`include/UI/KeyBadge.h`, `src/UI/TextureManager.cpp`, `src/UI/Slotdrawer.cpp`, `src/UI/MENU.cpp`) |
| `5502fff` | Integrated M4/M5 keycap SVGs (`assets/keyboard`, regenerated by `tools/gen_sidekey_svg.py`) with a text fallback when the asset is missing; per-range modifier gold, slot exclusivity and range-picker overlap checks; the left spell list shows gold when it has a modifier. |
| `9ceef1e` | Modifier keys became confirm-based: overwriting a bound modifier key asks for confirmation and removes its old range; clearing asks too; marking a normal key as a modifier asks and then unbinds its other normal bindings. Ranges may overlap again, and the left spell list highlights only the slot where the modifier's range starts. |
| `aa1c2b3` | M4/M5 keycaps redrawn on the original square 100×100 canvas, using the same wide-key geometry as Shift / Caps Lock, so they match the stock pack inside the game. (`assets/keyboard/M4_Key_Dark.svg`, `assets/keyboard/M5_Key_Dark.svg`, `tools/gen_sidekey_svg.py`) |
| `805b993` | · Marking a modifier inside its own spell slot no longer triggers the "bound elsewhere" confirm.<br>· The confirm popup can be dragged (position uses `ImGuiCond_Appearing`).<br>· Clearing a modifier from the "modifiers set" panel now also clears the binding slot where it was set, instead of leaving a stray normal key behind. |

The wider-canvas keycap attempt and the proportional texture-loader refactor were rolled back before
this branch was published; only the final square-canvas keycaps remain.

## Where to look

```bat
:: everything since the snapshot
git diff db23bae..HEAD -- src include

:: per change
git show 805b993
```

Files touched: `src/UI/MENU.cpp`, `src/UI/Slotdrawer.cpp`, `src/UI/TextureManager.cpp`,
`include/UI/TextureManager.h`, `include/UI/KeyBadge.h`, `assets/keyboard/*`,
`assets/strings/IntegratedMagic_Strings.txt`.

## Build (personal setup, for reference)

- VS 2022 x64, Ninja, vcpkg manifest mode (`vcpkg.json`), triplet `x64-windows-static-md`.
- `tools\im_ng_build.bat` wraps configure + build; paths are resolved relative to the repo.
- `extern/CommonLibSSE-NG` is vendored in this fork (7.1.0 at the time of the snapshot).

## License

Upstream is MIT (see `LICENSE`, Copyright (c) 2023 Igor Alan Albuquerque de Sousa). This fork keeps
the same license and the original copyright notice.
