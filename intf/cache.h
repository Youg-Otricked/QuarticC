#pragma once
#include "compiler.h"
#include <blake3.h>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#include <unistd.h>
namespace cache {
namespace fs = std::filesystem;
inline bool g_disabled = false;
inline std::string to_hex(const uint8_t* p) {
    static const char* d = "0123456789abcdef";
    std::string s;
    for (int i = 0; i < BLAKE3_OUT_LEN; i++) {
        s += d[p[i] >> 4];
        s += d[p[i] & 15];
    }
    return s;
}
class Hasher {
    blake3_hasher h_;

  public:
    Hasher() { blake3_hasher_init(&h_); }
    void num(uint64_t v) { blake3_hasher_update(&h_, &v, sizeof v); }
    void str(std::string_view s) {
        num(s.size());
        blake3_hasher_update(&h_, s.data(), s.size());
    }
    std::string hex() {
        uint8_t o[BLAKE3_OUT_LEN];
        blake3_hasher_finalize(&h_, o, sizeof o);
        return to_hex(o);
    }
};
inline std::string hash_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return "";
    blake3_hasher h;
    blake3_hasher_init(&h);
    char buf[1 << 16];
    while (in.read(buf, sizeof buf) || in.gcount() > 0) blake3_hasher_update(&h, buf, (size_t)in.gcount());
    uint8_t o[BLAKE3_OUT_LEN];
    blake3_hasher_finalize(&h, o, sizeof o);
    return to_hex(o);
}
inline const std::string& tool_id() {
    static const std::string id = std::string("quarticc-") + quarticc_version;
    return id;
}
inline bool is_enabled = true;
inline bool enabled() {
    return is_enabled && !tool_id().empty() && !std::getenv("QC_NO_CACHE");
}
inline fs::path root() {
    if (const char* d = std::getenv("QC_CACHE_DIR")) return d;
    if (const char* h = std::getenv("HOME")) return fs::path(h) / ".cache" / "qc";
    return ".qc-cache";
}
inline fs::path entry(const char* kind, const std::string& key, const char* ext) {
    return root() / kind / key.substr(0, 2) / (key.substr(2) + ext);
}
inline bool store_file(const char* kind, const std::string& key, const char* ext, const std::string& src) {
    std::error_code ec;
    fs::path dst = entry(kind, key, ext);
    fs::create_directories(dst.parent_path(), ec);
    std::string tmp = dst.string() + ".tmp" + std::to_string(getpid());
    fs::copy_file(src, tmp, fs::copy_options::overwrite_existing, ec);
    if (ec) return false;
    fs::rename(tmp, dst, ec);
    return !ec;
}
inline bool fetch_file(const char* kind, const std::string& key, const char* ext, const std::string& dst) {
    std::error_code ec;
    fs::path src = entry(kind, key, ext);
    if (!fs::exists(src, ec)) return false;
    fs::copy_file(src, dst, fs::copy_options::overwrite_existing, ec);
    return !ec;
}
inline bool store_blob(const char* kind, const std::string& key, const char* ext, const std::string& data) {
    std::error_code ec;
    fs::path dst = entry(kind, key, ext);
    fs::create_directories(dst.parent_path(), ec);
    std::string tmp = dst.string() + ".tmp" + std::to_string(getpid());
    {
        std::ofstream o(tmp, std::ios::binary);
        o << data;
        if (!o) return false;
    }
    fs::rename(tmp, dst, ec);
    return !ec;
}
inline bool fetch_blob(const char* kind, const std::string& key, const char* ext, std::string& out) {
    std::ifstream in(entry(kind, key, ext), std::ios::binary);
    if (!in) return false;
    std::ostringstream ss;
    ss << in.rdbuf();
    out = ss.str();
    return true;
}
inline void clean() {
    std::error_code ec;
    fs::remove_all(root(), ec);
}
} // namespace cache
