// wipe.cpp - recursive destroyer for a target directory
// build: g++ -std=c++17 -O2 -o wipe wipe.cpp
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

namespace fs = std::filesystem;

struct Entry {
    fs::path           abs;
    std::string        rel;
    bool               dir   = false;
    uintmax_t          size  = 0;
    unsigned long long inode = 0;
    unsigned int       mode  = 0;
    long long          mtime = 0;
};

static int depth_of(const std::string& s) {
    return (int)std::count(s.begin(), s.end(), '/');
}

static bool overwrite_file(const fs::path& p, uintmax_t size, int passes) {
    if (size == 0) return true;
    int fd = ::open(p.c_str(), O_WRONLY);
    if (fd < 0) return false;
    static std::vector<char> buf(1 << 20);   // zero-filled
    for (int pass = 0; pass < passes; ++pass) {
        if (::lseek(fd, 0, SEEK_SET) != 0) { ::close(fd); return false; }
        uintmax_t left = size;
        while (left > 0) {
            size_t n = (size_t)std::min<uintmax_t>(left, buf.size());
            if (::write(fd, buf.data(), n) != (ssize_t)n) { ::close(fd); return false; }
            left -= n;
        }
        ::fsync(fd);
    }
    ::close(fd);
    return true;
}

int main(int argc, char** argv) {
    std::string target = ".";
    std::string manifest_dir;
    bool dry = false;
    int  passes = 1;

    std::vector<std::string> args(argv + 1, argv + argc);
    std::vector<std::string> pos;
    for (size_t i = 0; i < args.size(); ++i) {
        if (args[i] == "--dry-run")                    dry = true;
        else if (args[i] == "--passes" && i + 1 < args.size()) passes = std::max(1, std::stoi(args[++i]));
        else if (args[i] == "--manifest" && i + 1 < args.size()) manifest_dir = args[++i];
        else pos.push_back(args[i]);
    }
    if (!pos.empty()) target = pos[0];

    std::error_code ec;
    fs::path root = fs::absolute(target, ec);
    if (ec || !fs::exists(root)) { std::cerr << "no such directory: " << target << "\n"; return 1; }
    root = fs::canonical(root, ec);
    if (ec) { std::cerr << "cannot canonicalise: " << target << "\n"; return 1; }

    // ---- 1. record everything before touching it ----
    std::vector<Entry> entries;
    for (auto it = fs::recursive_directory_iterator(root, fs::directory_options::skip_permission_denied);
         it != fs::recursive_directory_iterator(); ++it) {
        struct stat st {};
        if (::lstat(it->path().c_str(), &st) != 0) continue;
        std::error_code e2;
        std::string rel = fs::relative(it->path(), root, e2).generic_string();
        if (e2) continue;

        Entry en;
        en.abs   = it->path();
        en.rel   = rel;
        en.dir   = S_ISDIR(st.st_mode);
        en.size  = (uintmax_t)st.st_size;
        en.inode = (unsigned long long)st.st_ino;
        en.mode  = st.st_mode;
        en.mtime = (long long)st.st_mtime;
        entries.push_back(std::move(en));
    }

    if (manifest_dir.empty()) {
        char t[64]; std::time_t now = std::time(nullptr);
        std::strftime(t, sizeof t, "/tmp/wipe-%Y%m%d-%H%M%S", std::localtime(&now));
        manifest_dir = t;
    }
    fs::create_directories(manifest_dir, ec);
    fs::path manifest = fs::path(manifest_dir) / "manifest.tsv";

    {
        std::ofstream out(manifest);
        if (!out) { std::cerr << "cannot write manifest\n"; return 1; }
        out << "#root\t" << root.generic_string() << "\n";
        out << "#type\tsize\tinode\tmode\tmtime\trelpath\n";
        for (auto& e : entries)
            out << (e.dir ? 'D' : 'F') << '\t' << e.size << '\t' << e.inode << '\t'
                << e.mode << '\t' << e.mtime << '\t' << e.rel << '\n';
    }

    std::cout << "target   : " << root.generic_string() << "\n"
              << "entries  : " << entries.size() << "\n"
              << "manifest : " << manifest.generic_string() << "\n"
              << "passes   : " << passes << (dry ? "  [dry run]" : "") << "\n\n";

    if (dry) return 0;

    // ---- 2. delete deepest first ----
    std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) {
        int da = depth_of(a.rel), db = depth_of(b.rel);
        if (da != db) return da > db;
        return a.rel > b.rel;
    });

    size_t okf = 0, okd = 0, fail = 0;
    for (auto& e : entries) {
        std::error_code e3;
        if (!e.dir) overwrite_file(e.abs, e.size, passes);
        fs::remove(e.abs, e3);
        if (e3) { ++fail; std::cerr << "FAIL " << e.rel << " : " << e3.message() << "\n"; }
        else if (e.dir) ++okd; else ++okf;
    }

    std::cout << "\nfiles removed : " << okf
              << "\ndirs removed  : " << okd
              << "\nfailures      : " << fail << "\n"
              << "manifest kept : " << manifest.generic_string() << "\n";
    return fail ? 2 : 0;
}