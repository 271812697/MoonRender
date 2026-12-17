#pragma once
#include <cstddef>

namespace Core::Command
{
	/** The ring of raw memory one batch of commands is recorded into.
	 *
	 * Generic transport: it knows nothing about a Driver, a command layout or a task system.
	 * The producer records into the current batch; the consumer walks published batches; the
	 * space is handed back through CommandBufferQueue. The allocation is twice the nominal
	 * capacity so a command that starts near the end of the ring can be written in one piece.
	 * Not thread safe by itself: CommandBufferQueue is the hand-off. */
	class CircularBuffer
	{
	public:
		struct Range
		{
			void* tail = nullptr;
			void* head = nullptr;
		};

		explicit CircularBuffer(size_t p_capacity);
		~CircularBuffer();

		CircularBuffer(const CircularBuffer&) = delete;
		CircularBuffer& operator=(const CircularBuffer&) = delete;

		/** Smallest unit the queue keeps free; a batch is rounded up to it. */
		static size_t GetBlockSize();

		size_t Size() const { return m_capacity; }
		bool IsEmpty() const { return m_tail == m_head; }
		size_t GetUsed() const;

		/** Reserves p_size bytes for the batch being recorded. */
		void* Allocate(size_t p_size);

		/** Hands the recorded range to the consumer and re-bases the writer for the next batch. */
		Range GetBuffer();

	private:
		char* m_data = nullptr;
		size_t m_capacity = 0;
		void* m_tail = nullptr;
		void* m_head = nullptr;
	};
}
