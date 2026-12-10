#ifndef EXSIM_SERVER_RUNTIME_JOURNAL_WORKER_HPP
#define EXSIM_SERVER_RUNTIME_JOURNAL_WORKER_HPP

#include "server/journal/journal.hpp"
#include "util/spsc_queue.hpp"

#include <atomic>
#include <string>
#include <thread>

namespace exsim::server::runtime {

// The reactor only enqueues commands and flush requests. The writer thread
// owns all file operations after startup. Accepted entries are never dropped
// silently: overflow or an I/O error latches failure for the exchange core.
// The default ring holds 32767 entries.
template <class Writer = journal::JournalWriter, std::size_t Capacity = 32768>
class JournalWorker {
public:
    JournalWorker(const std::string& path, const journal::JournalSetup& setup)
        : writer_(path, setup), worker_([this] { persist(); }) {}

    // The writer thread drains every accepted entry, flushes and exits.
    ~JournalWorker() {
        stopping_.store(true, std::memory_order_release);
        wake_.fetch_add(1, std::memory_order_release);
        wake_.notify_one();
        worker_.join();
    }

    JournalWorker(const JournalWorker&) = delete;
    JournalWorker& operator=(const JournalWorker&) = delete;

    [[nodiscard]] bool append(const Command& command, std::uint64_t output) noexcept {
        if (!enqueue({command, output, false})) return false;
        last_operation_flush_ = false;
        return true;
    }
    // Accepts a request to write to the page cache; drained() acknowledges it.
    // Neither operation guarantees persistence across power loss.
    [[nodiscard]] bool flush() noexcept {
        if (!healthy()) return false;
        if (last_operation_flush_) return true;
        if (!enqueue({{}, 0, true})) return false;
        last_operation_flush_ = true;
        return true;
    }
    [[nodiscard]] bool healthy() const noexcept { return !failed_.load(std::memory_order_acquire); }
    [[nodiscard]] bool drained() const noexcept {
        return flushed_operations_.load(std::memory_order_acquire) == submitted_operations_;
    }
    void abort() noexcept {
        failed_.store(true, std::memory_order_release);
        stopping_.store(true, std::memory_order_release);
        wake_.fetch_add(1, std::memory_order_release);
        wake_.notify_one();
    }

private:
    struct Entry {
        Command command;
        std::uint64_t output;
        bool flush;
    };

    bool enqueue(const Entry& entry) noexcept {
        if (!healthy() || stopping_.load(std::memory_order_acquire)) return false;
        if (!queue_.try_push(entry)) {
            abort();
            return false;
        }
        ++submitted_operations_;
        wake_.fetch_add(1, std::memory_order_release);
        wake_.notify_one();
        return true;
    }

    void persist() noexcept {
        std::uint64_t processed = 0;
        bool io_ok = true;
        for (;;) {
            const auto wake = wake_.load(std::memory_order_acquire);
            Entry entry{};
            if (queue_.try_pop(entry)) {
                ++processed;
                io_ok = entry.flush ? writer_.flush() : writer_.append(entry.command, entry.output);
                if (!io_ok) break;
                if (entry.flush) flushed_operations_.store(processed, std::memory_order_release);
            } else if (stopping_.load(std::memory_order_acquire)) {
                // Recheck after observing stopping so an entry published
                // before it cannot be missed by the final drain.
                if (!queue_.empty()) continue;
                io_ok = writer_.flush();
                if (io_ok) flushed_operations_.store(processed, std::memory_order_release);
                break;
            } else {
                wake_.wait(wake, std::memory_order_acquire);
            }
        }
        if (!io_ok) failed_.store(true, std::memory_order_release);
    }

    Writer writer_;  // used only by the writer thread after construction
    exsim::util::SPSCQueue<Entry, Capacity> queue_;
    std::atomic<std::uint64_t> wake_{0};
    std::atomic<bool> stopping_{false};
    std::atomic<bool> failed_{false};
    std::atomic<std::uint64_t> flushed_operations_{0};
    std::uint64_t submitted_operations_ = 0;  // reactor-owned
    bool last_operation_flush_ = false;
    std::thread worker_;  // last: starts once every other member exists
};

}  // namespace exsim::server::runtime

#endif
