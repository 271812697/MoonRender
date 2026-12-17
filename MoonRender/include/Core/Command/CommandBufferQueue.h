#pragma once
#include <Core/Command/CircularBuffer.h>

#include <condition_variable>
#include <mutex>
#include <vector>

namespace Core::Command
{
	/** Producer/consumer hand-off for command batches, with a CircularBuffer as storage.
	 *
	 * Generic transport: a task system records its commands into the circular buffer and
	 * publishes the written byte range with Flush(). The batch carries [begin, end), so the
	 * queue never needs to know the command layout or write a terminator. The consumer takes
	 * batches with WaitForCommands()/TakeCommands() and gives the memory back with
	 * ReleaseBuffer(s). The queue is FIFO; all geometry work, including tessellation, is
	 * recorded into this one stream, so command order is recording order.
	 */
	class CommandBufferQueue
	{
	public:
		struct Range
		{
			void* begin = nullptr;
			void* end = nullptr;
		};

		CommandBufferQueue(size_t p_requiredSize, size_t p_bufferSize);
		~CommandBufferQueue();

		CommandBufferQueue(const CommandBufferQueue&) = delete;
		CommandBufferQueue& operator=(const CommandBufferQueue&) = delete;

		CircularBuffer& GetCircularBuffer() noexcept { return m_circularBuffer; }
		CircularBuffer const& GetCircularBuffer() const noexcept { return m_circularBuffer; }

		/** Producer: publishes the recorded byte range and blocks while the ring cannot guarantee
		 * space for the next batch. Does nothing when nothing was recorded. */
		void Flush();

		/** Consumer: blocks until a batch is available, or until exit was requested. */
		std::vector<Range> WaitForCommands();

		/** Consumer, non-blocking form of WaitForCommands(). */
		std::vector<Range> TakeCommands();

		/** Gives the memory of executed batches back to the producer. */
		void ReleaseBuffer(const Range& p_range);
		void ReleaseBuffers(const std::vector<Range>& p_ranges);

		/** Makes a waiting consumer return (with an empty list) so its thread can end. */
		void RequestExit();

		bool IsExitRequested() const;

		/** Bytes published or being recorded that have not been released yet. */
		size_t GetUsed() const;

	private:
		CircularBuffer m_circularBuffer;
		size_t m_requiredSize = 0;

		mutable std::mutex m_lock;
		mutable std::condition_variable m_condition;
		std::vector<Range> m_batches;
		size_t m_freeSpace = 0;
		bool m_exitRequested = false;
	};
}
