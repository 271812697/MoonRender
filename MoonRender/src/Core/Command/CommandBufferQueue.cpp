#include <Core/Command/CommandBufferQueue.h>

#include <algorithm>
#include <cassert>

namespace Core::Command
{
	namespace
	{
		size_t RangeSize(const CommandBufferQueue::Range& p_range)
		{
			return static_cast<size_t>(
				static_cast<char*>(p_range.end) - static_cast<char*>(p_range.begin));
		}

		size_t RoundUpToBlock(size_t p_size)
		{
			const size_t block = CircularBuffer::GetBlockSize();
			return (p_size + block - 1) & ~(block - 1);
		}
	}

	CommandBufferQueue::CommandBufferQueue(size_t p_requiredSize, size_t p_bufferSize)
		: m_circularBuffer(std::max(RoundUpToBlock(p_requiredSize), RoundUpToBlock(p_bufferSize))),
		m_requiredSize(RoundUpToBlock(p_requiredSize)),
		m_freeSpace(m_circularBuffer.Size())
	{
		assert(m_circularBuffer.Size() >= m_requiredSize);
	}

	CommandBufferQueue::~CommandBufferQueue() = default;

	void CommandBufferQueue::Flush()
	{
		if (m_circularBuffer.IsEmpty())
		{
			return;
		}

		const CircularBuffer::Range batch = m_circularBuffer.GetBuffer();
		const Range range{ batch.tail, batch.head };
		const size_t used = RangeSize(range);
		assert(used <= m_circularBuffer.Size());

		std::unique_lock lock(m_lock);
		assert(used <= m_freeSpace);
		m_freeSpace -= used;
		m_batches.push_back(range);
		m_condition.notify_all();

		if (m_freeSpace < m_requiredSize)
		{
			// The ring cannot guarantee space for the next batch: wait until the consumer gives
			// some back. Exit wakes the producer as well.
			m_condition.wait(lock, [this]() {
				return m_freeSpace >= m_requiredSize || m_exitRequested;
			});
		}
	}

	std::vector<CommandBufferQueue::Range> CommandBufferQueue::WaitForCommands()
	{
		std::unique_lock lock(m_lock);
		m_condition.wait(lock, [this]() {
			return m_exitRequested || !m_batches.empty();
		});
		if (m_exitRequested)
		{
			return {};
		}
		std::vector<Range> result;
		result.swap(m_batches);
		return result;
	}

	std::vector<CommandBufferQueue::Range> CommandBufferQueue::TakeCommands()
	{
		std::lock_guard lock(m_lock);
		if (m_exitRequested)
		{
			return {};
		}
		std::vector<Range> result;
		result.swap(m_batches);
		return result;
	}

	void CommandBufferQueue::ReleaseBuffer(const Range& p_range)
	{
		const size_t released = RangeSize(p_range);
		std::lock_guard lock(m_lock);
		m_freeSpace += released;
		m_condition.notify_all();
	}

	void CommandBufferQueue::ReleaseBuffers(const std::vector<Range>& p_ranges)
	{
		size_t released = 0;
		for (const Range& range : p_ranges)
		{
			released += RangeSize(range);
		}
		std::lock_guard lock(m_lock);
		m_freeSpace += released;
		m_condition.notify_all();
	}

	void CommandBufferQueue::RequestExit()
	{
		std::lock_guard lock(m_lock);
		m_exitRequested = true;
		m_condition.notify_all();
	}

	bool CommandBufferQueue::IsExitRequested() const
	{
		std::lock_guard lock(m_lock);
		return m_exitRequested;
	}

	size_t CommandBufferQueue::GetUsed() const
	{
		std::lock_guard lock(m_lock);
		return m_circularBuffer.Size() - m_freeSpace;
	}
}
