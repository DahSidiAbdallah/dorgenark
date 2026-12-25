#pragma once
// Drawing setups kept by key and made ahead of time on threads of their own (Rogue Galaxy: added).
// The first save loaded on a new PC stopped the picture for 13 s while the driver compiled them
// one by one, the map's alone for 9 to 11 (2026-12-23). No GPU here, so the unit tests can hold it
// (tests/test_prepared.cpp).

#include <condition_variable>
#include <cstddef>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

#if defined(_WIN32)
extern "C" __declspec(dllimport) void *__stdcall GetCurrentThread(void);
extern "C" __declspec(dllimport) int __stdcall SetThreadPriority(void *, int);
#endif

namespace dq8::gfx::prepared
{
template <typename Key, typename T, typename Hash = std::hash<Key>>
class Store
{
public:
    // Makes one; null: refused. `ahead`: on a thread of the store's, nobody waiting yet.
    using Make = std::function<T *(const Key &, bool ahead)>;

    // `keepRefusals`: one refused when it was wanted is not tried again.
    explicit Store(bool keepRefusals = false) : m_keepRefusals(keepRefusals) {}
    ~Store() { stop(); }
    Store(const Store &) = delete;
    Store &operator=(const Store &) = delete;

    void start(Make make, const std::vector<Key> &ahead, unsigned threads)
    {
        stop();
        std::lock_guard lock(m_mutex);
        m_make = std::move(make);
        m_stop = false;
        m_queue.assign(ahead.begin(), ahead.end());
        for (unsigned i = 0; i < threads; ++i)
            m_threads.emplace_back([this] { work(); });
    }

    // The one asked for: made here if nobody has begun it, waited for if somebody has.
    T *get(const Key &key, const Make &make)
    {
        std::unique_lock lock(m_mutex);
        for (;;)
        {
            const auto at = m_all.find(key);
            if (at == m_all.end())
                break;
            if (at->second.ready)
                return at->second.made;
            m_done.wait(lock);
        }
        return finish(lock, key, make, false);
    }

    // The same without waiting: false while it is not ready, and it is made next.
    bool poll(const Key &key, T *&out)
    {
        std::lock_guard lock(m_mutex);
        if (const auto at = m_all.find(key); at != m_all.end())
        {
            out = at->second.made;
            return at->second.ready;
        }
        if (m_queue.empty() || !(m_queue.front() == key))
            m_queue.push_front(key);
        m_wanted.notify_one();
        return false;
    }

    bool running() const
    {
        std::lock_guard lock(m_mutex);
        return !m_threads.empty();
    }

    // Ends the threads, once each has finished the one it is making.
    void stop()
    {
        {
            std::lock_guard lock(m_mutex);
            m_stop = true;
            m_queue.clear();
        }
        m_wanted.notify_all();
        for (std::thread &thread : m_threads)
            thread.join();
        std::lock_guard lock(m_mutex);
        m_threads.clear();
    }

    size_t size() const
    {
        std::lock_guard lock(m_mutex);
        return m_all.size();
    }

    // Stops, and gives every one made back to be released.
    template <typename Release>
    void clear(const Release &release)
    {
        stop();
        std::lock_guard lock(m_mutex);
        for (auto &[key, entry] : m_all)
            if (entry.made)
                release(entry.made);
        m_all.clear();
    }

private:
    struct Entry
    {
        T *made = nullptr;
        bool ready = false;
    };

    // Called with the lock held and the key not begun; makes it with the lock let go.
    T *finish(std::unique_lock<std::mutex> &lock, const Key &key, const Make &make, bool ahead)
    {
        m_all.emplace(key, Entry{});
        lock.unlock();
        T *made = make(key, ahead);
        lock.lock();
        if (made || (!ahead && m_keepRefusals))
            m_all[key] = Entry{made, true};
        else
            m_all.erase(key); // the one who wants it tries for itself, and says why not
        m_done.notify_all();
        return made;
    }

    void work()
    {
#if defined(_WIN32)
        SetThreadPriority(GetCurrentThread(), -1); // below normal: the game comes first
#endif
        std::unique_lock lock(m_mutex);
        for (;;)
        {
            m_wanted.wait(lock, [&] { return m_stop || !m_queue.empty(); });
            if (m_stop)
                return;
            const Key key = m_queue.front();
            m_queue.pop_front();
            if (!m_all.count(key))
                finish(lock, key, m_make, true);
        }
    }

    mutable std::mutex m_mutex;
    std::condition_variable m_wanted, m_done;
    std::unordered_map<Key, Entry, Hash> m_all;
    std::deque<Key> m_queue;
    std::vector<std::thread> m_threads;
    Make m_make;
    bool m_stop = false;
    const bool m_keepRefusals;
};
} // namespace dq8::gfx::prepared
