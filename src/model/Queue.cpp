#include "model/Queue.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <set>

// model/Queue.cpp -- the list, the verbs, folders. No GTK.

namespace vidpump::model {

namespace fs = std::filesystem;

const char* job_state_name(JobState s) {
    switch (s) {
        case JobState::Probing:    return "probing";
        case JobState::Unreadable: return "unreadable";
        case JobState::Waiting:    return "waiting";
        case JobState::Ready:      return "ready";
        case JobState::Skipped:    return "skipped";
        case JobState::Running:    return "running";
        case JobState::Done:       return "done";
        case JobState::Failed:     return "failed";
    }
    return "?";
}

std::optional<Job> Queue::get(const Id& id) const {
    auto it = m_jobs.find(id);
    if (it == m_jobs.end()) return std::nullopt;
    return it->second;
}

void Queue::put(const Id& id, const std::optional<Job>& v) {
    if (m_door && !m_door()) ++m_strays;
    if (v) m_jobs[id] = *v;
    else   m_jobs.erase(id);
    if (m_changed) m_changed();
}

std::vector<Queue::Id> Queue::ids() const {
    std::vector<Id> out;
    out.reserve(m_jobs.size());
    for (const auto& [id, _] : m_jobs) out.push_back(id);
    std::stable_sort(out.begin(), out.end(), [this](const Id& a, const Id& b) {
        return m_jobs.at(a).pos < m_jobs.at(b).pos;
    });
    return out;
}

bool Queue::has_path(const std::string& path) const {
    for (const auto& [_, j] : m_jobs)
        if (j.path == path) return true;
    return false;
}

Queue::Id Queue::fresh_id() { return "j" + std::to_string(m_next++); }

double Queue::pos_end() const {
    double p = 0;
    for (const auto& [_, j] : m_jobs) p = std::max(p, j.pos);
    return p + 1;
}

const JobStatus* Queue::find_status(const Id& id) const {
    auto it = m_status.find(id);
    return it == m_status.end() ? nullptr : &it->second;
}

Queue::Id Queue::next_waiting() const {
    for (const auto& id : ids())
        if (const auto* s = find_status(id); s && s->state == JobState::Waiting) return id;
    return {};
}

std::vector<Queue::Id> Queue::in_state(JobState st) const {
    std::vector<Id> out;
    for (const auto& id : ids())
        if (const auto* s = find_status(id); s && s->state == st) out.push_back(id);
    return out;
}

std::vector<Queue::Id> Queue::finished() const {
    std::vector<Id> out;
    for (const auto& id : ids()) {
        const auto* s = find_status(id);
        if (!s) continue;
        switch (s->state) {
            case JobState::Done: case JobState::Ready: case JobState::Skipped:
            case JobState::Unreadable: case JobState::Failed:
                out.push_back(id);
                break;
            default: break;
        }
    }
    return out;
}

namespace queue {

std::string file_name(const std::string& path) { return fs::path(path).filename().string(); }

static std::string quoted(const std::string& s) { return "“" + s + "”"; }

std::vector<Queue::Id> add(QueueJournal& j, Queue& q, const std::vector<std::string>& paths) {
    std::vector<std::string> fresh;
    std::set<std::string> seen;
    for (const auto& p : paths)
        if (!q.has_path(p) && seen.insert(p).second) fresh.push_back(p);
    if (fresh.empty()) return {};
    const std::string label = fresh.size() == 1 ? "Add " + quoted(file_name(fresh[0]))
                                                : "Add " + std::to_string(fresh.size()) + " Videos";
    std::vector<Queue::Id> made;
    j.run(label, {}, [&]() {
        double pos = q.pos_end();
        for (const auto& p : fresh) {
            const auto id = q.fresh_id();
            q.put(id, Job{p, pos});
            pos += 1;
            made.push_back(id);
        }
        return made;
    });
    return made;
}

bool remove(QueueJournal& j, Queue& q, const std::vector<Queue::Id>& ids) {
    std::vector<Queue::Id> go;
    for (const auto& id : ids) {
        if (!q.get(id)) continue;
        if (const auto* s = q.find_status(id); s && s->state == JobState::Running) continue;
        go.push_back(id);
    }
    if (go.empty()) return false;
    const std::string label = go.size() == 1 ? "Remove " + quoted(file_name(q.get(go[0])->path))
                                             : "Remove " + std::to_string(go.size()) + " Videos";
    return j.run(label, go, [&]() {
        for (const auto& id : go) q.put(id, std::nullopt);
    });
}

static bool swap_with(QueueJournal& j, Queue& q, const Queue::Id& id, int dir, const char* verb) {
    const auto order = q.ids();
    auto it = std::find(order.begin(), order.end(), id);
    if (it == order.end()) return false;
    const auto at = std::distance(order.begin(), it);
    const auto other = at + dir;
    if (other < 0 || other >= std::ptrdiff_t(order.size())) return false;
    const auto& oid = order[std::size_t(other)];
    auto a = *q.get(id);
    auto b = *q.get(oid);
    return j.run(std::string(verb) + " " + quoted(file_name(a.path)), {id, oid}, [&]() {
        std::swap(a.pos, b.pos);
        q.put(id, a);
        q.put(oid, b);
    });
}

bool move_up(QueueJournal& j, Queue& q, const Queue::Id& id)   { return swap_with(j, q, id, -1, "Move Up"); }
bool move_down(QueueJournal& j, Queue& q, const Queue::Id& id) { return swap_with(j, q, id, +1, "Move Down"); }

bool clear_finished(QueueJournal& j, Queue& q) {
    const auto go = q.finished();
    if (go.empty()) return false;
    return j.run("Clear Finished", go, [&]() {
        for (const auto& id : go) q.put(id, std::nullopt);
    });
}

Queue::Id neighbour(const Queue& q, const Queue::Id& id) {
    const auto order = q.ids();
    auto it = std::find(order.begin(), order.end(), id);
    if (it == order.end()) return {};
    if (it + 1 != order.end()) return *(it + 1);
    if (it != order.begin()) return *(it - 1);
    return {};
}

}  // namespace queue

bool looks_like_video(const std::string& path) {
    std::string name = fs::path(path).filename().string();
    for (auto& c : name) c = char(std::tolower((unsigned char)c));
    auto ends = [&](const std::string& s) {
        return name.size() >= s.size() && name.compare(name.size() - s.size(), s.size(), s) == 0;
    };
    if (ends(".h264.mkv") || ends(".part")) return false;
    if (ends(").mkv") && name.find(".h264 (") != std::string::npos) return false;   // "Movie.h264 (2).mkv"
    for (const char* e : {".mkv", ".mp4", ".m4v", ".mov", ".avi", ".webm", ".ts", ".m2ts", ".mts",
                          ".wmv", ".flv", ".mpg", ".mpeg"})
        if (ends(e)) return true;
    return false;
}

std::vector<std::string> expand_paths(const std::vector<std::string>& paths) {
    std::vector<std::string> out;
    for (const auto& p : paths) {
        std::error_code ec;
        if (fs::is_directory(p, ec)) {
            std::vector<std::string> found;
            for (fs::recursive_directory_iterator it(p, fs::directory_options::skip_permission_denied, ec), end;
                 !ec && it != end; it.increment(ec)) {
                std::error_code e2;
                if (it->is_regular_file(e2) && looks_like_video(it->path().string()))
                    found.push_back(it->path().string());
            }
            std::sort(found.begin(), found.end());
            out.insert(out.end(), found.begin(), found.end());
        } else {
            out.push_back(p);
        }
    }
    return out;
}

}  // namespace vidpump::model
