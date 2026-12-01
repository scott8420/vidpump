#pragma once
// Runner -- ffprobe and ffmpeg, run as child processes on the GLib main loop.
// Nothing blocks the window: output arrives through async reads, the exit
// through wait_async. No threads, so every callback runs on the UI thread and
// may touch widgets.
//
//   capture()  run, collect all of stdout + stderr, call back once (ffprobe,
//              `ffmpeg -encoders`)
//   start()    run, hand stdout over line by line (ffmpeg -progress pipe:1),
//              keep the tail of stderr, call back once on exit
//
// A Runner that dies (the window closing) kills its child first; callbacks
// that arrive after that are dropped (they hold a shared State, not `this`).

#include <giomm/subprocess.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace vidpump {

class Runner {
public:
    using Captured = std::function<void(bool ok, const std::string& out, const std::string& err)>;
    using OnLine   = std::function<void(const std::string& line)>;
    // ok: exited 0. stopped: stop() was called. err: stderr (capped).
    using OnExit   = std::function<void(bool ok, bool stopped, const std::string& err)>;

    Runner();
    ~Runner();
    Runner(const Runner&) = delete;
    Runner& operator=(const Runner&) = delete;

    // One-shot. Returns false (and calls nothing) if the program can't start;
    // *why says so.
    static bool capture(const std::vector<std::string>& argv, Captured done, std::string* why);

    // Streaming. One child at a time per Runner.
    bool start(const std::vector<std::string>& argv, OnLine line, OnExit exit, std::string* why);
    void stop();               // SIGTERM; the exit callback still comes, stopped = true
    bool running() const;

private:
    struct State;
    std::shared_ptr<State> m_state;
};

}  // namespace vidpump
