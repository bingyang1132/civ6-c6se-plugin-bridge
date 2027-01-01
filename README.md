# c6se 插件桥接

[English](README.en.md)

《文明 VI：风云变幻》模组：让使用 c6se 插件外壳的模组（例如 PhantomJ_M 的[四环上人口](https://steamcommunity.com/sharedfiles/filedetails/?id=3220078106)、[政策卡过期修复](https://steamcommunity.com/sharedfiles/filedetails/?id=3673097433)）和 [Civ6DllLoader](https://github.com/sociometry/Civ6DllLoader) 模组在同一局里一起生效。它本身是一个 Civ6DllLoader 游戏核心插件，加载器已随附。

版本 0.3.0。创意工坊：<https://steamcommunity.com/sharedfiles/filedetails/?id=3858593430>

## 为什么需要它

- c6se 模组自带 c6se 插件外壳。游戏把外壳当作“风云变幻”的游戏核心加载，外壳再加载各个模组 `Binaries\Win64\c6se\` 文件夹里的插件。
- 只要启用了任何一个 Civ6DllLoader 游戏核心插件，Civ6DllLoader 就会接管游戏核心的加载，外壳不再被加载。c6se 模组于是悄悄失效，游戏里没有任何提示。
- 本模组启动 c6se 模组自带的外壳，插件原样运行，一个字节都不改。外壳在 Civ6DllLoader 里照常加载和管理这些插件。

## 效果

- 四环上人口、政策卡过期修复这类 c6se 模组，可以和 Civ6DllLoader 模组（例如[文明6性能优化（完整版）](https://steamcommunity.com/sharedfiles/filedetails/?id=3856548507)、[屏蔽AI外交弹窗](https://steamcommunity.com/sharedfiles/filedetails/?id=3858000134)）同局生效。
- 只加载本局启用的模组里的 c6se 插件，订阅了但没启用的模组不会被加载。插件必须在它所属模组的 `Binaries\Win64\c6se\` 文件夹里，模组文件夹里要有带 id 的 `.modinfo`；看不出属于哪个模组的插件也不加载，日志里会写一行。
- 用的是玩家自己订阅的 c6se 模组文件。本模组不附带任何 c6se 模组的文件。
- 退出到主菜单时卸载这些插件，下一局重新加载。
- 支持 2026 年 12 月 31 日及以后更新过的 c6se 模组，更早的版本需要先更新。

## 安装

1. 订阅你想用的 c6se 模组。然后二选一：
   - 在创意工坊订阅本模组（链接见本页开头）；
   - 或从 [Releases](https://github.com/bingyang1132/civ6-c6se-plugin-bridge/releases) 下载 `C6SEBridge-0.3.0.zip`，把里面的 `C6SEBridge` 文件夹解压到游戏的 Mods 文件夹（`文档\My Games\Sid Meier's Civilization VI\Mods\`）。解压后应是 `Mods\C6SEBridge\C6SEBridge.modinfo`。如果多了一层文件夹（例如 `Mods\C6SEBridge-版本号\C6SEBridge\`），加载器找不到插件：模组能启用，但不生效。
2. 在游戏的“额外内容”里启用 “c6se 插件桥接”、你要用的 c6se 模组和 Civ6DllLoader 模组。
3. 开一局（新游戏或读档都行）。还没装过加载器的，第一次会自动装好 Civ6DllLoader 并提示重启游戏，重启一次即可，以后加载器会自动更新。主菜单右上角齿轮面板里的“启用游戏核心插件”要勾上。
4. 已经装过加载器的（主菜单右上角有齿轮按钮）：启用后完全退出游戏，再重新启动。

c6se 模组不用停用：它们和本模组一起启用时，加载器照样会自动安装。

## 什么时候不生效

- 只支持 Steam 版文明6 1.0.12.74 的“风云变幻”规则集。
- 不支持 Community Extension（社区扩展）：启用它时本模组不做任何事。
- 本局启用的模组里没有带 c6se 外壳的模组时，本模组什么都不做。
- 有任何对不上时，本模组什么都不做，原因写在日志 C6SEBridge.log 里，游戏照常运行。这时 c6se 模组也不生效。

日志：`%LOCALAPPDATA%\Firaxis Games\Sid Meier's Civilization VI\Logs\C6SEBridge.log`（同样的内容也会写进同一文件夹的 `Civ6DllLoader_Loader.log`，前缀 `[C6SEBridge]`）。

- 正常时每局有一行 `===== C6SEBridge 0.3.0: OnLoad =====`，每个 c6se 插件文件夹一行 `c6se folder …`：本局启用的模组写 `active; left to the shell`，没启用的写 `not active in this game; its DLLs are hidden from the shell`。
- 不生效时有一行 `NOT running the c6se shell - …`，后面写着原因。

## 兼容性和注意事项

- 联机没有测试过；联机时所有玩家需要启用相同的模组。
- 本模组不往存档里写任何东西，随时可以开关；c6se 模组自己对存档的影响不变。
- 不替换任何界面文件，也不改游戏规则数据。
- 本模组只管 c6se 模组。其他不基于 Civ6DllLoader、整体替换游戏核心的 DLL 模组不在本模组的范围内，和 Civ6DllLoader 模组同时启用时不保证生效。
- 本模组不是 c6se 或上面这些 c6se 模组的一部分，那些模组的作者不负责本模组；遇到问题请在本仓库提 issue，或在创意工坊页面反馈。

## 致谢

- c6se 插件外壳和四环上人口（Workable 4th Ring）、政策卡过期修复（Policy Obsolescence Tweaks）都是 PhantomJ_M 的作品，本模组运行的就是这些外壳和插件。感谢 PhantomJ_M。
- 感谢 Civ6DllLoader 的作者 [sociometry](https://github.com/sociometry)。薄壳和加载器本体经加载器作者同意随附（原样未改，见 [THIRD_PARTY_Civ6DllLoader.txt](THIRD_PARTY_Civ6DllLoader.txt)）：<https://github.com/sociometry/Civ6DllLoader>。
- 感谢 Claude 的协助。此致谢仅针对这份工作本身，不代表对任何公司的认可。

## 从源码构建

需要：Visual Studio 2022 或 Build Tools（C++ x64）、[Civ6DllLoader 1.5.5](https://github.com/sociometry/Civ6DllLoader/releases) 的发布包（解压即可；`SDK\HookAPI.h` 不随本仓库分发，sha256 `e1c74f2e8800b07c107e499a3d6ce1c6ed8f7fd94d319995619b354b016ae8f5`）。

```
build.cmd <解压目录>\SDK
```

`build.cmd` 核对加载器文件的 sha256，检查模组 id 与加载器接入的 SQL 一致，编译插件，组装 `out\Mods\C6SEBridge\`（复制到游戏的 Mods 文件夹即可）。本仓库不含测试。

## 目录

| 路径 | 内容 |
|---|---|
| `src/` | 插件源码、版本资源 |
| `mod/` | 模组文件夹模板：modinfo、加载器接入用的 `Config/C6SEBridge_LoaderShell.sql` |
| `build.cmd` | 构建并组装模组文件夹 |

## 许可

本模组与 Firaxis Games、2K 没有关联，也未经其认可；仓库和发布包里不含任何游戏文件，也不含任何 c6se 模组的文件。

MIT（[LICENSE](LICENSE)）。不包括随附的两个 Civ6DllLoader 文件，见 [THIRD_PARTY_Civ6DllLoader.txt](THIRD_PARTY_Civ6DllLoader.txt)。
