#pragma once
#include <condition_variable>
#include <cstdint>
#include <exception>
#include <functional>
#include <mutex>
#include <thread>
#include <stdexcept>
#include <vector>

namespace fs_utl
{
// Main-thread-owned executor. Tasks may only touch disjoint output rows and
// immutable inputs. No SDL, console, telemetry or thread_local render scopes.
class ParallelRows
{
public:

    // Stop and join all row workers.
    ~ParallelRows( )
    {
        stop( );
    }

    // Initialize the row executor.
    ParallelRows( ) = default;

    // Disable copying of this object and its state.
    ParallelRows( const ParallelRows& ) = delete;

    // Disable copying of this object and its state.
    ParallelRows& operator=( const ParallelRows& ) = delete;

    // Divide the rows between workers and wait for completion.
    void run( int rows, int count, const std::function<void( int, int )>& task )
    {
        if ( count < 1 || count > 8 || rows < 0 )
        {
            throw std::invalid_argument( "Invalid row partition" );
        }
        if ( count != count_ )
        {
            configure( count );
        }
        if ( count == 1 )
        {
            task( 0, rows );
            return;
        }
        {
            std::lock_guard lock( mutex_ );
            task_ = task;
            rows_ = rows;
            remaining_ = count - 1;
            failure_ = nullptr;
            ++generation_;
        }
        ready_.notify_all( );
        try
        {
            task( 0, rows / count );
        }
        catch ( ... )
        {
            recordFailure( );
        }
        std::unique_lock lock( mutex_ );
        finished_.wait( lock,
                        [&]
                        {
                            return remaining_ == 0;
                        } );
        task_ = { };
        const auto failure = failure_;
        lock.unlock( );
        if ( failure )
        {
            std::rethrow_exception( failure );
        }
    }

private:

    // Keep the first worker exception for the calling thread.
    void recordFailure( )
    {
        std::lock_guard lock( mutex_ );
        if ( !failure_ )
        {
            failure_ = std::current_exception( );
        }
    }

    // Signal all row workers to stop and join them.
    void stop( )
    {
        {
            std::lock_guard lock( mutex_ );
            stopping_ = true;
        }
        ready_.notify_all( );
        for ( auto& thread : threads_ )
        {
            thread.join( );
        }
        threads_.clear( );
        count_ = 1;
    }

    // Recreate the worker pool for the requested thread count.
    void configure( int count )
    {
        stop( );
        stopping_ = false;
        count_ = count;
        try
        {
            for ( int index = 1; index < count; ++index )
            {
                threads_.emplace_back(
                    [this, index, seen = generation_]( ) mutable
                    {
                        std::unique_lock lock( mutex_ );
                        while ( true )
                        {
                            ready_.wait( lock,
                                         [&]
                                         {
                                             return stopping_ || generation_ != seen;
                                         } );
                            if ( stopping_ )
                            {
                                return;
                            }
                            seen = generation_;
                            const int first = rows_ * index / count_;
                            const int last = rows_ * (index+1) / count_;
                            lock.unlock( );
                            try
                            {
                                task_( first, last );
                            }
                            catch ( ... )
                            {
                                recordFailure( );
                            }
                            lock.lock( );
                            if ( --remaining_ == 0 )
                            {
                                finished_.notify_one( );
                            }
                        }
                    } );
            }
        }
        catch ( ... )
        {
            stop( );
            throw;
        }
    }
    std::mutex mutex_;
    std::condition_variable ready_;
    std::condition_variable finished_;
    std::vector<std::thread> threads_;
    std::function<void( int, int )> task_;
    std::exception_ptr failure_;
    int count_ = 1;
    int rows_ = 0;
    int remaining_ = 0;
    uint64_t generation_ = 0;
    bool stopping_ = false;
};
}
