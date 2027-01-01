# 更新日志 / Changelog

## 0.3.0（2027-01-01）

- 适配 2026 年 12 月 31 日更新的新版 c6se：修复更新后四环上人口等 c6se 模组和 Civ6DllLoader 模组同时启用时不生效。
- 改为启动 c6se 模组自带的外壳。支持 2026 年 12 月 31 日及以后更新过的 c6se 模组，更早的版本需要先更新。

## 0.2.0（2026-12-18）

- 第一个公开版本。让使用 c6se 插件外壳的模组（例如 四环上人口、政策卡过期修复）和 Civ6DllLoader 模组在同一局里一起生效。
- 只加载本局启用的模组里的 c6se 插件，订阅了但没启用的模组不会被加载。
- 自带 Civ6DllLoader 1.5.5 的薄壳和加载器本体（原样未改，经加载器作者同意随附），第一次开局自动安装加载器。

---

## 0.3.0 (2027-01-01)

- Works with the new c6se released on December 31, 2026: after that update, c6se mods such as Workable 4th Ring had no effect while Civ6DllLoader mods were enabled.
- This mod now starts the shell that comes with the c6se mods. Supports c6se mods updated on or after December 31, 2026; older copies must be updated first.

## 0.2.0 (2026-12-18)

- First public release. Lets mods that use the c6se plugin shell (for example Workable 4th Ring and Policy Obsolescence Tweaks) work in the same game as Civ6DllLoader mods.
- Only the c6se plugins of mods enabled in the current game are loaded; a mod you subscribed to but did not enable is not loaded.
- Includes the shell and runtime of Civ6DllLoader 1.5.5 (unchanged, with the loader author's permission); the loader installs itself in the first game.
