#pragma once
#include <cstdio>

// Register only for the interactive executable, after its private log opens.
void InstallCrashMarker(FILE* file);
void RemoveCrashMarker();
