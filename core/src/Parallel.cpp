#include "zaro/core/Parallel.h"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <exception>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

namespace zaro {
namespace {

/// One call of `parallelRows`: its pieces, handed out one at a time.
struct Job {
    const std::function<void(std::int32_t, std::int32_t)>* body{nullptr};
    std::int32_t count{0};
    std::int32_t rowsPerPiece{1};
    std::int32_t pieces{0};
    /// The next piece to hand out. The only part touched without the lock.
    std::atomic<std::int32_t> next{0};
    /// Workers holding this job, under the pool's lock. The caller may not
    /// return, and take the job off its stack, until this is back to zero.
    std::int32_t active{0};
};

/// Do one piece of `job`.
void doPiece(const Job& job, std::int32_t piece) {
    const std::int32_t first = piece * job.rowsPerPiece;
    const std::int32_t last = std::min(job.count, first + job.rowsPerPiece);
    (*job.body)(first, last);
}

/// Do pieces of `job` until none are left to hand out.
void work(Job& job) {
    for (;;) {
        const std::int32_t piece = job.next.fetch_add(1, std::memory_order_relaxed);
        if (piece >= job.pieces) {
            return;
        }
        doPiece(job, piece);
    }
}

/// Set on the pool's own threads, so a call from inside a piece runs in place
/// rather than queueing behind the job it is part of.
thread_local bool tOnWorker = false;

/// One worker fewer than the machine has cores, because the caller works too.
///
/// Never destroyed. A render thread still running as the program exits would
/// otherwise reach for a pool whose threads had been joined, and there is
/// nothing to give back at exit that the system does not take anyway.
class Pool {
public:
    Pool() {
        const unsigned cores = std::thread::hardware_concurrency();
        const unsigned workers = cores > 1 ? cores - 1 : 0;
        threads_.reserve(workers);
        for (unsigned i = 0; i < workers; ++i) {
            threads_.emplace_back([this] { loop(); });
        }
    }
    Pool(const Pool&) = delete;
    Pool& operator=(const Pool&) = delete;
    Pool(Pool&&) = delete;
    Pool& operator=(Pool&&) = delete;
    ~Pool() = default;  // never run: see above

    [[nodiscard]] std::int32_t threads() const {
        return static_cast<std::int32_t>(threads_.size()) + 1;
    }

    void run(Job& job) {
        // The first piece is the caller's, claimed before any worker can see
        // the job. Workers that are already awake would otherwise take every
        // piece of a small job before the caller reached one -- which is what
        // left a throwing piece on the calling thread to chance, and the test
        // of it failing two runs in seven.
        const std::int32_t mine = job.next.fetch_add(1, std::memory_order_relaxed);
        {
            const std::lock_guard lock{mutex_};
            queue_.push_back(&job);
        }
        wake_.notify_all();

        std::exception_ptr failure;
        try {
            doPiece(job, mine);
            work(job);
        } catch (...) {
            failure = std::current_exception();
            job.next.store(job.pieces, std::memory_order_relaxed);
        }

        // Every piece has been handed out. Off the queue, so no worker picks
        // the job up from here on, and then wait for those that already did.
        {
            std::unique_lock lock{mutex_};
            removeLocked(job);
            done_.wait(lock, [&job] { return job.active == 0; });
        }
        if (failure) {
            std::rethrow_exception(failure);
        }
    }

private:
    void loop() {
        tOnWorker = true;
        std::unique_lock lock{mutex_};
        for (;;) {
            wake_.wait(lock, [this] { return !queue_.empty(); });
            Job& job = *queue_.front();
            ++job.active;
            lock.unlock();
            work(job);
            lock.lock();
            // Nothing left to hand out once `work` returns, so nobody else
            // needs to find it.
            removeLocked(job);
            if (--job.active == 0) {
                done_.notify_all();
            }
        }
    }

    void removeLocked(const Job& job) {
        const auto found = std::find(queue_.begin(), queue_.end(), &job);
        if (found != queue_.end()) {
            queue_.erase(found);
        }
    }

    std::mutex mutex_;
    std::condition_variable wake_;
    std::condition_variable done_;
    std::deque<Job*> queue_;
    std::vector<std::thread> threads_;
};

Pool& pool() {
    static Pool* const kPool = new Pool;
    return *kPool;
}

}  // namespace

void parallelRows(std::int32_t count, std::int32_t minRows,
                  const std::function<void(std::int32_t first, std::int32_t last)>& body) {
    if (count <= 0) {
        return;
    }
    const std::int32_t smallest = std::max<std::int32_t>(1, minRows);
    if (count < smallest * 2 || tOnWorker) {
        body(0, count);
        return;
    }
    Pool& threads = pool();
    if (threads.threads() < 2) {
        body(0, count);
        return;
    }

    // Four pieces a thread, so one that is descheduled or meets a slower part
    // of the frame does not hold up the rest; never thinner than `minRows`.
    const std::int32_t wanted = threads.threads() * 4;
    const std::int32_t rows = std::max(smallest, (count + wanted - 1) / wanted);

    Job job;
    job.body = &body;
    job.count = count;
    job.rowsPerPiece = rows;
    job.pieces = (count + rows - 1) / rows;
    threads.run(job);
}

std::int32_t rowsWorthAPiece(std::int32_t width) {
    constexpr std::int32_t kPixels = 16384;
    return std::max<std::int32_t>(1, kPixels / std::max<std::int32_t>(1, width));
}

std::int32_t parallelThreads() {
    return pool().threads();
}

}  // namespace zaro
