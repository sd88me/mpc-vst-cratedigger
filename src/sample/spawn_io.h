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

// Runs a program (no LD_PRELOAD) and hands over each line it prints, as tab separated fields. Returns its exit code, or -1. cancel: stops it.
int run_lines(const std::vector<std::string> &args, const std::function<void(const std::vector<std::string> &)> &line, const std::atomic<bool> &cancel);

// the drives with room for music: every mounted drive under /media and /sdcard, and the internal drive `docs` is on
std::vector<std::string> music_roots(const std::string &docs);

// the folder exports go in: the MPC's own documents folder on its internal drive, else `fallback`
std::string documents_folder(const std::string &fallback);

} // namespace cd
