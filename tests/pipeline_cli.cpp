// Developer tool: the whole SAMPLE pipeline on a real record with the real engine bundle (fetch, decode, analysis, pads, export).
//   pipeline_cli <engine dir> <cache dir> <export root> <url or /path>
#include "../src/sample/session.h"
#include "../src/sample/spawn_io.h"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <thread>
static void peak_memory()   // the process's peak resident memory (Linux)
{
    std::ifstream f("/proc/self/status");
    std::string l;
    while (std::getline(f, l)) if (l.compare(0, 6, "VmHWM:") == 0) std::printf("peak memory:%s\n", l.c_str() + 6);
}
int main(int argc, char **argv)
{
    if (argc < 5) { std::fprintf(stderr, "usage: pipeline_cli <engine> <cache> <export root> <url>\n"); return 2; }
    cd::PadBank bank;
    cd::SampleSession s(bank);
    s.setIO(cd::spawn_io(argv[1], argv[2]));
    s.setExportRoot(argv[3]);
    const auto t0 = std::chrono::steady_clock::now();
    auto el = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(); };
    s.dig(argv[4], "", std::string("Source: ") + argv[4]);
    std::string last;
    while (true)
    {
        const std::string st = s.status();
        if (st != last) { std::printf("[%6.1f s] %s\n", el(), st.c_str()); last = st; }
        if (s.state() == cd::SampleSession::READY || s.state() == cd::SampleSession::FAILED) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    if (s.state() == cd::SampleSession::FAILED) return 1;
    for (const cd::Pad &p : s.pads())
        std::printf("  %-8s %7.2f-%7.2f  %d bar(s)  %s\n", cd::role_name(p.role), p.start, p.end, p.bars, cd::key_name(p.key).c_str());
    s.exportPads(0xff, 16, "");
    while (s.lastExport().written == 0 && s.lastExport().error.empty()) std::this_thread::sleep_for(std::chrono::milliseconds(50));
    const cd::ExportResult r = s.lastExport();
    std::printf("[%6.1f s] export: %d pads to %s %s\n", el(), r.written, r.folder.c_str(), r.error.c_str());
    peak_memory();
    return r.ok ? 0 : 1;
}
