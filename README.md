<img width="64" height="64" alt="image" src="https://github.com/user-attachments/assets/571613f7-47f6-470a-9142-3ddc300d4aef" />

# OpenSOW
An open source game based on State Of War : Warmonger. Retro-styled RTS game. Fast paced tactical game with huge explosions and massive combats. 

# Install
Download <a href="https://github.com/yozozchomutova/OpenSOW/releases">latest release here</a>. And drop .exe + /OpenSOWData/ folder into your main game folder. You need to have bought own copy of the game, CD or you can get it here:
https://store.steampowered.com/app/748040/State_of_War_Warmonger_%E8%93%9D%E8%89%B2%E8%AD%A6%E6%88%92_Classic_2000/

Launch OpenSOW.exe and press build assets, it will take 1-2 mins. Once finish message shows, you're ready to launch.<br>
In settings change "UI Layout" if Credits/Research numbers are off. And bind turrets to 1-5, if you dont like new bindings (1-5 are now used for unit groups).

Supported versions: 
- 1.3 (CD)
- 1.6 (Steam)

# Additional features
Compability:
- Fully DirectX11 supported (Windows 10/11, Linux/MacOS possible with translation layers)
- Modern libraries for input, sound, JPEG parsing, MPG handling,...

Better controls:
- Advancer automatic repeated repairs
- Advancer continues upgrading once upgrading level finished (and if available).
- Queue units commands while holding SHIFT
- Option to shut annoying "Advancer disengaged"
- Option to change bindings in settings.
- New shortcut: SHIFT + E-U selects airforce.
- New shortcut: 1-5 Select unit group. Hold CTRL + 1-5 to store selected units into group
- New shortcut: CTRL + W select same unit types visible on screen.

Enemy AI:
- Enemy AI uses meteor storm and carryall airforces.

Graphics:
- Meteorites off-screen spawn and faster fall
- Unit destinations - you see tile spot they're moving towards / targeted unit / upgrading/repairing unit for advancer.

# Known bugs
- CPU rendering, will be fixed after code rewrite.
- Satellite protection label.
- Turrets explode more than they should.

# Project progress
Quick summary: Core gameplay mechanics are fully working, there are just UI differences and artifacts that need to be solved.

| Feature | Progress | Notes |
| - | - | - |
| Loading screen | 100% | |
| Main Menu | 90% | Differences with 1.3V and 1.6v data |
| Settings | 90% | Temporary custom UI |
| Tutorial | 15% | Might skip |
| Briefing | 90% | Temporary custom UI, slight glitches |
| Load level | 95% | Sometimes gives false error -> Press ESC to ignore it and load level. |
| Save+Load game | 95% | Slight UI differences |
| Network game | 15% | |
| Game UI | 100% | Slight UI glitches can occur |
| Enemy AI | 100% | |
| Units moving/shooting | 99% | |
| Airforce mechanics | 100% | |
| Buildings | 100% | |
| Win/Lose mechanics | 100% | |
| Win/Lose screen+stats | 100% | |
| Intro/Outro videos | 5% | Might skip |
| Level videos | 90% | Wrong sizing/position |
| Multi-language support | 20% | Only czech (CD) and English (Steam) |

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
Will be supported soon.<br>
Assets like Textures/Sounds/Levels can be already changed.

# Building code
Code gets released after refactor and cleaning the most of messy code.
Requirements:
- Visual Studio 2019/2022
- Windows SDK 10.0
- Visual studio installer -> Desktop development with C++, Game development with C++ (DirectX 11)

# Contributions
Contributions welcomed, Pull requests opened...

# Discord
Invite link: https://discord.gg/HTX7vdnCbA
