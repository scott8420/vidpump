#include "Runner.hpp"
#include "Log.hpp"

#include <giomm/datainputstream.h>
#include <glibmm/bytes.h>

#include <csignal>

// Runner.cpp -- child processes without blocking the window. See Runner.hpp.

namespace vidpump {

namespace {
constexpr std::size_t kErrCap = 64 * 1024;   // keep the last 64 KB of stderr

std::string bytes_str(const Glib::RefPtr<Glib::Bytes>& b) {
    if (!b) return {};
    gsize n = 0;
    const auto* p = static_cast<const char*>(b->get_data(n));
    return p ? std::string(p, n) : std::string{};
}

std::string argv_str(const std::vector<std::string>& v) {
    std::string o;
    for (const auto& s : v) { if (!o.empty()) o += ' '; o += s; }
    return o;
}
}  // namespace

// Everything a run's callbacks need, shared so they outlive nothing: when the
// Runner goes, `alive` goes false and late callbacks return at once.
struct Runner::State {
    bool alive = true;
    Glib::RefPtr<Gio::Subprocess>      proc;
    Glib::RefPtr<Gio::DataInputStream> out, err;
    OnLine      on_line;
    OnExit      on_exit;
    std::string err_text;
    bool        stopped = false;
    int         pending = 0;     // stdout EOF, stderr EOF, the exit: all three, then report
    bool        exited_ok = false;

    void one_done(const std::shared_ptr<State>& self) {
        if (--pending > 0) return;
        auto cb = std::move(on_exit);
        const bool ok = exited_ok && !stopped;
        const bool st = stopped;
        const std::string e = err_text;
        proc.reset(); out.reset(); err.reset(); on_line = nullptr;
        if (alive && cb) cb(ok, st, e);
        (void)self;
    }
};

Runner::Runner() : m_state(std::make_shared<State>()) {}

Runner::~Runner() {
    m_state->alive = false;
    if (m_state->proc) {
        if (auto lg = log::get(log::Area::Pump)) lg->info("window closing: killing the child");
        m_state->proc->force_exit();
    }
}

bool Runner::running() const { return static_cast<bool>(m_state->proc); }

bool Runner::capture(const std::vector<std::string>& argv, Captured done, std::string* why) {
    Glib::RefPtr<Gio::Subprocess> p;
    try {
        p = Gio::Subprocess::create(argv, Gio::Subprocess::Flags::STDOUT_PIPE |
                                          Gio::Subprocess::Flags::STDERR_PIPE);
    } catch (const Glib::Error& e) {
        if (why) *why = e.what();
        return false;
    }
    if (auto lg = log::get(log::Area::Pump)) lg->debug("capture: {}", argv_str(argv));
    p->communicate_async({}, [p, done = std::move(done)](Glib::RefPtr<Gio::AsyncResult>& r) {
        std::string out, err;
        bool ok = false;
        try {
            auto [o, e] = p->communicate_finish(r);
            out = bytes_str(o);
            err = bytes_str(e);
            ok = p->get_successful();
        } catch (const Glib::Error& e) {
            err = e.what();
        }
        done(ok, out, err);
    });
    return true;
}

bool Runner::start(const std::vector<std::string>& argv, OnLine line, OnExit exit, std::string* why) {
    if (running()) { if (why) *why = "already running"; return false; }
    auto st = m_state;
    try {
        st->proc = Gio::Subprocess::create(argv, Gio::Subprocess::Flags::STDOUT_PIPE |
                                                 Gio::Subprocess::Flags::STDERR_PIPE);
    } catch (const Glib::Error& e) {
        if (why) *why = e.what();
        return false;
    }
    if (auto lg = log::get(log::Area::Pump)) lg->info("start: {}", argv_str(argv));
    st->on_line  = std::move(line);
    st->on_exit  = std::move(exit);
    st->err_text.clear();
    st->stopped  = false;
    st->exited_ok = false;
    st->pending  = 3;
    st->out = Gio::DataInputStream::create(st->proc->get_stdout_pipe());
    st->err = Gio::DataInputStream::create(st->proc->get_stderr_pipe());

    // stdout: a line at a time, until EOF.
    auto read_out = std::make_shared<std::function<void()>>();
    *read_out = [st, read_out]() {
        st->out->read_line_async([st, read_out](Glib::RefPtr<Gio::AsyncResult>& r) {
            std::string l;
            bool got = false;
            try { got = st->out->read_line_finish(r, l); } catch (const Glib::Error&) {}
            if (!got) { *read_out = nullptr; st->one_done(st); return; }   // EOF (breaks the cycle)
            if (st->alive && st->on_line) st->on_line(l);
            (*read_out)();
        }, {});
    };
    // stderr: kept (the tail), never shown line by line.
    auto read_err = std::make_shared<std::function<void()>>();
    *read_err = [st, read_err]() {
        st->err->read_line_async([st, read_err](Glib::RefPtr<Gio::AsyncResult>& r) {
            std::string l;
            bool got = false;
            try { got = st->err->read_line_finish(r, l); } catch (const Glib::Error&) {}
            if (!got) { *read_err = nullptr; st->one_done(st); return; }
            st->err_text += l;
            st->err_text += '\n';
            if (st->err_text.size() > kErrCap) st->err_text.erase(0, st->err_text.size() - kErrCap);
            (*read_err)();
        }, {});
    };
    (*read_out)();
    (*read_err)();
    st->proc->wait_async([st](Glib::RefPtr<Gio::AsyncResult>& r) {
        try {
            if (st->proc) {
                st->proc->wait_finish(r);
                st->exited_ok = st->proc->get_successful();
                if (auto lg = log::get(log::Area::Pump))
                    lg->info("exit: {}", st->proc->get_if_exited()
                                             ? "status " + std::to_string(st->proc->get_exit_status())
                                             : std::string("signalled"));
            }
        } catch (const Glib::Error& e) {
            if (auto lg = log::get(log::Area::Pump)) lg->warn("wait: {}", e.what());
        }
        st->one_done(st);
    });
    return true;
}

void Runner::stop() {
    if (!m_state->proc) return;
    m_state->stopped = true;
    if (auto lg = log::get(log::Area::Pump)) lg->info("stop: SIGTERM");
    m_state->proc->send_signal(SIGTERM);
}

}  // namespace vidpump
