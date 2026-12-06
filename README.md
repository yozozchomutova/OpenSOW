# OpenSOW
An open source game based on State Of War : Warmonger. Retro-styled RTS game about capturing buildings and wiping out whole enemy base...

# Install
Download latest release and drop .exe into your main game folder. You need to have own copy of the game, you can get it here:
https://store.steampowered.com/app/748040/State_of_War_Warmonger_%E8%93%9D%E8%89%B2%E8%AD%A6%E6%88%92_Classic_2000/

Launch .exe.

Supported versions: 
- 1.3 (CD)
- 1.6 (Steam)

# Progress
Quick summary: Core gameplay mechanics are fully working, there are just UI differences and artifacts that need to be solved.

| Feature | Progress | Notes |
| - | - | - |
| Loading screen | 100% | |
| Main Menu | 80% | Differences with 1.3V and 1.6v data |
| Settings | 90% | Temporary custom UI |
| Tutorial | 15% | |
| Briefing | 90% | Temporary custom UI, slight glitches |
| Load level | 95% | Sometimes gives false error -> Press ESC to ignore it and load level. |
| Save+Load game | 95% | Slight UI differences |
| Network game | 15% | |
| Game UI | 100% | Slight UI glitches can occur |
| Enemy AI | 100% | |
| Units moving/shooting | 100% | |
| Airforce mechanics | 100% | |
| Buildings | 100% | |
| Win/Lose mechanics | 100% | |
| Win/Lose screen+stats | 100% | |
| Intro/Outro videos | 5% | |
| Level videos | 90% | Wrong sizing/position |

# Improvements over original
Compability:
- Fully DirectX11 supported (Windows 10/11, Linux/MacOS possible with translation layers)
- Modern libraries for input, sound, JPEG parsing, MPG handling,...

Better controls:
- Advancer automatic repeated repairs
- Advancer reinitiates upgrading once upgrading finished.
- Queue units commands while holding SHIFT
- Option to shut annoying "Advancer disengaged"
- New shortcut: SHIFT + 1-5 selects airforce.

Enemy AI:
- Enemy AI uses meteor storm and carryall airforces.

# Known bugs
- Satellite protection label missing
- Credits/Resarch numbers slightly off on 1.6V dataset.

# Special ruleset by level (hardcoded)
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

# Modding
Fully supported

# Building
Requirements:
- Visual Studio 2019/2022
- Windows SDK 10.0
- Visual studio installer -> Desktop development with C++, Game development with C++ (DirectX 11)

# Contributions
Contributions welcomed, Pull requests opened...

# Discord
Invite link: https://discord.gg/HTX7vdnCbA
