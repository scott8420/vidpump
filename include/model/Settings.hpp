#pragma once
// model/Settings.hpp -- Vidpump's settings: the recipe's knobs and where the
// finished files go. GTK-free: plain struct, JSON in and out, every value
// clamped on the way in so a hand-edited or old file can't make a bad
// command. The UI resolves the path (~/.config/vidpump/settings.json) and
// hands the model a string -- the seam.

#include <string>
#include <string_view>
#include <vector>

namespace vidpump::model {

enum class Place {
    Beside,    // next to the original (default)
    Folder,    // all in one folder
};

struct Settings {
    int         crf    = 20;        // libx264 quality: lower = better + bigger
    std::string preset = "slow";    // libx264 speed / size trade
    Place       place  = Place::Beside;
    std::string folder;             // for Place::Folder
    bool        replace_original = false;   // done -> original to the Trash, output takes its name
    bool        drop_image_subs  = false;   // leave PGS / VobSub / DVB out

    bool operator==(const Settings&) const = default;
};

inline constexpr int kCrfMin = 16, kCrfMax = 28;

// libx264's presets Vidpump offers, fastest first.
const std::vector<std::string>& presets();

// Words for the settings page.
std::string crf_words(int crf);              // 18 -> "near the original", 23 -> "smaller files"...
std::string preset_words(std::string_view);  // "slow" -> "smaller files, takes longer"

// Clamp and fix: crf into range, an unknown preset -> "slow", Folder with
// no folder -> Beside.
Settings sanitized(Settings s);

// JSON. from_json never fails: a missing / broken file or field is the
// default for that field (and *note says what was off, if anything).
std::string to_json(const Settings& s);
Settings    from_json(std::string_view text, std::string* note = nullptr);

// File I/O (tmp + rename on save). load of a missing file = defaults.
Settings load_settings(const std::string& path, std::string* note = nullptr);
bool     save_settings(const std::string& path, const Settings& s, std::string* err = nullptr);

}  // namespace vidpump::model
