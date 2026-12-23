// Crate Digger SAMPLE tab: the real SessionIO. Fetch runs the engine bundle's Python on bin/cd_fetch.py (yt-dlp, whole record, kept
// compressed in the cache); decode runs its ffmpeg into a pipe. Both through posix_spawn (no fork() inside the MPC) and without
// LD_PRELOAD (a Force's MockbaMod hook is for MPC itself).
#pragma once
#include "session.h"

#include <string>

namespace cd {

// engine: the folder holding bin/ffmpeg, bin/python3/bin/python3.11, bin/yt-dlp and bin/cd_fetch.py. cache: where records are kept
// (created; the newest `keep` are kept).
// script: cd_fetch.py ("": engine/bin/cd_fetch.py); Python reads it, so it may sit on a drive that cannot run programs.
SessionIO spawn_io(const std::string &engine, const std::string &cache, int keep = 12, const std::string &script = "");

// the folder exports go in: the MPC's own documents folder on its internal drive, else `fallback`
std::string documents_folder(const std::string &fallback);

} // namespace cd
