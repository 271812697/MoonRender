#pragma once
#include "core/geometry/GeometryHandles.h"

#include <Maths/FVector3.h>
#include <TopoShape.h>

#include <condition_variable>
#include <cstdint>
#include <exception>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace MOON::Geometry
{
	enum class ShapeMeasureKind : int32_t
	{
		Linear = 0,
		Surface = 1,
		BoxDiagonal = 2,
	};

	enum class CurveKind : int32_t
	{
		Other = 0,
		Line = 1,
		Circle = 2,
	};

	enum class ShapeExportFormat : int32_t
	{
		Stl = 0,
		Step = 1,
	};

	/** Result of a foreground geometry command. */
	struct GeometryResult
	{
		bool ok = false;
		bool hasShape = false;
		Part::TopoShape shape;
		std::vector<Part::TopoShape> shapes;
		double value = 0.0;
		bool hasPoint = false;
		Maths::FVector3 point;
		bool hasDirection = false;
		Maths::FVector3 direction;
		bool hasXAxis = false;
		Maths::FVector3 xAxis;
		bool hasYAxis = false;
		Maths::FVector3 yAxis;
		int32_t curveKind = static_cast<int32_t>(CurveKind::Other);
	};

	/** Completion slots for request/response geometry commands.
	 *
	 * A command that produces a result carries a GeometryResultHandle; the producer waits on it,
	 * the backend completes or fails it on the geometry thread. The slot is a handle-addressed
	 * object, not a caller stack pointer, so it is safe for the backend to write it while the
	 * producer waits, and an invalid/released handle is reported instead of dereferenced. */
	class GeometryResultTable
	{
	public:
		GeometryResultHandle Allocate();
		void Complete(GeometryResultHandle p_handle, GeometryResult p_result);
		void Fail(GeometryResultHandle p_handle, std::exception_ptr p_error);
		/** Blocks until the result is ready. Rethrows a failed command's exception. */
		GeometryResult Wait(GeometryResultHandle p_handle);
		/** Frees the slot. Call after Wait/Take. */
		void Release(GeometryResultHandle p_handle);

		/** Fails every pending slot (used when the service stops). */
		void FailAll(std::exception_ptr p_error);

	private:
		struct Slot
		{
			std::mutex mutex;
			std::condition_variable condition;
			bool done = false;
			GeometryResult result;
			std::exception_ptr error;
		};

		std::shared_ptr<Slot> Find(GeometryResultHandle p_handle) const;

		mutable std::mutex m_lock;
		std::unordered_map<uint64_t, std::shared_ptr<Slot>> m_slots;
		uint64_t m_next = 1;
	};
}
