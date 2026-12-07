// The mirror, as an operation instead of a class.
//
// Same treatment as the fillet (see FeatureOpsFillet.cpp and stage "S5 wrap-up" of
// docs/FeatureRebuild.md): the object in the chain is a plain Feature3D whose row says
// "MirrorFeature", and this file is what that type does. The plane is the geometry row of
// feature/FeatureGeomData.h (double precision, because a gp_Ax2 in a row vector would be
// rounded); the originals are the RepeatData link row.

#include "TopoShape.h"

#include "core/EcsContext.h"
#include "core/log.h"
#include "feature/Feature.h"
#include "feature/FeatureData.h"
#include "feature/FeatureLinks.h"
#include "feature/FeatureOps.h"
#include "feature/FeatureParams.h"
#include "feature/TransformHelper.h"
#include "feature/TransformMode.h"

#include "ElementNamingUtils.h"
#include "Sketcher/SketcherObj.h"

#include <BRepAdaptor_Surface.hxx>
#include <BRepGProp.hxx>
#include <GProp_GProps.hxx>
#include <GeomAbs_Shape.hxx>
#include <Precision.hxx>
#include <TopoDS.hxx>
#include <gp_Trsf.hxx>
#include <tracy/Tracy.hpp>

#include <vector>

namespace MOON
{
	namespace FeatureOps
	{
		namespace
		{
			// The parameter readers and writers every operation shares (feature/FeatureParams.h).
			using namespace detail;

			void WritePlane(Feature& p_feature, const gp_Ax2& p_plane)
			{
				EcsManager<PlaneData>& manager = GetEcsContext.GetPlaneManager();
				if (!manager.HasComponent(p_feature.GetEntity())) {
					manager.Create(p_feature.GetEntity());
				}
				if (PlaneData* row = manager.Find(p_feature.GetEntity())) {
					row->plane = p_plane;
				}
			}
		}

		void CreateMirror(Feature& p_feature)
		{
			// The defaults are written into the row rather than kept in members, so what the
			// feature builds with and what a document writes for it are the same numbers. A
			// key that is already there is left alone (a document being read fills the row in
			// right after the feature was created).
			if (FeatureData* data = p_feature.Data()) {
				const auto has = [data](const char* p_key) {
					return data->parameters.find(p_key) != data->parameters.end();
				};
				if (!has("mode")) {
					// The "feature" mode is what FreeCAD defaults to as well: only the material
					// of the picked features is mirrored, onto the same base.
					data->SetInteger("mode", static_cast<int>(TransformMode::Feature));
				}
				if (!has("planeType")) {
					data->SetInteger("planeType", MirrorPlaneSketchNormal);
				}
			}
			// The plane starts as the XY plane of the world; the panel puts it where the user
			// wants it, and the operation re-reads it from the sketch for the sketch modes.
			WritePlane(p_feature, gp_Ax2(gp_Pnt(0.0, 0.0, 0.0), gp_Dir(0.0, 0.0, 1.0)));
		}

		int MirrorMode(Feature const& p_feature)
		{
			FeatureData const* data = ReadRow(p_feature);
			return data != nullptr
				? data->Integer("mode", static_cast<int>(TransformMode::Feature))
				: static_cast<int>(TransformMode::Feature);
		}

		void SetMirrorMode(Feature& p_feature, int p_mode)
		{
			if (FeatureData* data = p_feature.Data()) {
				data->SetInteger("mode", p_mode);
			}
		}

		int MirrorPlaneType(Feature const& p_feature)
		{
			FeatureData const* data = ReadRow(p_feature);
			return data != nullptr
				? data->Integer("planeType", MirrorPlaneSketchNormal)
				: MirrorPlaneSketchNormal;
		}

		void SetMirrorPlaneType(Feature& p_feature, int p_plane_type)
		{
			if (FeatureData* data = p_feature.Data()) {
				data->SetInteger("planeType", p_plane_type);
			}
		}

		bool MirrorApplySketchPlane(Feature& p_feature, int p_plane)
		{
			SketcherObj* sketch = p_feature.findBaseSketch();
			if (sketch == nullptr) {
				return false;
			}

			const Base::Vector3d origin = sketch->getPlaneOrigin();
			Base::Vector3d normal;
			switch (p_plane) {
			case MirrorPlaneSketchX:
				// The plane that holds the X axis of the sketch runs along it, so the Y axis
				// is its normal. FreeCAD mirrors across the horizontal axis of a sketch by
				// taking its vertical axis as that normal, which is the same thing.
				normal = sketch->getPlaneYAxis();
				break;
			case MirrorPlaneSketchY:
				normal = sketch->getPlaneXAxis();
				break;
			default: {
				double n[3] = {0.0, 0.0, 1.0};
				sketch->getPlaneNormal(n);
				normal = Base::Vector3d(n[0], n[1], n[2]);
				break;
			}
			}
			if (normal.Length() < Precision::Confusion()) {
				return false;
			}

			WritePlane(p_feature, gp_Ax2(
				gp_Pnt(origin.x, origin.y, origin.z),
				gp_Dir(normal.x, normal.y, normal.z)));
			SetMirrorPlaneType(p_feature, p_plane);
			return true;
		}

		bool MirrorApplyPlaneFromFace(Feature& p_feature, const Part::TopoShape& p_face)
		{
			if (p_face.isNull()) {
				return false;
			}

			TopoDS_Shape shape = p_face.getShape();
			if (shape.ShapeType() != TopAbs_FACE) {
				if (!p_face.hasSubShape(TopAbs_FACE)) {
					return false;
				}
				shape = p_face.getSubShape(TopAbs_FACE, 1);
			}

			BRepAdaptor_Surface adapt(TopoDS::Face(shape));
			if (adapt.GetType() != GeomAbs_Plane) {
				CORE_WARN(
					"[Mirror] {0}: the picked face is not planar, it cannot be a mirror "
					"plane",
					p_feature.GetName());
				return false;
			}

			// Any point of the plane will do as its location, so the centre of the face is
			// used; only the normal decides where the reflection lands.
			GProp_GProps props;
			BRepGProp::SurfaceProperties(shape, props);
			WritePlane(p_feature, gp_Ax2(
				props.CentreOfMass(), adapt.Plane().Axis().Direction()));
			SetMirrorPlaneType(p_feature, MirrorPlanePickedFace);
			return true;
		}

		bool ExecuteMirror(Feature& p_feature)
		{
			// Read off the row once: this runs on every recompute of the chain.
			const int mode = MirrorMode(p_feature);
			const int planeType = MirrorPlaneType(p_feature);
			try {
				Part::TopoShape baseShape = p_feature.getBaseTopoShape();
				if (baseShape.isNull()) {
					CORE_ERROR(
						"[Mirror] {0}: there is no shape below it to mirror",
						p_feature.GetName());
					return false;
				}

				// The plane belongs to the sketch the shape was built from, so it is read again
				// here rather than trusted from the last time the panel set it: moving that
				// sketch has to move the plane with it.
				if (planeType != MirrorPlanePickedFace) {
					MirrorApplySketchPlane(p_feature, planeType);
				}

				ZoneScopedN("Mirror");
				gp_Trsf reflection;
				reflection.SetMirror(MirrorPlane(p_feature));

				// The identity is the original, which the base holds already.
				std::vector<gp_Trsf> transformations;
				transformations.push_back(gp_Trsf());
				transformations.push_back(reflection);

				Part::TopoShape result;
				Part::TopoShape preview;
				if (mode == static_cast<int>(TransformMode::Feature)) {
					result = BuildFeatureModeResult(
						p_feature, GetOriginals(p_feature), transformations, preview);
				}
				else {
					// The original and its image, fused into one shape. The index keeps the
					// elements of the image apart from the ones they come from.
					std::vector<Part::TopoShape> instances;
					instances.reserve(2);
					instances.push_back(baseShape);
					instances.push_back(baseShape.makeElementTransform(
						reflection, Data::indexSuffix(2).c_str()));
					// The preview shows the image itself; the original is part of the shape that
					// is already on screen.
					preview = instances.back();
					result.makeElementFuse(instances);
				}
				if (result.isNull()) {
					CORE_ERROR(
						"[Mirror] {0}: fusing the mirror image produced no shape",
						p_feature.GetName());
					return false;
				}

				p_feature.getPreviewShape() = preview.isNull() ? result : preview;
				p_feature.setResultShape(result);
				CORE_INFO(
					"[Mirror] {0}: mirrored and kept the original", p_feature.GetName());
				return true;
			}
			catch (const Standard_Failure& e) {
				CORE_ERROR("[Mirror] {0}: {1}", p_feature.GetName(), e.GetMessageString());
			}
			catch (const Base::Exception& e) {
				CORE_ERROR("[Mirror] {0}: {1}", p_feature.GetName(), e.what());
			}
			catch (const std::exception& e) {
				CORE_ERROR("[Mirror] {0}: {1}", p_feature.GetName(), e.what());
			}
			catch (...) {
				CORE_ERROR("[Mirror] {0}: unknown error", p_feature.GetName());
			}
			return false;
		}
	}
}
