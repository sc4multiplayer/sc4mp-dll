# SC4MP DLL
A plugin for the PC videogame [SimCity 4](https://en.wikipedia.org/wiki/SimCity_4) that brings multiplayer chat and save status into the game. Uses C++ and the game's GZCOM interfaces through [gzcom-dll](https://github.com/nsgomez/gzcom-dll). Built to work with the [SC4MP Client](https://github.com/sc4multiplayer/sc4mp-client) and [SC4MP Server](https://github.com/sc4multiplayer/sc4mp-server).

# Installation
Comes with the [SC4MP Client](https://github.com/sc4multiplayer/sc4mp-client/releases/latest), which installs it when it starts SimCity 4. To install a build by hand, put `sc4mp.dll` and `sc4mp-dll-ui.dat` in the top of the game's `Plugins` folder.

# Usage
Join a server with the SC4MP Client. What the DLL does is logged to `SC4MP.log` next to it.

# Compiling
Clone with `git clone --recurse-submodules`, then build `src/SC4MP.sln` in Visual Studio (Release, x86). To build `sc4mp-dll-ui.dat` from the UI scripts in `ui`, run `python tools/make-ui-dat.py sc4mp-dll-ui.dat`.
