@echo off
rem Builds bin\Pacman.exe with MinGW-w64 g++ (no Visual Studio C++ workload needed).
if not exist bin mkdir bin
g++ -std=c++17 -O2 -mwindows -static -DNOMINMAX main.cpp window.cpp Game.cpp DrawMap.cpp Audio.cpp -o bin\Pacman.exe -lwinmm -lgdi32 -luser32
