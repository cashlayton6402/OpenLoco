#pragma once

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <exception>
#include <functional>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

namespace OpenLoco::Core
{
    // Bounded, reusable workers for independent jobs. run() joins the work before
    // returning; callbacks may safely borrow data owned by the calling frame.
    class ParallelFor
    {
        std::mutex _invocation;
        std::mutex _mutex;
        std::condition_variable _ready, _done;
        std::vector<std::thread> _workers;
        std::function<void(size_t)> _task;
        std::atomic_size_t _next{ 0 };
        size_t _count = 0, _generation = 0, _active = 0;
        bool _stopping = false;
        std::exception_ptr _error;

        void consume()
        {
            try
            {
                for (auto index = _next.fetch_add(1); index < _count; index = _next.fetch_add(1))
                {
                    _task(index);
                }
            }
            catch (...)
            {
                std::lock_guard lock(_mutex);
                if (!_error)
                {
                    _error = std::current_exception();
                }
                _next.store(_count);
            }
        }

        void worker()
        {
            size_t seen = 0;
            for (;;)
            {
                std::unique_lock lock(_mutex);
                _ready.wait(lock, [&] { return _stopping || seen != _generation; });
                if (_stopping)
                {
                    return;
                }
                seen = _generation;
                lock.unlock();
                consume();
                lock.lock();
                if (--_active == 0)
                {
                    _done.notify_one();
                }
            }
        }

    public:
        explicit ParallelFor(size_t workers)
        {
            try
            {
                for (size_t i = 0; i < workers; ++i)
                {
                    _workers.emplace_back([this] { worker(); });
                }
            }
            catch (...)
            {
                // A device with insufficient thread resources can still render
                // using the workers already started, or just the calling thread.
            }
        }
        ParallelFor(const ParallelFor&) = delete;
        ParallelFor& operator=(const ParallelFor&) = delete;
        ~ParallelFor()
        {
            {
                std::lock_guard lock(_mutex);
                _stopping = true;
            }
            _ready.notify_all();
            for (auto& thread : _workers)
            {
                thread.join();
            }
        }

        void run(size_t count, std::function<void(size_t)> task)
        {
            std::lock_guard invocation(_invocation);
            {
                std::lock_guard lock(_mutex);
                _task = std::move(task);
                _count = count;
                _next.store(0);
                _active = _workers.size();
                _error = nullptr;
                ++_generation;
            }
            _ready.notify_all();
            consume();
            std::unique_lock lock(_mutex);
            _done.wait(lock, [&] { return _active == 0; });
            _task = {};
            if (_error)
            {
                std::rethrow_exception(_error);
            }
        }
    };
}
