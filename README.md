<img width="64" height="64" alt="image" src="https://github.com/user-attachments/assets/571613f7-47f6-470a-9142-3ddc300d4aef" />

# OpenSOW
An open source game based on State Of War : Warmonger. Retro-styled RTS game. Fast paced tactical game with huge explosions and massive combats. 

Project also brings some bug fixes, better control over units, QOL & graphic improvements compability on newer hardware/OS, while keeping core gameplay same. And full modding capability of course... 

[![discord](https://img.shields.io/discord/935213241066459196?label=discord)]([https://discord.gg/e4VEdMC2Jw](https://discord.gg/HTX7vdnCbA)) 
[![release](https://img.shields.io/github/v/release/yozozchomutova/OpenSOW)](https://github.com/yozozchomutova/OpenSOW/releases)
[![Github All Releases](https://img.shields.io/github/downloads/yozozchomutova/OpenSOW/total.svg)]()

1. [Install](#install)
2. [Additional features](#additional-features)
3. [Project progress](#project-progress)
4. [Level ruleset](#hardcoded-rulesets-by-level)
5. [Building code](#building-code)
   - [Contributing](#contributing)
   - [Pull requests](#pull-requests)
   - [Modding API](#modding-api)
   
# Install
Download <a href="https://github.com/yozozchomutova/OpenSOW/releases">latest release here</a>. And drop .exe + /OpenSOWData/ folder into your main game folder. You need to have bought own copy of the game, CD or you can get it here:
https://store.steampowered.com/app/748040/State_of_War_Warmonger_%E8%93%9D%E8%89%B2%E8%AD%A6%E6%88%92_Classic_2000/

Launch OpenSOW.exe and press build assets, it will take 1-2 mins. Once finish message shows, you're ready to launch.<br>
In settings change "UI Layout" if Credits/Research numbers are off. And bind turrets to 1-5, if you dont like new bindings (1-5 are now used for unit groups).

Supported versions: 
- 1.3 (CD)
- 1.6 (Steam)

# Additional features
*Some of these features will migrate into standalone mods once modding API/support goes online and will be removed from clean release build.*
Features compared to original game:
### Compability:
- Fully DirectX11 supported (Windows 10/11, Linux/MacOS possible with translation layers)
- Modern libraries for input, sound, JPEG parsing, MPG handling,...

### QOL:
- Advancer: repeated repairs, auto-upgrade
- Queue units order multiple commands while holding SHIFT
- Option to change bindings in settings.
- New shortcuts: Quick send airforce, unit groups, 

### Enemy AI:
- Enemy AI uses meteor storm and carryall airforces.

### Graphics:
- Better looking meteors

# Project progress
Quick summary: Core gameplay mechanics are fully working, there are just UI differences and artifacts that need to be solved.

| Feature | Progress | Notes |
| - | - | - |
| Loading screen | ✅ | |
| Main Menu | 90% | Differences with 1.3V and 1.6v data |
| Settings | 90% | Temporary custom UI |
| Tutorial | ❌ | Replaced with "Level Editor" |
| Briefing | 90% | Temporary custom UI, slight glitches |
| Load level | ✅ | |
| Save+Load game | 95% | Slight UI differences |
| Network game | 80% | Mostly works, random sync issues occurs sometimes |
| Game UI | ✅ | |
| Enemy AI | ✅ | |
| Units moving/shooting | ✅ | |
| Airforce mechanics | ✅ | |
| Buildings | ✅ | |
| Win/Lose mechanics | ✅ | |
| Intro/Outro videos | ❌ | |
| Level videos | 90% | Wrong sizing/position |
| Multi-language support | 20% | Only czech (CD) and English (Steam) |
| Online repository for levels | ❌ | |
| Online repository for mods | ❌ | |
| Internal level editor | 90% | Works, some polishing would be great |
| .edt v2 | 95% | Works for singleplayer, multiplayer and holds all required level data (except videos) |

# Hardcoded rulesets by level
| Level | Rulesets |
| - | - |
| M01 | -Every carryall always drops cargo set 0 (4 units of type 7 and 2 of type 10), ignoring the usual rotation. See Aircraft.cpp:450. <br>-Scripted bonus, once: when your medium factory (type 0x66) has both production lines fully upgraded, you get 8 fighters and 3 carryalls. |
| M03 | -Win: a convoy unit (0x2E) reaches cells x 4–6, y 72–74.<br>-Lose: no convoy units left. The HQ win check is skipped on this level.<br>-Convoy units are always ordered to move to (0xB0, 0x930).<br>-You can't give convoy units move or attack orders.<br>-Enemy AI units only target units, never buildings. |
| M04, M13, M16, M21, M22 | -Win: the enemy has no units and no buildings left.<br>-Destroying the enemy HQ alone does not win.<br>-Lose: your HQ is gone (default). |
| M07 | -When the timer ends: +5000 credits, 2 carryalls (cargo set 11), and "reinforcements" messages.<br>-Your advancer doesn't respawn until those reinforcements arrive. See Building.cpp:832. |
| M08 | -Win: the enemy has no units and no buildings left.<br>-Lose: no convoy units left, or your HQ is gone.<br>-Convoy units in the lower-left area are ordered to move to (0xB90, 0x110).<br>-The other convoy rules from M03 also apply: no player orders, and the enemy AI only targets units.<br>-Destroying the enemy HQ alone does not win. |
| M12 | -When the timer ends: +10000 credits, +2500 research, 6 meteor strikes, 3 bombers, and 3 carryalls (cargo set 16). |
| M17 | -Timer warnings at 20, 10, 5 and 2 minutes left.<br>-When the timer ends: +5000 credits, +5000 research, 2 carryalls (cargo set 10), and messages. |

<i>All of this is in MissionLogic.cpp unless a different file is linked. The convoy order blocks are in Unit.cpp:1882 and PlayerInput.cpp:284, and the units-only AI targeting is in ComputerPlayer.cpp:589.</i>

# Building code
Code gets released after refactor and cleaning the most of messy code.
Requirements:
- Visual Studio 2022
- Windows SDK 10.0
- Visual studio installer -> Desktop development with C++, Game development with C++ (DirectX 11)

## Contributing
Contributions welcomed. Keep in mind that project focuses on minor improvements. If you have new unit/tower/building/anything gameplay related idea, you might want to check [Modding section](#modding-api) instead. Also ask/DM me on discord if you want to contribute, maybe someone is already working on the same thing.

## Pull requests
Read [Contributing](#contributing)

## Modding API
Will be supported soon.<br>
Assets like Textures/Sounds/Levels can be already changed.

API is library with set of functions, allowing you to modify game logic.<br>
Every code mod inherits the `Mod` class from [Mod.h](Game/Mod.h). Start with [ExampleMod](Mods/ExampleMod) or [MeteorStorm](Mods/MeteorStorm).

What a mod can do now (all of it is described in `Mod.h`):
- run code every game tick and frame, draw text
- add its own page to the level editor (`AddEditorPanel`)
- let the player paint a mask over the map (`NewMask`, `MaskBrush`), see [NGE](Mods/NGE)
- draw with its own shaders: masks on the ground (`DrawMask`) and the trees (`SetTreeShader`)
- draw battlefield effects: lights on the ground, bloom, shockwaves, hot air, contact shadows, sprites like smoke (`DrawGround`, `DrawSky`, `DrawEffects`)
- draw anything with a shader over the battlefield (`DrawQuad`) and play its own sounds (`NewSound`), see the weather in [NGE](Mods/NGE/Atmosphere.h)
- add in-between frames to game sprites for smoother animation (`AddInbetweens`) and change building animation speed (`SetBuildingAnimSpeed`), see [SFGen](Mods/SFGen)
- see what happens on the map: explosions, fires, buildings (`GetBlast`, `GetFire`, `GetBuilding`)
- store its own data in `.sowlvl` levels (`OnEditorSave`, `OnEditorLoad`, `OnGameLoad`)

### How to make a code mod
You don't need to build the game. You need [CMake](https://cmake.org/download/) and a C++ compiler (Windows: Visual Studio with "Desktop development with C++").
1. Copy the folder `Mods/ExampleMod` anywhere and rename it.
2. Change `MOD_NAME` in `CMakeLists.txt`, and `ds_name` + `dll_name` in `dataset/dataset.json` (`dll_name` = `MOD_NAME` + `.dll`).
3. Write your code. Your own sprites and sounds go into `dataset/` too, with the same folders as in `Stock_DS`.
4. Build it straight into the game (close the game first):
```
cmake -S . -B build -DSOW_DATA="C:/path/to/OpenSOWData"
cmake --build build --config Release
```
5. Start the game, click **MANAGE DS**, enable the mod (marked `[code]`) and launch. Problems are written to `OpenSOWData/clientLog.txt`.

To share a mod, send its folder from `OpenSOWData`. A mod runs only on the system it was built for, so build it on Linux / macOS as well. Code mods have full access to the computer: enable only those you trust.

| Feature | Progress |
| - | - |
| Mod management | 50% |
| Lifecycle functions | 100% |
| Unit functions | 0% |
| Buildings functions | 0% |
| Airforces functions | 0% |
| Enemy AI functions | 0% |
| Adding customs Shortcuts | 0% |
