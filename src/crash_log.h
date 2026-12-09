// Diagnostics for unexplained game exits: serious exceptions and process detach go to gothic_d3d12.log.
#pragma once
void InstallCrashLog();                 // vectored handler, logs (never handles) the first few serious exceptions
void LogProcessDetach(void* reserved);  // from DllMain: reserved != null means the process is exiting
