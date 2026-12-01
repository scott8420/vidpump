#include "model/Settings.hpp"

#include <json.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>

// model/Settings.cpp -- settings <-> JSON, clamped. No GTK.

namespace vidpump::model {

using nlohmann::json;
namespace fs = std::filesystem;

const std::vector<std::string>& presets() {
    static const std::vector<std::string> p = {"veryfast", "faster", "fast", "medium", "slow", "slower"};
    return p;
}

std::string crf_words(int crf) {
    if (crf <= 17) return "as good as the original -- big files";
    if (crf <= 19) return "near the original";
    if (crf <= 21) return "very good -- the usual choice";
    if (crf <= 23) return "good -- smaller files";
    if (crf <= 25) return "fair -- small files, softer picture";
    return "rough -- smallest files";
}

std::string preset_words(std::string_view p) {
    if (p == "veryfast") return "quickest, biggest files";
    if (p == "faster")   return "quick, bigger files";
    if (p == "fast")     return "fairly quick";
    if (p == "medium")   return "balanced";
    if (p == "slow")     return "smaller files, takes longer -- the usual choice";
    if (p == "slower")   return "smallest files, takes much longer";
    return "";
}

Settings sanitized(Settings s) {
    s.crf = std::clamp(s.crf, kCrfMin, kCrfMax);
    const auto& p = presets();
    if (std::find(p.begin(), p.end(), s.preset) == p.end()) s.preset = "slow";
    if (s.place == Place::Folder && s.folder.empty()) s.place = Place::Beside;
    return s;
}

std::string to_json(const Settings& s) {
    json j = {
        {"version", 1},
        {"crf", s.crf},
        {"preset", s.preset},
        {"place", s.place == Place::Folder ? "folder" : "beside"},
        {"folder", s.folder},
        {"replace_original", s.replace_original},
        {"drop_image_subs", s.drop_image_subs},
    };
    return j.dump(2) + "\n";
}

Settings from_json(std::string_view text, std::string* note) {
    Settings s;
    json j;
    try {
        j = json::parse(text);
    } catch (const std::exception&) {
        if (note) *note = "settings file unreadable -- using the defaults";
        return s;
    }
    if (!j.is_object()) {
        if (note) *note = "settings file is not an object -- using the defaults";
        return s;
    }
    auto get_int = [&](const char* k, int& out) {
        if (auto it = j.find(k); it != j.end() && it->is_number_integer()) out = it->get<int>();
    };
    auto get_str = [&](const char* k, std::string& out) {
        if (auto it = j.find(k); it != j.end() && it->is_string()) out = it->get<std::string>();
    };
    auto get_bool = [&](const char* k, bool& out) {
        if (auto it = j.find(k); it != j.end() && it->is_boolean()) out = it->get<bool>();
    };
    get_int("crf", s.crf);
    get_str("preset", s.preset);
    std::string place;
    get_str("place", place);
    s.place = place == "folder" ? Place::Folder : Place::Beside;
    get_str("folder", s.folder);
    get_bool("replace_original", s.replace_original);
    get_bool("drop_image_subs", s.drop_image_subs);
    const Settings clean = sanitized(s);
    if (note && !(clean == s)) *note = "a setting was out of range and was fixed";
    return clean;
}

Settings load_settings(const std::string& path, std::string* note) {
    std::ifstream f(path);
    if (!f) return Settings{};
    std::stringstream ss;
    ss << f.rdbuf();
    return from_json(ss.str(), note);
}

bool save_settings(const std::string& path, const Settings& s, std::string* err) {
    std::error_code ec;
    const fs::path p(path);
    if (p.has_parent_path()) fs::create_directories(p.parent_path(), ec);
    const std::string tmp = path + ".tmp";
    {
        std::ofstream f(tmp, std::ios::trunc);
        if (!f) { if (err) *err = "can't write " + tmp; return false; }
        f << to_json(s);
        if (!f) { if (err) *err = "write failed: " + tmp; return false; }
    }
    fs::rename(tmp, path, ec);
    if (ec) { if (err) *err = ec.message(); return false; }
    return true;
}

}  // namespace vidpump::model
