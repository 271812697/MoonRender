#pragma once
#include "core/geometry/GeometryBindings.h"
#include "core/geometry/GeometryCompletion.h"
#include "core/geometry/GeometryResults.h"

#include <Maths/FVector3.h>
#include <TopoDS_Shape.hxx>
#include <base/Matrix.h>

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>

namespace MOON
{
	class Feature;
	class SketcherObj;
}

namespace MOON::Geometry
{
	struct GeometryDispatcher;

	/** The geometry task system itself: methods, state and the geometry work.
	 *
	 * Only the geometry backend thread calls the command methods. Feature/Sketcher objects are
	 * still owned by the editor thread in this phase; the driver borrows them through
	 * GeometryBindings for foreground commands, and never captures a Feature pointer in a
	 * background command. Tessellation commands carry an OCCT shape handle instead. */
	class GeometryDriver
	{
	public:
		GeometryDriver(GeometryBindings& p_bindings, GeometryResultTable& p_results);
		GeometryDriver(const GeometryDriver&) = delete;
		GeometryDriver& operator=(const GeometryDriver&) = delete;

		/** Function-pointer table the recording side copies when it constructs a GeometryCommandStream. */
		GeometryDispatcher GetDispatcher() const;

		/** Batch wrapper hook (Filament's Driver::execute): the consumer walks a batch inside it. */
		template <typename Fn>
		void ExecuteBatch(Fn&& p_batch)
		{
			p_batch();
		}

		/** Results of background tessellation are reported here (set by GeometryService). */
		void SetTessellationHandler(TessellationHandler p_handler, void* p_context);
		void SetStopping(bool p_stopping);

#define DECL_GEOMETRY_API(methodName, paramsDecl, params) void methodName paramsDecl;
#include "core/geometry/GeometryDriverAPI.inc"

	private:
		Feature* ResolveFeature(FeatureHandle p_handle, GeometryResultHandle p_result);
		SketcherObj* ResolveSketch(SketchHandle p_handle, GeometryResultHandle p_result);
		void CompleteBool(GeometryResultHandle p_result, bool p_ok);
		void CompleteShape(GeometryResultHandle p_result, Part::TopoShape p_shape);
		void CompleteResult(GeometryResultHandle p_result, GeometryResult p_value);
		void Fail(GeometryResultHandle p_result, std::exception_ptr p_error);

		GeometryBindings& m_bindings;
		GeometryResultTable& m_results;
		mutable std::mutex m_handlerMutex;
		TessellationHandler m_tessellationHandler = nullptr;
		void* m_tessellationContext = nullptr;
		std::atomic<bool> m_stopping{ false };
	};
}
