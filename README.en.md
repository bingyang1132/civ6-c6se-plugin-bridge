# c6se Plugin Bridge

[中文](README.md)

A *Civilization VI: Gathering Storm* mod that lets mods using the c6se plugin shell (for example PhantomJ_M's [Workable 4th Ring](https://steamcommunity.com/sharedfiles/filedetails/?id=3220078106) and [Policy Obsolescence Tweaks](https://steamcommunity.com/sharedfiles/filedetails/?id=3673097433)) work in the same game as [Civ6DllLoader](https://github.com/sociometry/Civ6DllLoader) mods. It is itself a Civ6DllLoader GameCore plugin; the loader is included.

Version 0.2.0. Steam Workshop: <https://steamcommunity.com/sharedfiles/filedetails/?id=3858593430>

## Why it is needed

- c6se mods carry the c6se plugin shell. The game loads the shell as the Gathering Storm GameCore, and the shell then loads the plugins in the `Binaries\Win64\c6se\` folder of each mod.
- As soon as any Civ6DllLoader GameCore plugin is enabled, Civ6DllLoader takes over loading the GameCore and the shell is no longer loaded. The c6se mods then silently do nothing, and the game gives no hint.
- This mod implements the c6se plugin interface; the plugins of the c6se mods run unchanged, byte for byte. Inside Civ6DllLoader, this mod loads those plugins in place of the shell and notifies them at the same moments as the shell does (GameCore created, game start, initialisation finished, back to the main menu).

## What you get

- c6se mods such as Workable 4th Ring and Policy Obsolescence Tweaks work in the same game as Civ6DllLoader mods (for example [Civ6 Performance - Optional Plugins](https://steamcommunity.com/sharedfiles/filedetails/?id=3856548507) and [Block AI Diplomacy Pop-ups](https://steamcommunity.com/sharedfiles/filedetails/?id=3858000134)).
- Only the c6se plugins of mods enabled in the current game are loaded; a mod you subscribed to but did not enable is not loaded. A plugin must sit in the `Binaries\Win64\c6se\` folder of its own mod, and that mod folder must hold a `.modinfo` with an id; a plugin whose mod cannot be told is not loaded either, and the log says so.
- It uses the c6se mod files you subscribed to. This mod ships no file of any c6se mod.
- The plugins are unloaded when you go back to the main menu and loaded again for the next game.
- Tested in game with Workable 4th Ring and Policy Obsolescence Tweaks, with other Civ6DllLoader plugins enabled in the same game.

## Installation

1. Subscribe to the c6se mods you want. Then either:
   - subscribe to this mod on the Steam Workshop (link at the top of this page), or
   - download `C6SEBridge-0.2.0.zip` from [Releases](https://github.com/bingyang1132/civ6-c6se-plugin-bridge/releases) and extract the `C6SEBridge` folder into the game's Mods folder (`Documents\My Games\Sid Meier's Civilization VI\Mods\`).
2. In Additional Content, enable "c6se Plugin Bridge", the c6se mods you want and your Civ6DllLoader mods.
3. Start a game (new or loaded). If the loader is not installed yet, the first time Civ6DllLoader installs itself and asks you to restart the game; restart once and that's it, the loader updates itself from then on. In the gear panel at the top right of the main menu, "enable GameCore plugins" must be ticked.
4. Loader already installed (gear button at the top right of the main menu)? Quit the game completely after enabling and start it again.

You do not need to disable the c6se mods: with them enabled together with this mod, the loader still installs itself.

## When it does nothing

- Steam version 1.0.12.74 of Civilization VI with the Gathering Storm ruleset only.
- Community Extension is not supported: with it enabled this mod stays off.
- If no mod enabled in the current game carries the c6se shell, this mod does nothing.
- If anything does not match, this mod does nothing and writes why to the log C6SEBridge.log; the game runs normally. The c6se mods do not work then either.

Log: `%LOCALAPPDATA%\Firaxis Games\Sid Meier's Civilization VI\Logs\C6SEBridge.log` (the same lines also go to `Civ6DllLoader_Loader.log` in the same folder, prefixed `[C6SEBridge]`).

- Normally each game has a line `===== C6SEBridge 0.2.0: OnLoad =====`, one line `accept …` per loaded plugin, and one line `skip …: mod … not active in this game` per plugin of a mod not enabled in this game.
- When it does nothing there is a line `NOT hosting c6se plugins - …` followed by the reason.

## Compatibility and notes

- Multiplayer has not been tested; in multiplayer all players need the same mods.
- This mod writes nothing into saves; you can turn it on or off at any time. What the c6se mods themselves do to saves is unchanged.
- It replaces no interface files and changes no gameplay data.
- This mod only handles c6se mods. Other DLL mods that do not use Civ6DllLoader (mods that replace the whole GameCore) are outside its scope and are not guaranteed to work while Civ6DllLoader mods are enabled.
- This mod is not part of c6se or of the c6se mods above, and their author is not responsible for it; please report problems as an issue here or on the Workshop page.

## Thanks

- The c6se plugin shell, Workable 4th Ring (四环上人口) and Policy Obsolescence Tweaks (政策卡过期修复) are the work of PhantomJ_M; this mod runs his plugins. Thanks to PhantomJ_M.
- Thanks to [sociometry](https://github.com/sociometry), the author of Civ6DllLoader. The shell and the runtime are included with the loader author's permission (unchanged, see [THIRD_PARTY_Civ6DllLoader.txt](THIRD_PARTY_Civ6DllLoader.txt)): <https://github.com/sociometry/Civ6DllLoader>.
- Thanks to Claude for its help. This credit is for the work itself and is not an endorsement of any company.

## Building from source

Needs: Visual Studio 2022 or the Build Tools (C++ x64) and the release package of [Civ6DllLoader 1.5.5](https://github.com/sociometry/Civ6DllLoader/releases) (just extract it; `SDK\HookAPI.h` is not distributed with this repository, sha256 `e1c74f2e8800b07c107e499a3d6ce1c6ed8f7fd94d319995619b354b016ae8f5`).

```
build.cmd <extracted folder>\SDK
```

`build.cmd` checks the sha256 of the loader files, checks that the mod id matches the loader SQL, compiles the plugin and assembles `out\Mods\C6SEBridge\` (copy it into the game's Mods folder). This repository holds no tests.

## Layout

| Path | Contents |
|---|---|
| `src/` | plugin source, the data structures of the c6se plugin interface, version resource |
| `mod/` | mod folder template: modinfo, `Config/C6SEBridge_LoaderShell.sql` for the loader |
| `build.cmd` | builds and assembles the mod folder |

## License

Not affiliated with or endorsed by Firaxis Games or 2K; the repository and the release package contain no game files and no file of any c6se mod.

MIT ([LICENSE](LICENSE)). This does not cover the two bundled Civ6DllLoader files; see [THIRD_PARTY_Civ6DllLoader.txt](THIRD_PARTY_Civ6DllLoader.txt).
