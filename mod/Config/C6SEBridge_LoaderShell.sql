-- c6se Plugin Bridge: first-time install of the bundled Civ6DllLoader (ASCII only).
-- PackageId must be this mod's id (the <Mod id> of the modinfo). While the loader is not installed yet, the game loads
-- this mod's Binaries/Win64/GameCore_XP2_Shell_FinalRelease.dll once: it installs the loader and asks for a restart.
-- Once the loader is installed it loads the game's own GameCore, so the shell is not loaded again. If several mods
-- that carry the loader are enabled, the last one wins, which is fine: the shell file is the same in all of them.
-- LoadOrder 100 runs after the GameCores line of the c6se mods, so the loader is installed with them enabled too.
-- https://github.com/sociometry/Civ6DllLoader and THIRD_PARTY_Civ6DllLoader.txt
UPDATE GameCores SET PackageId = '943f27a7-8a7b-4cbc-aac5-0496de1c119a', DllPrefix = 'GameCore_XP2_Shell' WHERE GameCore = 'Expansion2';
