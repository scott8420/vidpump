#pragma once
// model/Queue.hpp -- the list of videos to convert, and the verbs that change
// it. GTK-free; every verb goes through the undo journal (model/Undo.hpp, the
// one door), so Add / Remove / Move / Clear Finished are all undoable.
//
// Two kinds of state, kept apart on purpose:
//   * the LIST -- which files, in what order. A user choice: journaled.
//   * each row's STATUS -- probing, waiting, converting, done, failed... What
//     happened to it, not what the user chose: never journaled, and an undo
//     that brings a row back brings its status back with it (the status map
//     is keyed by id and only forgotten when the queue is cleared of it for
//     good -- see Queue::status()).
//
// The store contract the journal needs: Id, Value, get(), put(). The Value
// holds the place (`pos`), so putting an old value back puts the row back
// where it was.

#include "model/Media.hpp"
#include "model/Undo.hpp"

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace vidpump::model {

struct Job {
    std::string path;
    double      pos = 0;   // the place in the list (ascending)
    bool operator==(const Job&) const = default;
};

enum class JobState {
    Probing,     // ffprobe hasn't answered yet
    Unreadable,  // ffprobe couldn't read it
    Waiting,     // to convert (verdict Convert / AudioOnly)
    Ready,       // nothing to do (already H.264 + AAC)
    Skipped,     // 4K / HDR / no video: left alone
    Running,
    Done,
    Failed,
};
const char* job_state_name(JobState s);

struct JobStatus {
    JobState                 state = JobState::Probing;
    std::optional<MediaInfo> info;
    Assessment               assess;
    std::string              out;          // the finished file (Done)
    std::int64_t             out_bytes = 0;
    double                   took = 0;     // seconds (Done / Failed)
    std::string              error;        // why (Unreadable / Failed)
    std::string              note;         // s003: e.g. "the original couldn't go to the Trash"
};

class Queue {
public:
    using Id    = std::string;
    using Value = Job;

    // ── the journal's contract ──────────────────────────────────────────────
    std::optional<Job> get(const Id& id) const;
    void put(const Id& id, const std::optional<Job>& v);

    // ── reading ─────────────────────────────────────────────────────────────
    std::vector<Id> ids() const;              // in list order
    std::size_t     count() const { return m_jobs.size(); }
    bool            has_path(const std::string& path) const;
    Id              fresh_id();               // "j1", "j2", ... never reused
    double          pos_end() const;          // a place after the last row

    // Status lives as long as the id might come back (undo), so it is never
    // dropped by a remove. A status for an id not in the list is ignored.
    JobStatus&       status(const Id& id) { return m_status[id]; }
    const JobStatus* find_status(const Id& id) const;

    // The next row to convert (Waiting, in list order), or "".
    Id next_waiting() const;
    // Rows in a state (in list order).
    std::vector<Id> in_state(JobState s) const;
    // Rows that are finished with: Done, Ready, Skipped, Unreadable, Failed.
    std::vector<Id> finished() const;

    // ── the one-door guard (the selftest counts writes made around it) ──────
    void set_door(std::function<bool()> open) { m_door = std::move(open); }
    int  strays() const { return m_strays; }
    void set_on_change(std::function<void()> f) { m_changed = std::move(f); }

private:
    std::map<Id, Job>       m_jobs;
    std::map<Id, JobStatus> m_status;
    int                     m_next = 1;
    int                     m_strays = 0;
    std::function<bool()>   m_door;
    std::function<void()>   m_changed;
};

using QueueJournal = Journal<Queue>;

// ── the verbs: the only way the UI changes the list ──────────────────────────
namespace queue {

// Add files (in the order given) at the end; ones already in the queue are
// passed over. One step: "Add “Movie.mkv”" / "Add 3 Videos". Returns the new
// ids (empty: nothing added, no step).
std::vector<Queue::Id> add(QueueJournal& j, Queue& q, const std::vector<std::string>& paths);

// Remove rows. A Running row is refused (the others still go). One step.
bool remove(QueueJournal& j, Queue& q, const std::vector<Queue::Id>& ids);

// Swap with the neighbour above / below. Refused at the ends.
bool move_up(QueueJournal& j, Queue& q, const Queue::Id& id);
bool move_down(QueueJournal& j, Queue& q, const Queue::Id& id);

// Remove every finished row (Done, Ready, Skipped, Unreadable, Failed).
bool clear_finished(QueueJournal& j, Queue& q);

// The row to select after `id` goes: the one below, else above, else "".
Queue::Id neighbour(const Queue& q, const Queue::Id& id);

// The label for one path: its file name.
std::string file_name(const std::string& path);

}  // namespace queue

// ── what a folder holds ─────────────────────────────────────────────────────
// Is this a video by its extension? (.mkv .mp4 .m4v .mov .avi .webm .ts
// .m2ts .mts .wmv .flv .mpg .mpeg -- case-insensitive.) Vidpump's own
// output (*.h264.mkv, *.part) is not offered back to it.
bool looks_like_video(const std::string& path);

// Every video under a folder (recursive, sorted by path), or just the path
// itself when it is a file. Unreadable entries are passed over.
std::vector<std::string> expand_paths(const std::vector<std::string>& paths);

}  // namespace vidpump::model
