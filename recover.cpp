// recover.cpp - restore a directory destroyed by wipe.cpp
// build: g++ -std=c++17 -O2 -o recover recover.cpp
#include <algorithm>
#include <cctype>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

namespace fs = std::filesystem;

struct Row {
    char               type = 'F';
    uintmax_t          size = 0;
    unsigned long long inode = 0;
    unsigned int       mode = 0;
    std::string        rel;
};

static std::string unescape_mount(const std::string& s) {
    std::string o; o.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '\\' && i + 3 < s.size()
            && std::isdigit((unsigned char)s[i+1])
            && std::isdigit((unsigned char)s[i+2])
            && std::isdigit((unsigned char)s[i+3])) {
            o += (char)std::stoi(s.substr(i + 1, 3), nullptr, 8);
            i += 3;
        } else o += s[i];
    }
    return o;
}

// longest mount point that is a parent of p, only if it is an ext* filesystem
static std::string device_for(const fs::path& p) {
    char rp[PATH_MAX];
    if (!::realpath(p.c_str(), rp)) return {};
    std::string canon(rp);

    std::ifstream m("/proc/mounts");
    std::string line, best, besttype;
    size_t bestlen = 0;
    while (std::getline(m, line)) {
        std::istringstream is(line);
        std::string dev, mp, type;
        if (!(is >> dev >> mp >> type)) continue;
        mp = unescape_mount(mp);
        if (mp.empty()) continue;
        bool match = (mp == "/") ||
                     (canon.size() > mp.size() && canon.compare(0, mp.size(), mp) == 0
                      && canon[mp.size()] == '/');
        if (match && mp.size() > bestlen) { best = dev; besttype = type; bestlen = mp.size(); }
    }
    if (best.empty() || best[0] != '/') return {};
    if (besttype.rfind("ext", 0) != 0) return {};
    return best;
}

static bool run(const std::string& cmd) { return std::system(cmd.c_str()) == 0; }

static bool dump_inode(const std::string& dev, unsigned long long ino, const fs::path& dest) {
    std::ostringstream c;
    c << "debugfs -R 'dump <" << ino << "> \"" << dest.generic_string() << "\"' '"
      << dev << "' >/dev/null 2>&1";
    return run(c.str());
}

int main(int argc, char** argv) {
    bool lsdel = false;
    std::string manifest, target;

    std::vector<std::string> args(argv + 1, argv + argc);
    std::vector<std::string> pos;
    for (size_t i = 0; i < args.size(); ++i) {
        if (args[i] == "--lsdel") lsdel = true;
        else if (args[i] == "--manifest" && i + 1 < args.size()) manifest = args[++i];
        else pos.push_back(args[i]);
    }

    if (manifest.empty() && !pos.empty()) { manifest = pos[0]; pos.erase(pos.begin()); }
    if (!pos.empty()) target = pos[0];
    if (manifest.empty()) {
        std::cerr << "usage: recover --manifest <dir>/manifest.tsv [--target DIR]\n"
                     "       recover --lsdel <DIR>\n";
        return 1;
    }
    if (::geteuid() != 0) std::cerr << "warning: not root, debugfs will likely fail\n";

    // ---- lsdel mode: no manifest, brute scan of the free list ----
    if (lsdel) {
        fs::path root = fs::canonical(target.empty() ? "." : target);
        std::string dev = device_for(root);
        if (dev.empty()) { std::cerr << "not an ext2/3/4 mount point: " << root << "\n"; return 1; }

        std::string tmp = "/tmp/lsdel.txt";
        if (!run("debugfs -R lsdel '" + dev + "' > " + tmp + " 2>/dev/null")) {
            std::cerr << "debugfs failed\n"; return 1;
        }
        std::ifstream in(tmp);
        std::string line;
        std::getline(in, line);   // header
        int n = 0;
        while (std::getline(in, line)) {
            std::istringstream is(line);
            unsigned long long ino = 0;
            if (!(is >> ino)) continue;
            fs::path dest = "/tmp/lsdel-out/" + std::to_string(ino);
            fs::create_directories(dest.parent_path());
            if (dump_inode(dev, ino, dest)) { std::cout << "recovered inode " << ino << "\n"; ++n; }
        }
        std::cout << "done, " << n << " object(s) in /tmp/lsdel-out\n";
        return 0;
    }

    // ---- manifest mode ----
    std::ifstream in(manifest);
    if (!in) { std::cerr << "cannot open manifest\n"; return 1; }

    std::vector<Row> rows;
    std::string root_line, line;
    while (std::getline(in, line)) {
        if (line.rfind("#root\t", 0) == 0) { root_line = line.substr(6); continue; }
        if (line.empty() || line[0] == '#') continue;
        std::istringstream is(line);
        Row r;
        std::string sz, ino, mo;
        if (!std::getline(is, sz, '\t')) continue;
        std::getline(is, sz, '\t');
        std::getline(is, ino, '\t');
        std::getline(is, mo, '\t');
        std::getline(is, line, '\t');          // mtime
        std::getline(is, r.rel);
        if (r.rel.empty()) continue;
        r.type  = sz.empty() ? 'F' : (line.empty() ? 'F' : 'F');
        r.size  = std::strtoull(sz.c_str(), nullptr, 10);
        r.inode = std::strtoull(ino.c_str(), nullptr, 10);
        r.mode  = (unsigned)std::strtoul(mo.c_str(), nullptr, 10);
        rows.push_back(r);
    }
    // fix type column from first field
    {
        std::ifstream in2(manifest);
        size_t i = 0;
        while (std::getline(in2, line) && i < rows.size()) {
            if (line.empty() || line[0] == '#') continue;
            if (line[0] == 'D') rows[i].type = 'D';
            ++i;
        }
    }

    fs::path root = target.empty() ? fs::path(root_line) : fs::path(target);
    std::error_code ec;
    root = fs::canonical(root, ec);
    if (ec) { std::cerr << "target root gone: " << (target.empty() ? root_line : target) << "\n"; return 1; }

    std::string dev = device_for(root);
    if (dev.empty()) { std::cerr << "root is not on an ext2/3/4 filesystem\n"; return 1; }
    std::cout << "device: " << dev << "\nroot: " << root << "\n\n";

    // dirs shallowest-first, files by size descending (biggest = most to lose)
    std::vector<Row> dirs, files;
    for (auto& r : rows) (r.type == 'D' ? dirs : files).push_back(r);
    std::sort(dirs.begin(), dirs.end(), [](const Row& a, const Row& b) { return a.rel < b.rel; });
    std::sort(files.begin(), files.end(), [](const Row& a, const Row& b) { return a.size > b.size; });

    for (auto& d : dirs) { fs::create_directories(root / d.rel, ec); fs::permissions(root / d.rel, fs::perms(d.mode & 07777), fs::perm_options::replace, ec); }

    size_t ok = 0, partial = 0, lost = 0;
    for (auto& f : files) {
        fs::path dest = root / f.rel;
        if (fs::exists(dest)) continue;
        fs::create_directories(dest.parent_path(), ec);
        if (!dump_inode(dev, f.inode, dest)) { ++lost; std::cerr << "LOST     " << f.rel << "\n"; continue; }
        struct stat st {};
        if (::stat(dest.c_str(), &st) != 0) { ++lost; continue; }
        if ((uintmax_t)st.st_size != f.size) { ++partial; std::cerr << "PARTIAL  " << f.rel
            << "  got " << st.st_size << " of " << f.size << " (inode reused)\n"; }
        else ++ok;
        fs::permissions(dest, fs::perms(f.mode & 07777), fs::perm_options::replace, ec);
    }

    std::cout << "\nintact  : " << ok
              << "\npartial : " << partial
              << "\nlost    : " << lost << "\n";
    return 0;
}