#include "Sketcher/SketcherObjManager.h"
#include "Sketcher/SketcherObj.h"
#include "feature/FeatureBody.h"
#include "feature/FeatureLinks.h"
#include "feature/FeatureOps.h"
#include <Precision.hxx>
#include <TopAbs.hxx>
#include <memory>
#include <unordered_map>
#include <vector>

namespace MOON {
	class SketcherObjManager::SketcherObjManagerInternal {
	public:
		SketcherObjManagerInternal(SketcherObjManager* s) : self(s) {
		}
		~SketcherObjManagerInternal() {
		}
	private:
		friend SketcherObjManager;
		SketcherObjManager* self = nullptr;
		FeatureRef currentSketcher;
		std::vector<FeatureRef> sketchers;
		/** The sketch business data, keyed by the sketch feature's handle. */
		std::unordered_map<uint64_t, std::shared_ptr<SketcherObj>> objects;
	};

	namespace {
		/** The sketch whose plane the pattern/mirror derives its axis from: the sketch that
		 * the feature's base chain uses as profile, or the sketch currently being edited. */
		SketcherObj* FindBaseSketch(SketcherObjManager& p_manager, FeatureRef p_feature)
		{
			for (FeatureRef f = FeatureOps::BaseFeature(p_feature); f;
				f = FeatureOps::BaseFeature(f))
			{
				if (SketcherObj* sketch = p_manager.GetSketchObject(f)) {
					return sketch;
				}
				const FeatureRef profile = GetProfile(f);
				if (SketcherObj* sketch = p_manager.GetSketchObject(profile)) {
					return sketch;
				}
			}
			return p_manager.GetCurrentActiveSketcherObj();
		}
	}

	SketcherObjManager& SketcherObjManager::instance() {
		static SketcherObjManager sketcherManager;
		return sketcherManager;
	}
	SketcherObjManager::~SketcherObjManager()
	{
		delete mInternal;
	}
	FeatureRef SketcherObjManager::CreateSketcherFeature()
	{
		const FeatureRef feature
			= MOON::FeatureOps::Create("SketcherFeature", "sketcher", "Sketcher", 0);
		addSketcherFeature(feature);
		return feature;
	}
	FeatureRef SketcherObjManager::GetCurrentActiveSketcherFeature()
	{
		return mInternal->currentSketcher;
	}
	FeatureRef SketcherObjManager::GetLastSketcherFeature()
	{
		if (!mInternal->sketchers.empty()) {
			return mInternal->sketchers.back();
		}
		return FeatureRef{};
	}
	SketcherObj* SketcherObjManager::GetCurrentActiveSketcherObj()
	{
		return GetSketchObject(GetCurrentActiveSketcherFeature());
	}
	SketcherObj* SketcherObjManager::GetSketchObject(FeatureRef p_feature) const
	{
		if (!p_feature) {
			return nullptr;
		}
		const auto it = mInternal->objects.find(p_feature.GetGeometryHandle().value);
		return it != mInternal->objects.end() ? it->second.get() : nullptr;
	}
	SketcherObj* SketcherObjManager::GetSketchObjectUnder(FeatureRef p_feature) const
	{
		if (SketcherObj* sketch = GetSketchObject(p_feature)) {
			return sketch;
		}
		return GetSketchObject(GetProfile(p_feature));
	}
	void SketcherObjManager::setCurrentActiveSketcherFeature(FeatureRef obj)
	{
		for (FeatureRef known : mInternal->sketchers) {
			if (known == obj) {
				mInternal->currentSketcher = obj;
			}
		}
	}
	void SketcherObjManager::addSketcherFeature(FeatureRef p_feature)
	{
		if (!p_feature || !FeatureOps::IsType(p_feature, "SketcherFeature")) {
			return;
		}
		bool known = false;
		for (FeatureRef existing : mInternal->sketchers) {
			if (existing == p_feature) {
				known = true;
				break;
			}
		}
		if (!known) {
			mInternal->sketchers.push_back(p_feature);
		}
		const uint64_t key = p_feature.GetGeometryHandle().value;
		if (mInternal->objects.find(key) == mInternal->objects.end()) {
			auto sketch = std::make_shared<SketcherObj>();
			sketch->setName(FeatureOps::FeatureName(p_feature));
			mInternal->objects.emplace(key, std::move(sketch));
		}
	}
	void SketcherObjManager::removeSketcherFeature(FeatureRef p_feature)
	{
		if (!p_feature) {
			return;
		}
		for (int i = 0; i < static_cast<int>(mInternal->sketchers.size()); ++i) {
			if (mInternal->sketchers[i] == p_feature) {
				mInternal->sketchers.erase(mInternal->sketchers.begin() + i);
				break;
			}
		}
		mInternal->objects.erase(p_feature.GetGeometryHandle().value);
		if (mInternal->currentSketcher == p_feature) {
			mInternal->currentSketcher = FeatureRef{};
		}
	}
	bool SketcherObjManager::CommitFeatureShape(FeatureRef p_feature)
	{
		SketcherObj* sketch = GetSketchObject(p_feature);
		if (sketch == nullptr) {
			return false;
		}
		// The sketch builds its final shape on the business side; the feature system receives
		// only that TopoShape (and the profile face the features above it use).
		sketch->makeDone();
		std::vector<Part::TopoShape> parts;
		const Part::TopoShape faces = sketch->getDoneFaceShape();
		if (!faces.isNull()) {
			for (const Part::TopoShape& face : faces.getSubTopoShapes(TopAbs_FACE)) {
				parts.push_back(face);
			}
		}
		for (const Part::TopoShape& freeWire : sketch->getDoneFreeWires()) {
			parts.push_back(freeWire);
		}
		Part::TopoShape shape;
		if (!parts.empty()) {
			// One part is the shape itself: a sketch of a single closed outline is its face,
			// which is what the features above want to be handed.
			shape.makeElementCompound(
				parts,
				nullptr,
				Part::TopoShape::SingleShapeCompoundCreationPolicy::returnShape);
		}
		FeatureOps::SetSketchResult(p_feature, shape, faces);
		return true;
	}
	bool SketcherObjManager::ApplySketchAxis(FeatureRef p_feature, int p_axis)
	{
		SketcherObj* sketch = FindBaseSketch(*this, p_feature);
		if (sketch == nullptr) {
			return false;
		}
		const Base::Vector3d origin = sketch->getPlaneOrigin();
		Base::Vector3d direction;
		switch (p_axis) {
			case FeatureOps::PolarAxisSketchX:
				direction = sketch->getPlaneXAxis();
				break;
			case FeatureOps::PolarAxisSketchY:
				direction = sketch->getPlaneYAxis();
				break;
			default: {
				double normal[3] = {0.0, 0.0, 1.0};
				sketch->getPlaneNormal(normal);
				direction = Base::Vector3d(normal[0], normal[1], normal[2]);
				break;
			}
		}
		if (direction.Length() < Precision::Confusion()) {
			return false;
		}
		FeatureOps::SetPolarAxis(
			p_feature,
			gp_Ax1(
				gp_Pnt(origin.x, origin.y, origin.z),
				gp_Dir(direction.x, direction.y, direction.z)));
		FeatureOps::SetPolarAxisType(p_feature, p_axis);
		return true;
	}
	bool SketcherObjManager::ApplySketchDirection(
		FeatureRef p_feature, int p_direction, int p_axis)
	{
		SketcherObj* sketch = FindBaseSketch(*this, p_feature);
		if (sketch == nullptr) {
			return false;
		}
		Base::Vector3d axis;
		switch (p_axis) {
			case FeatureOps::LinearDirectionSketchX:
				axis = sketch->getPlaneXAxis();
				break;
			case FeatureOps::LinearDirectionSketchY:
				axis = sketch->getPlaneYAxis();
				break;
			default: {
				double normal[3] = {0.0, 0.0, 1.0};
				sketch->getPlaneNormal(normal);
				axis = Base::Vector3d(normal[0], normal[1], normal[2]);
				break;
			}
		}
		if (axis.Length() < Precision::Confusion()) {
			return false;
		}
		const gp_Dir dir(axis.x, axis.y, axis.z);
		if (p_direction == 2) {
			FeatureOps::SetLinearDirection(p_feature, 2, dir);
			FeatureOps::SetLinearDirectionType2(p_feature, p_axis);
		}
		else {
			FeatureOps::SetLinearDirection(p_feature, 1, dir);
			FeatureOps::SetLinearDirectionType(p_feature, p_axis);
		}
		return true;
	}
	bool SketcherObjManager::ApplySketchPlane(FeatureRef p_feature, int p_plane)
	{
		SketcherObj* sketch = FindBaseSketch(*this, p_feature);
		if (sketch == nullptr) {
			return false;
		}
		const Base::Vector3d origin = sketch->getPlaneOrigin();
		Base::Vector3d normal;
		switch (p_plane) {
			case FeatureOps::MirrorPlaneSketchX:
				// The plane that holds the X axis of the sketch runs along it, so the Y axis
				// is its normal.
				normal = sketch->getPlaneYAxis();
				break;
			case FeatureOps::MirrorPlaneSketchY:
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
		FeatureOps::SetMirrorPlane(
			p_feature,
			gp_Ax2(
				gp_Pnt(origin.x, origin.y, origin.z),
				gp_Dir(normal.x, normal.y, normal.z)));
		FeatureOps::SetMirrorPlaneType(p_feature, p_plane);
		return true;
	}
	bool SketcherObjManager::RefreshSketchDerivedFeatures(FeatureRef p_sketchFeature)
	{
		SketcherObj* sketch = GetSketchObject(p_sketchFeature);
		if (sketch == nullptr) {
			return false;
		}
		FeatureBody* body = FeatureBody::Containing(
			p_sketchFeature.GetGeometryHandle());
		if (body == nullptr) {
			return false;
		}
		bool changed = false;
		for (FeatureRef feature : body->getFeatureRefs()) {
			if (FeatureOps::IsType(feature, "PolarPatternFeature")) {
				const int axisType = FeatureOps::PolarAxisType(feature);
				if (axisType != FeatureOps::PolarAxisPickedEdge
					&& FindBaseSketch(*this, feature) == sketch) {
					changed |= ApplySketchAxis(feature, axisType);
				}
			}
			else if (FeatureOps::IsType(feature, "LinearPatternFeature")) {
				const int directionType = FeatureOps::LinearDirectionType(feature);
				if (directionType != FeatureOps::LinearDirectionPickedEdge
					&& FindBaseSketch(*this, feature) == sketch) {
					changed |= ApplySketchDirection(feature, 1, directionType);
				}
				const int directionType2 = FeatureOps::LinearDirectionType2(feature);
				if (directionType2 != FeatureOps::LinearDirectionPickedEdge
					&& FindBaseSketch(*this, feature) == sketch) {
					changed |= ApplySketchDirection(feature, 2, directionType2);
				}
			}
			else if (FeatureOps::IsType(feature, "MirrorFeature")) {
				const int planeType = FeatureOps::MirrorPlaneType(feature);
				if (planeType != FeatureOps::MirrorPlanePickedFace
					&& FindBaseSketch(*this, feature) == sketch) {
					changed |= ApplySketchPlane(feature, planeType);
				}
			}
		}
		return changed;
	}
	SketcherObjManager::SketcherObjManager() : mInternal(new SketcherObjManagerInternal(this))
	{
	}
}
