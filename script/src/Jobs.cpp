#include "Jobs.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <system_error>
#include <utility>

#include "Wire.h"

namespace zaro::script::detail {
namespace {

using Clock = std::chrono::steady_clock;

/// How often a render says how far it has got. The renderer reports every
/// frame, and a script told a hundred times a second has to read a hundred
/// lines a second to hear the one that says it finished.
constexpr auto kProgressEvery = std::chrono::milliseconds{100};

/// Where a job writes until it has finished: beside the file the script named,
/// under a name of its own, keeping the extension -- the container is chosen
/// from it.
std::string partialPath(const std::string& target, std::uint64_t id) {
    std::filesystem::path path{target};
    const std::filesystem::path extension = path.extension();
    path.replace_extension();
    path += ".cutreel-" + encodeId(Kind::Job, id);
    path += extension;
    return path.string();
}

std::string notification(std::string_view method, Json params) {
    const Json out{
        {"jsonrpc", "2.0"}, {"method", std::string{method}}, {"params", std::move(params)}};
    return out.dump(-1, ' ', false, Json::error_handler_t::replace);
}

}  // namespace

std::string_view jobStateName(JobState state) {
    switch (state) {
        case JobState::Queued:
            return "queued";
        case JobState::Rendering:
            return "rendering";
        case JobState::Done:
            return "done";
        case JobState::Failed:
            return "failed";
        case JobState::Cancelled:
            return "cancelled";
    }
    return "failed";
}

struct Jobs::Job {
    std::uint64_t id{0};
    JobState state{JobState::Queued};
    /// Let go of once the render has it, so a finished job holds no project.
    std::optional<model::Project> project;
    RenderSpec spec;
    std::string target;
    RenderUpdate progress;
    std::optional<Error> error;
    std::optional<Clock::time_point> lastSaid;
    std::atomic<bool> cancel{false};
};

Jobs::Jobs(Renderer renderer, Wake wake) : renderer_{std::move(renderer)}, wake_{std::move(wake)} {}

Jobs::~Jobs() {
    {
        const std::lock_guard lock{mutex_};
        stopping_.store(true);
        for (const auto& job : jobs_) {
            job->cancel.store(true);
        }
    }
    queued_.notify_all();
    if (worker_.joinable()) {
        worker_.join();
    }
}

std::uint64_t Jobs::add(model::Project project, RenderSpec spec) {
    std::uint64_t id = 0;
    {
        const std::lock_guard lock{mutex_};
        auto job = std::make_unique<Job>();
        id = nextId_++;
        job->id = id;
        job->project.emplace(std::move(project));
        job->target = spec.path;
        spec.path = partialPath(job->target, id);
        job->spec = std::move(spec);
        job->progress.framesTotal = job->spec.frameCount;
        jobs_.push_back(std::move(job));
        if (!worker_.joinable()) {
            worker_ = std::thread{[this] { work(); }};
        }
    }
    queued_.notify_one();
    return id;
}

std::optional<JobView> Jobs::find(std::uint64_t id) const {
    const std::lock_guard lock{mutex_};
    for (const auto& job : jobs_) {
        if (job->id == id) {
            return JobView{job->id, job->state, job->target, job->progress, job->error};
        }
    }
    return std::nullopt;
}

bool Jobs::cancel(std::uint64_t id) {
    bool said = false;
    bool found = false;
    {
        const std::lock_guard lock{mutex_};
        for (const auto& job : jobs_) {
            if (job->id != id) {
                continue;
            }
            if (job->state == JobState::Queued) {
                job->project.reset();
                finish(*job, JobState::Cancelled, std::nullopt, RenderReport{});
                said = true;
                found = true;
            } else if (job->state == JobState::Rendering) {
                job->cancel.store(true);
                found = true;
            }
            break;
        }
    }
    if (said) {
        wake();
    }
    return found;
}

bool Jobs::busy() const {
    const std::lock_guard lock{mutex_};
    return std::any_of(jobs_.begin(), jobs_.end(), [](const std::unique_ptr<Job>& job) {
        return job->state == JobState::Queued || job->state == JobState::Rendering;
    });
}

bool Jobs::anyFailed() const {
    const std::lock_guard lock{mutex_};
    return anyFailed_;
}

std::vector<std::string> Jobs::take() {
    const std::lock_guard lock{mutex_};
    return std::exchange(outbox_, {});
}

void Jobs::wake() {
    // Not while the session is going: whoever would be woken is the one
    // destroying it.
    if (wake_ && !stopping_.load()) {
        wake_();
    }
}

void Jobs::finish(Job& job, JobState state, const std::optional<Error>& error,
                  const RenderReport& report) {
    job.state = state;
    job.error = error;
    if (state == JobState::Failed) {
        anyFailed_ = true;
    }
    Json said{{"job", encodeId(Kind::Job, job.id)},
              {"state", std::string{jobStateName(state)}},
              {"path", job.target},
              {"error", nullptr},
              {"framesEncoded", report.framesEncoded},
              {"copied", report.copied},
              {"copyReason", report.copyReason},
              {"textLayersSkipped", report.textLayersSkipped}};
    if (error) {
        said["error"] = Json{{"code", std::string{errorCodeName(error->code())}},
                             {"message", error->message()}};
    }
    outbox_.push_back(notification("render.finished", std::move(said)));
}

void Jobs::work() {
    std::unique_lock lock{mutex_};
    while (true) {
        Job* next = nullptr;
        queued_.wait(lock, [&] {
            if (stopping_.load()) {
                return true;
            }
            for (const auto& job : jobs_) {
                if (job->state == JobState::Queued) {
                    next = job.get();
                    return true;
                }
            }
            return false;
        });
        if (stopping_.load()) {
            return;
        }

        Job& job = *next;
        job.state = JobState::Rendering;
        const model::Project project = std::move(*job.project);
        job.project.reset();
        const RenderSpec spec = job.spec;
        lock.unlock();

        const auto onUpdate = [this, &job](const RenderUpdate& update) {
            bool said = false;
            {
                const std::lock_guard guard{mutex_};
                job.progress = update;
                const Clock::time_point now = Clock::now();
                if (!job.lastSaid || now - *job.lastSaid >= kProgressEvery) {
                    job.lastSaid = now;
                    outbox_.push_back(notification(
                        "render.progress", Json{{"job", encodeId(Kind::Job, job.id)},
                                                {"framesDone", update.framesDone},
                                                {"framesTotal", update.framesTotal},
                                                {"elapsedSeconds", update.elapsedSeconds}}));
                    said = true;
                }
            }
            if (said) {
                wake();
            }
        };
        const auto keepGoing = [&job] { return !job.cancel.load(); };

        RenderReport report;
        Status status = renderer_.render(project, spec, onUpdate, keepGoing, report);

        // A finished file goes where it was asked for, over whatever was there
        // only now that there is something to take its place. Anything else
        // is not a file anybody wants, and does not stay to look like one.
        std::error_code code;
        if (status) {
            std::filesystem::rename(spec.path, job.target, code);
            if (code) {
                status = Error{ErrorCode::Io, "the render finished but could not be moved to " +
                                                  job.target + ": " + code.message()};
            }
        }
        if (!status) {
            std::filesystem::remove(spec.path, code);
        }

        lock.lock();
        if (status) {
            finish(job, JobState::Done, std::nullopt, report);
        } else if (status.error().code() == ErrorCode::Cancelled && job.cancel.load()) {
            finish(job, JobState::Cancelled, std::nullopt, report);
        } else {
            finish(job, JobState::Failed, status.error(), report);
        }
        lock.unlock();
        wake();
        lock.lock();
    }
}

}  // namespace zaro::script::detail
