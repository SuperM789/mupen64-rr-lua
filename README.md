# Mupen64 Lua

[comment]: <> (Second image has to be inline so another approach is used)
[**__\>\> Click here for the most up-to-date version of Mupen64 \<\<__**](https://github.com/mupen64/mupen64-rr-lua/releases/latest/)<br>

This repository contains the the source code for version 1.0.9 of Mupen64, a Nintendo 64 emulator with TAS support, and TASInput plugin.
This repo exists to get this version working with modern tools, savestates and movie files, as well as receiving fixes for critical bugs.


# Building
(This was written having Windows in mind, but it should be possible on Linux as well)
If you want to build Mupen/TASInput on your own, you will need Visual Studio (2017 or 2019 recommended, but 2022 also works) with C++ packages installed. In repository you will find two solutions files `winproject\mupen64\mupen_2017.sln` and `tasinput_plugin\src\DefDI.sln` used to compile Mupen or TASInput respectively. TASInput has yet to be modified here, so you'd only need to compile mupen for this fork.

Open either mupen or tasinput solution, on the top you can select Release or Debug build target, press F5 to compile and run with debugger attached. Binaries are placed inside the respective `bin` folder

# Debugging
You can debug Mupen straight away by running it and placing breakpoints in Visual Studio, but since TASInput is a DLL it needs a host application. The .sln is setup in a way that automatically starts mupen (which you need to compile), however you must move the newly compiled TASInput binary **and .pdb file located in the same directory** to the plugins folder (this might be automated in the future)

# Links
Discord (Mupen64 Server): https://discord.gg/eZXbmguKEq<br>
Releases: DM superm789_5555 on discord for the .exe to replace the original from the authentic 1.0.9 release.

