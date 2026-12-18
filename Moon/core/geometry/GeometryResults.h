#pragma once
#include "core/geometry/GeometryHandles.h"
#include "feature/FeatureSnapshot.h"

#include <Maths/FVector3.h>
#include <TopoShape.h>

#include <condition_variable>
#include <cstdint>
#include <exception>
#include <memory>
#include <mutex>
#include <string>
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

	/** Which derived value a QueryFeatureReference command computes after resolving the
	 * reference on the feature's shape. Shape returns the resolved TopoShape (for a caller
	 * that really needs geometry); the others return only the value the UI needs. */
	enum class SubShapeQueryKind : int32_t
	{
		Shape = 0,
		Exists = 1,
		FacePlane = 2,
		FaceNormal = 3,
		CurveAxis = 4,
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
		/** The feature a CreateFeature command made, when the result carries one. */
		FeatureHandle feature;
		/** Feature links returned by a GetFeatureLinks query (null entries are empty handles). */
		std::vector<FeatureHandle> features;
		/** String / string-list results (sub-values, reference names, type names). */
		std::string text;
		bool hasText = false;
		std::vector<std::string> strings;
		std::vector<std::vector<std::string>> stringLists;
		/** Composite query payloads that do not fit the single point/direction fields (two
		 * dragger placements, a diagonal and an edge length checked together, ...). */
		std::vector<Maths::FVector3> points;
		std::vector<Maths::FVector3> directions;
		std::vector<double> values;
		/** The parameter snapshot a CreateFeature command produced, installed in the editor's
		 * FeatureSnapshotStore before the handle is handed out. */
		std::shared_ptr<const FeatureParameters::FeatureSnapshot> parameterSnapshot;
	};

	/** Result handles for geometry commands (the R side of Filament's S/R pattern).
	 *
	 * Recording a result command allocates a handle immediately (the S side) and returns it
	 * without waiting; the geometry backend completes or fails the slot later. A handle is
	 * reference counted: the recorder owns one reference, and commands that consume a handle as
	 * an input retain it at record time and release it when they have read it. The caller can
	 * keep using the handle after completion, pass it to later commands, or wait for it
	 * explicitly. Wait() does not release; Release() drops the caller's reference. */
	class GeometryResultTable
	{
	public:
		/** Called after a result slot is completed or failed (including the fail-everything
		 * path when the service stops). Runs on the completing thread - the geometry thread
		 * for backend commands, the caller for inline commands - and must not block or call
		 * back into the table. The handler receives the handle so a registered async consumer
		 * can read the result later on the editor thread. */
		using CompletionHandler = void (*)(void* p_context, GeometryResultHandle p_handle);

		GeometryResultHandle Allocate();
		/** Takes an extra reference for an async consumer; pairs with Release(). */
		void Retain(GeometryResultHandle p_handle);
		/** Drops one reference; the slot dies when the last one is released. */
		void Release(GeometryResultHandle p_handle);

		void Complete(GeometryResultHandle p_handle, GeometryResult p_result);
		void Fail(GeometryResultHandle p_handle, std::exception_ptr p_error);
		/** Blocks until the result is ready. Rethrows a failed command's exception. The handle
		 * remains owned by the caller; call Release() when done. */
		GeometryResult Wait(GeometryResultHandle p_handle);

		/** Whether the slot is finished (successfully or with an error), without waiting. */
		bool IsDone(GeometryResultHandle p_handle) const;

		/** Non-blocking read for the geometry backend consuming a previous command's result.
		 * Returns false when the handle is invalid, unfinished, or failed. */
		bool TryRead(GeometryResultHandle p_handle, GeometryResult& p_result) const;

		/** Fails every pending slot (used when the service stops). */
		void FailAll(std::exception_ptr p_error);

		void SetCompletionHandler(
			CompletionHandler p_handler, void* p_context = nullptr);

	private:
		struct Slot
		{
			std::mutex mutex;
			std::condition_variable condition;
			bool done = false;
			GeometryResult result;
			std::exception_ptr error;
		};

		struct Entry
		{
			std::shared_ptr<Slot> slot;
			uint32_t references = 1;
		};

		std::shared_ptr<Slot> Find(GeometryResultHandle p_handle) const;
		void NotifyCompletion(GeometryResultHandle p_handle) const;

		mutable std::mutex m_lock;
		std::unordered_map<uint64_t, Entry> m_slots;
		uint64_t m_next = 1;
		CompletionHandler m_completionHandler = nullptr;
		void* m_completionContext = nullptr;
	};
}
