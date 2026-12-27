// Renders a session is running, and what they have to say while they run.
//
// A render takes as long as it takes, and a script must not wait on it with
// the session held: in the editor the session is on the UI thread. So a render
// is a job. It renders a copy of the project on a thread of its own, one job
// at a time in the order they were asked for, and says how it is going in
// notifications the host collects with `take`.
#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "zaro/core/Error.h"
#include "zaro/core/model/Project.h"
#include "zaro/script/Session.h"

namespace zaro::script::detail {

enum class JobState { Queued, Rendering, Done, Failed, Cancelled };

/// The contract's name for a state: `queued`, `rendering`, `done`, `failed`,
/// `cancelled`.
[[nodiscard]] std::string_view jobStateName(JobState state);

/// What `render.status` reads.
struct JobView {
    std::uint64_t id{0};
    JobState state{JobState::Queued};
    /// The file the script named.
    std::string path;
    RenderUpdate progress;
    std::optional<Error> error;
};

class Jobs {
public:
    Jobs(Renderer renderer, Wake wake);
    /// Stops every job, queued or running, and waits for the one running.
    ~Jobs();

    Jobs(const Jobs&) = delete;
    Jobs& operator=(const Jobs&) = delete;
    Jobs(Jobs&&) = delete;
    Jobs& operator=(Jobs&&) = delete;

    [[nodiscard]] const Renderer& renderer() const noexcept { return renderer_; }

    /// Queue a render of `project`, a copy nobody else touches. `spec.path` is
    /// the file the script named; the job writes beside it and moves the
    /// result over it once it has finished.
    std::uint64_t add(model::Project project, RenderSpec spec);

    [[nodiscard]] std::optional<JobView> find(std::uint64_t id) const;

    /// Ask a job to stop. False when it had already finished. A queued job
    /// stops at once; a running one at its next frame, unless it finishes
    /// first -- a file that is complete is kept.
    bool cancel(std::uint64_t id);

    /// Whether any job is queued or running.
    [[nodiscard]] bool busy() const;
    /// Whether any job failed. A cancelled one has not.
    [[nodiscard]] bool anyFailed() const;

    /// The notifications waiting, oldest first, as lines of JSON.
    [[nodiscard]] std::vector<std::string> take();

private:
    struct Job;

    void work();
    /// Record how a job ended and say so. Called with the lock held.
    void finish(Job& job, JobState state, const std::optional<Error>& error,
                const RenderReport& report);
    void wake();

    Renderer renderer_;
    Wake wake_;

    mutable std::mutex mutex_;
    std::condition_variable queued_;
    /// Every job this session started, in order. Kept after it ends, so that
    /// `render.status` can still say how it went.
    std::vector<std::unique_ptr<Job>> jobs_;
    std::vector<std::string> outbox_;
    std::uint64_t nextId_{1};
    bool anyFailed_{false};
    std::atomic<bool> stopping_{false};
    std::thread worker_;
};

}  // namespace zaro::script::detail
