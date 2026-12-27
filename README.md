# Unlimited BuckMe Capacity

By p0nx77

Raises the BuckMe checking cap in GTA VI story mode. The default is $2,147,483,647. The configured cap applies automatically when a save with an active BuckMe account loads, including Chapter 1.

## Install

Requires GTA VI build 1.0.2.1 on VODKA with VISE.

1. Close GTA VI and remove the previous buckme-limit.asi if installed.
2. Extract the mod ZIP into the VODKA folder. Both BuckMe Capacity.asi and BuckMe Capacity.ini go in its plugins folder.
3. Start GTA VI and load your save.

Set MaxBalance in BuckMe Capacity.ini to any whole dollar value from 1 to 2147483647. Restart the game after editing it. If you lower the cap below your current balance, deposits wait until you have room.

## Build from source

Install Visual Studio 2022 Build Tools with the C++ x64 tools and the Windows SDK. From the repository root, run the following in PowerShell.

    .\Build.ps1

The script creates the ASI and INI package under release. Run the offline tests with the default INI to check the packaged plugin against a simulated VISE host.

    .\tests\Run.cmd ".\build\package\plugins\BuckMe Capacity.asi" 2147483647

The project includes the VISE 1.0.0 SDK header and its MIT license. [VISE 1.0.0](https://github.com/letilav0/VISE/tree/v1.0.0)
