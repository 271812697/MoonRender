#include "feature/FeatureOps.h"

// The feature headers below carry a Part::TopoShape by value (their tool shape), so the
// complete type has to come first - the same order the other feature sources use.
#include "TopoShape.h"

#include "Sketcher/SketcherObj.h"
#include "feature/Feature.h"
#include "feature/FeatureBody.h"
#include "feature/FeatureLinks.h"
#include "feature/FeatureData.h"
#include "feature/FeatureGeomData.h"
#include "feature/FeatureLinkData.h"
#include "feature/FeatureType.h"
#include "core/EcsContext.h"
#include "core/component/CTopoShape.h"
#include "core/component/TopoShapeManager.h"
#include <Core/SceneSystem/Scene.h>
#include <Ecs/EntityInfoManager.h>
#include <Ecs/TransformManager.h>
#include "core/log.h"

#include <TopAbs.hxx>

#include <cstring>
#include <iterator>

namespace MOON
{
	namespace FeatureOps
	{
		namespace
		{
			/** One row of the table: the name a document stores, and how to make it.
			 *
			 * The parameters are the ones a document can carry next to the name - the
			 * feature's name, its tag and its "add or subtract" argument. A type that does
			 * not use one of them simply leaves it alone. */
			using CreateFn = Feature* (*)(
				const std::string& p_name,
				const std::string& p_tag,
				int p_addSubType);

			struct Entry
			{
				const char* name;
				CreateFn create;
			};

			/** A feature that is only its data: there is no class per type any more, so every
			 * feature in the chain is this one object, and the type in its row is what says
			 * which operations it has. The tag stays the one the old class used, because that
			 * is what the tree and the panels key their icons on. */
			Feature* MakeDataOnly(
				const std::string& p_name,
				const std::string& p_tag,
				const char* p_type)
			{
				Feature* feature = new Feature(p_name, p_tag);
				if (FeatureData* data = feature->Data()) {
					data->type = p_type;
				}
				return feature;
			}

			// The one list. Adding a feature type means adding a line here and nothing else:
			// the document reads, FeatureOps::IsKnown and AllTypes() all come from it.
			const Entry kEntries[] =
			{
				{ "SketcherFeature", [](const std::string& n, const std::string&, int) {
					Feature* feature = MakeDataOnly(n, "Sketcher", "SketcherFeature");
					CreateSketch(*feature);
					return feature; } },
				{ "ExtrudeFeature", [](const std::string& n, const std::string&, int add) {
					Feature* feature = MakeDataOnly(
						n, add == 0 ? "Pad" : "Pocket", "ExtrudeFeature");
					CreateExtrude(*feature, add);
					return feature; } },
				{ "RevolveFeature", [](const std::string& n, const std::string&, int add) {
					Feature* feature = MakeDataOnly(
						n, add == 0 ? "Revolve" : "Groove", "RevolveFeature");
					CreateRevolve(*feature, add);
					return feature; } },
				{ "FilletFeature", [](const std::string& n, const std::string&, int) {
					Feature* feature = MakeDataOnly(n, "Fillet", "FilletFeature");
					CreateFillet(*feature);
					return feature; } },
				{ "ChamferFeature", [](const std::string& n, const std::string&, int) {
					Feature* feature = MakeDataOnly(n, "Chamfer", "ChamferFeature");
					CreateChamfer(*feature);
					return feature; } },
				// It has no class of its own any more: the type in its row is what says
				// which operations it has, and they live in FeatureOpsThickness.cpp.
				{ "ThicknessFeature", [](const std::string& n, const std::string&, int) {
					Feature* feature = MakeDataOnly(n, "Thickness", "ThicknessFeature");
					CreateThickness(*feature);
					return feature; } },
				{ "DatumLineFeature", [](const std::string& n, const std::string&, int) {
					Feature* feature = MakeDataOnly(n, "DatumLine", "DatumLineFeature");
					CreateDatumLine(*feature);
					return feature; } },
				{ "DatumPlaneFeature", [](const std::string& n, const std::string&, int) {
					Feature* feature = MakeDataOnly(n, "DatumPlane", "DatumPlaneFeature");
					CreateDatumPlane(*feature);
					return feature; } },
				{ "PipeFeature", [](const std::string& n, const std::string&, int add) {
					Feature* feature = MakeDataOnly(
						n, add == 0 ? "Pipe" : "PipeCut", "PipeFeature");
					CreatePipe(*feature, add);
					return feature; } },
				{ "PolarPatternFeature", [](const std::string& n, const std::string&, int) {
					Feature* feature = MakeDataOnly(n, "PolarPattern", "PolarPatternFeature");
					CreatePolarPattern(*feature);
					return feature; } },
				{ "LinearPatternFeature", [](const std::string& n, const std::string&, int) {
					Feature* feature = MakeDataOnly(
						n, "LinearPattern", "LinearPatternFeature");
					CreateLinearPattern(*feature);
					return feature; } },
				{ "MirrorFeature", [](const std::string& n, const std::string&, int) {
					Feature* feature = MakeDataOnly(n, "Mirror", "MirrorFeature");
					CreateMirror(*feature);
					return feature; } },
				{ "LoftFeature", [](const std::string& n, const std::string&, int add) {
					Feature* feature = MakeDataOnly(
						n, add == 0 ? "Loft" : "LoftCut", "LoftFeature");
					CreateLoft(*feature, add);
					return feature; } },
				{ "HelixFeature", [](const std::string& n, const std::string&, int add) {
					Feature* feature = MakeDataOnly(
						n, add == 0 ? "Helix" : "HelixCut", "HelixFeature");
					CreateHelix(*feature, add);
					return feature; } },
				// A shape on its own: an imported one, or a primitive. It is the same class as
				// every other feature; only the type in its row tells it apart.
				{ "Feature3D", [](const std::string& n, const std::string& tag, int) {
					return static_cast<Feature*>(new Feature(n, tag)); } },
			};

			const Entry* Find(std::string const& p_type)
			{
				for (const Entry& entry : kEntries) {
					if (p_type == entry.name) {
						return &entry;
					}
				}
				return nullptr;
			}
		}

		Feature* Create(
			const std::string& p_type,
			const std::string& p_name,
			const std::string& p_tag,
			int p_addSubType)
		{
			const Entry* entry = Find(p_type);
			return entry != nullptr ? entry->create(p_name, p_tag, p_addSubType) : nullptr;
		}

		std::vector<const char*> AllTypes()
		{
			std::vector<const char*> types;
			types.reserve(std::size(kEntries));
			for (const Entry& entry : kEntries) {
				types.push_back(entry.name);
			}
			return types;
		}

		bool IsKnown(const std::string& p_type)
		{
			return Find(p_type) != nullptr;
		}

		bool IsType(Feature const& p_feature, const char* p_type)
		{
			const char* type = FeatureTypeOf(&p_feature);
			return type != nullptr && p_type != nullptr && std::strcmp(type, p_type) == 0;
		}

		namespace
		{
			/** What a feature type does: its shape operation, and whether what it produces takes
			 * material away. One row per type, so adding a type is one line here instead of three
			 * chains of `if (strcmp)`.
			 *
			 * `isSubtractive` must answer what the type's old class answered, because a pattern
			 * in its "feature" mode picks fuse or cut from it (TransformHelper): the five types
			 * that carry an add/subtract flag answer with it (a pocket, a groove, a cut helix
			 * takes material away just like a cut revolve or a cut loft), and Chamfer/Fillet
			 * answer with the flag their execute() computes. A nullptr would silently fuse a
			 * pocket's pattern in instead of cutting it out. */
			struct Operation
			{
				const char* type;
				bool (*execute)(Feature&);
				bool (*isSubtractive)(Feature const&);
			};

			constexpr Operation kOperations[] = {
				{ "ThicknessFeature", ExecuteThickness, nullptr },
				{ "DatumLineFeature", ExecuteDatumLine, nullptr },
				{ "DatumPlaneFeature", ExecuteDatumPlane, nullptr },
				{ "ExtrudeFeature", ExecuteExtrude, ExtrudeIsSubtractive },
				{ "PipeFeature", ExecutePipe, PipeIsSubtractive },
				{ "HelixFeature", ExecuteHelix, HelixIsSubtractive },
				{ "SketcherFeature", ExecuteSketch, nullptr },
				{ "LoftFeature", ExecuteLoft, LoftIsSubtractive },
				{ "FilletFeature", ExecuteFillet, FilletIsSubtractive },
				{ "ChamferFeature", ExecuteChamfer, ChamferIsSubtractive },
				{ "RevolveFeature", ExecuteRevolve, RevolveIsSubtractive },
				{ "MirrorFeature", ExecuteMirror, nullptr },
				{ "PolarPatternFeature", ExecutePolarPattern, nullptr },
				{ "LinearPatternFeature", ExecuteLinearPattern, nullptr },
			};

			/// The row of the table a feature's type names, or nullptr for a type that is not in
			/// it (a feature class that still builds itself, an unknown type from an old file).
			Operation const* OperationOf(Feature const& p_feature)
			{
				const char* type = FeatureTypeOf(&p_feature);
				if (type == nullptr) {
					return nullptr;
				}
				for (Operation const& operation : kOperations) {
					if (std::strcmp(type, operation.type) == 0) {
						return &operation;
					}
				}
				return nullptr;
			}
		}

		bool IsToolSubtractive(Feature const& p_feature)
		{
			// Everything the table knows answers here; a feature that is still a class of its own
			// (none of the modelled types are, but a shape feature may be) answers with its own
			// virtual.
			Operation const* operation = OperationOf(p_feature);
			if (operation != nullptr) {
				return operation->isSubtractive != nullptr
					? operation->isSubtractive(p_feature)
					: false;
			}
			return p_feature.isToolSubtractive();
		}

		bool Execute(Feature& p_feature)
		{
			// The operation each type is, in one place (see kOperations above).
			Operation const* operation = OperationOf(p_feature);
			if (operation != nullptr) {
				return operation->execute(p_feature);
			}
			return p_feature.execute();
		}

		// -------------------------------------------------------------- geometry

		Feature* FeatureOfEntity(::Ecs::Entity p_entity)
		{
			if (p_entity.isNull()) {
				return nullptr;
			}
			// Every body answers for the features in it; the first one that knows the entity owns
			// it (a feature belongs to exactly one chain).
			for (FeatureBody* body : FeatureBody::All()) {
				if (body == nullptr) {
					continue;
				}
				if (Feature* feature = body->FeatureOfEntity(p_entity)) {
					return feature;
				}
			}
			return nullptr;
		}

		namespace
		{
			/// The scene's transform rows for a feature's entity, or nullptr when it has no scene
			/// or no row (a feature that is out of the scene while a panel has it rolled back).
			Ecs::TransformManager const* TransformRowsOf(Feature const& p_feature)
			{
				Core::SceneSystem::Scene* scene = p_feature.GetScene();
				if (scene == nullptr) {
					return nullptr;
				}
				return &scene->GetTransformManager();
			}

			bool TransformRowOf(
				Feature const& p_feature,
				Ecs::TransformManager const*& p_manager,
				Ecs::TransformManager::Instance& p_instance)
			{
				p_manager = TransformRowsOf(p_feature);
				if (p_manager == nullptr
					|| !p_manager->HasComponent(p_feature.GetEntity())) {
					return false;
				}
				p_instance = p_manager->GetInstance(p_feature.GetEntity());
				return true;
			}
		}

		Maths::FMatrix4 FeatureLocalMatrix(Feature const& p_feature)
		{
			Ecs::TransformManager const* manager = nullptr;
			Ecs::TransformManager::Instance instance = 0;
			if (!TransformRowOf(p_feature, manager, instance)) {
				return Maths::FMatrix4();
			}
			return manager->GetLocalMatrix(instance);
		}

		Part::TopoShape& FeatureShape(Feature& p_feature)
		{
			// The row the CTopoShape handle reads through; made on demand, so a feature that has
			// not been drawn yet still has somewhere to keep its shape.
			Part::TopoShapeManager& shapes = GetEcsContext.GetTopoShapeManager();
			const ::Ecs::Entity entity = p_feature.GetEntity();
			if (shapes.HasComponent(entity)) {
				return shapes.GetData(shapes.GetInstance(entity)).mTopoShape;
			}
			// No row: the feature is out of the scene, and its handle keeps the state in the
			// staging copy instead (core/component/CTopoShape.h). Asking it first is what makes
			// this accessor interchangeable with the actor-side GetTopoShape(): making an empty
			// row here would silently drop the shape of a feature a panel has rolled back.
			// The handle is the entity's (it sits on the anchor actor the entity is drawn
			// through), so it is asked by entity like everything else here.
			if (auto* handle = FeatureShapeHandle(p_feature)) {
				return handle->GetTopoShape();
			}
			shapes.Create(entity, Part::TopoShapeData());
			return shapes.GetData(shapes.GetInstance(entity)).mTopoShape;
		}

		std::string FeatureName(Feature const& p_feature)
		{
			Core::SceneSystem::Scene* scene = p_feature.GetScene();
			if (scene != nullptr) {
				Ecs::EntityInfoManager& infos = scene->GetEntityInfoManager();
				if (infos.HasComponent(p_feature.GetEntity())) {
					return infos.Get(infos.GetInstance(p_feature.GetEntity())).name;
				}
			}
			// No row: the feature is out of the scene, and the actor keeps the copy - which is
			// what a call site used to get from GetName(). Answering with it keeps this accessor
			// and the actor interchangeable in every state, like FeatureShape.
			return p_feature.GetName();
		}

		std::string FeatureTag(Feature const& p_feature)
		{
			Core::SceneSystem::Scene* scene = p_feature.GetScene();
			if (scene != nullptr) {
				Ecs::EntityInfoManager& infos = scene->GetEntityInfoManager();
				if (infos.HasComponent(p_feature.GetEntity())) {
					return infos.Get(infos.GetInstance(p_feature.GetEntity())).tag;
				}
			}
			return p_feature.GetTag();
		}

		namespace
		{
			/** Writes one half of a feature's identity - the write side of FeatureName/FeatureTag.
			 *
			 * The scene's row (Ecs::EntityInfoManager) is what the tree shows and what a document
			 * saves. It is the only place the identity is kept: a feature holds no copy of its own,
			 * so a feature that is out of the scene simply has no name until it comes back - the
			 * rows of an entity are the scene's, and a feature keeps nothing besides its entity.
			 */
			void WriteIdentity(Feature& p_feature, std::string const& p_value, bool p_isTag)
			{
				Core::SceneSystem::Scene* scene = p_feature.GetScene();
				if (scene == nullptr) {
					return;
				}
				Ecs::EntityInfoManager& infos = scene->GetEntityInfoManager();
				if (!infos.HasComponent(p_feature.GetEntity())) {
					return;
				}
				if (p_isTag) {
					infos.SetTag(p_feature.GetEntity(), p_value);
				}
				else {
					infos.SetName(p_feature.GetEntity(), p_value);
				}
			}
		}

		void SetFeatureName(Feature& p_feature, const std::string& p_name)
		{
			WriteIdentity(p_feature, p_name, /*isTag*/ false);
		}

		void SetFeatureTag(Feature& p_feature, const std::string& p_tag)
		{
			WriteIdentity(p_feature, p_tag, /*isTag*/ true);
		}

		Core::ECS::Components::CTopoShape* FeatureShapeHandle(Feature const& p_feature)
		{
			// The handle is a component of the entity, in the scene's per-type store: asking for
			// it by entity is what keeps working once the actor a feature was is gone and the
			// entity is drawn through an anchor actor instead (stage S4).
			Core::SceneSystem::Scene* scene = p_feature.GetScene();
			if (scene == nullptr) {
				return nullptr;
			}
			return MOON::TopoShapeHandleOf(*scene, p_feature.GetEntity());
		}

		void RefreshShapeDisplay(Feature const& p_feature)
		{
			if (auto* handle = FeatureShapeHandle(p_feature))
			{
				handle->discretizationShape();
			}
		}

		void FeatureLocalPose(
			Feature const& p_feature,
			Maths::FVector3& p_position,
			Maths::FQuaternion& p_rotation,
			Maths::FVector3& p_scale)
		{
			// The identity pose first, so a feature without a transform row answers with the same
			// thing an unattached actor did.
			p_position = Maths::FVector3(0.0f, 0.0f, 0.0f);
			p_rotation = Maths::FQuaternion();
			p_scale = Maths::FVector3(1.0f, 1.0f, 1.0f);
			Ecs::TransformManager const* manager = nullptr;
			Ecs::TransformManager::Instance instance = 0;
			if (!TransformRowOf(p_feature, manager, instance)) {
				return;
			}
			p_position = manager->GetLocalPosition(instance);
			p_rotation = manager->GetLocalRotation(instance);
			p_scale = manager->GetLocalScale(instance);
		}

		void SetFeatureLocalPose(
			Feature const& p_feature,
			const Maths::FVector3& p_position,
			const Maths::FQuaternion& p_rotation,
			const Maths::FVector3& p_scale)
		{
			Core::SceneSystem::Scene* scene = p_feature.GetScene();
			if (scene == nullptr) {
				return;
			}
			Ecs::TransformManager& manager = scene->GetTransformManager();
			if (!manager.HasComponent(p_feature.GetEntity())) {
				return;
			}
			const Ecs::TransformManager::Instance instance =
				manager.GetInstance(p_feature.GetEntity());
			manager.SetLocalPosition(instance, p_position);
			manager.SetLocalRotation(instance, p_rotation);
			manager.SetLocalScale(instance, p_scale);
		}

				Maths::FVector3 FeatureWorldPosition(Feature const& p_feature)
		{
			Ecs::TransformManager const* manager = nullptr;
			Ecs::TransformManager::Instance instance = 0;
			if (!TransformRowOf(p_feature, manager, instance)) {
				return Maths::FVector3(0.0f, 0.0f, 0.0f);
			}
			return manager->GetWorldPosition(instance);
		}

		Maths::FVector3 FeatureWorldAxis(Feature const& p_feature, int p_axis)
		{
			Ecs::TransformManager const* manager = nullptr;
			Ecs::TransformManager::Instance instance = 0;
			if (!TransformRowOf(p_feature, manager, instance)) {
				return p_axis == 1 ? Maths::FVector3(0.0f, 1.0f, 0.0f)
					: p_axis == 2 ? Maths::FVector3(1.0f, 0.0f, 0.0f)
					: Maths::FVector3(0.0f, 0.0f, 1.0f);
			}
			switch (p_axis) {
			case 1: return manager->GetWorldUp(instance);
			case 2: return manager->GetWorldRight(instance);
			default: return manager->GetWorldForward(instance);
			}
		}

		Part::TopoShape ProfileFace(Feature& p_feature)
		{
			Feature* profile = GetProfile(p_feature);
			if (profile != nullptr) {
				if (SketcherObj* sketch = SketcherObjectOf(*profile)) {
					// The sketch keeps the face it produced, carrying the placement of its
					// plane; the pose of the sketch feature is applied on top of it.
					Part::TopoShape face = sketch->getDoneFaceShape();
					if (face.isNull()) {
						// Without this the prism below only reports a null input, which says
						// nothing about which sketch it came from.
						CORE_ERROR(
							"{0}: the profile sketch '{1}' has no face to build on",
							p_feature.GetName(),
							profile->GetName());
					}
					Feature::applyWorldTransform(*profile, face);
					return face;
				}
			}
			// No sketch: the profile is a face or an edge picked on the shape below - which is
			// what a pad built on the body is - and the feature stores it as a sub-shape
			// reference (subValues[0]). That lookup used to live in
			// FeatureBaseProfile::getProfileFace() and was dropped when the profile classes went
			// away (stage S5 of docs/FeatureRebuild.md): without it a pad on a picked face had no
			// profile at all and came out empty.
			Part::TopoShape subShape = p_feature.getBaseTopoFaceShape();
			if (subShape.isNull()) {
				CORE_ERROR(
					"{0}: it has no profile: neither a sketch nor a sub-shape that can be "
					"resolved on the shape below",
					p_feature.GetName());
				return subShape;
			}
			// A vertex is a point, so there is nothing to sweep: it can be *referenced* (that
			// is what the reference is kept for) but it is not a profile, and saying so beats
			// handing the face maker a point and letting it fail.
			if (subShape.getShape().ShapeType() == TopAbs_VERTEX) {
				CORE_ERROR(
					"{0}: the profile is a vertex; pick a face or a closed edge of the shape "
					"below",
					p_feature.GetName());
				return Part::TopoShape();
			}
			CORE_INFO(
				"{0}: the profile is the sub-shape '{1}' of the shape below",
				p_feature.GetName(),
				p_feature.getSubValues().empty() ? std::string("<none>")
					: p_feature.getSubValues().front());
			return subShape;
		}

		Part::TopoShape BaseSolidShape(Feature& p_feature)
		{
			// Walk down the base chain: the feature a pad/pocket/... is built on is normally the
			// body itself (a face of it was picked), and then the first step answers. When the
			// base is the profile sketch - a feature made from a sketch, which is how a sketch
			// drawn on a face is used - its shape is a face, and the body is what that sketch
			// sits on. Nothing below holds a solid for a first pad on a sketch on a datum plane,
			// and that is the empty answer (the pad is then its own shape).
			for (Feature* base = p_feature.getBaseFeature(); base != nullptr;
				base = base->getBaseFeature()) {
				Part::TopoShape shape = base->getWorldTopoShape();
				if (shape.isNull()) {
					continue;
				}
				if (shape.countSubShapes(TopAbs_SOLID) > 0) {
					return shape;
				}
			}
			return Part::TopoShape();
		}

		SketcherObj* SketcherObjectOf(Feature& p_feature)
		{
			// The row first: it is where the object lives (feature/FeatureLinkData.h). The
			// class is still here, so a feature whose row has not been filled in yet falls back
			// to it.
			if (SketchData* row
				= GetEcsContext.GetSketchManager().Find(p_feature.GetEntity())) {
				if (row->object) {
					return row->object.get();
				}
			}
			return nullptr;
		}

		void CreateSketch(Feature& p_feature)
		{
			// The sketch object is the feature's geometry, so it lives in the feature's row
			// (SketchData) rather than in a class. A key that is already there is left alone: a
			// document being read fills it in right after the feature was created.
			EcsManager<SketchData>& manager = GetEcsContext.GetSketchManager();
			if (!manager.HasComponent(p_feature.GetEntity())) {
				manager.Create(p_feature.GetEntity());
			}
			if (SketchData* row = manager.Find(p_feature.GetEntity())) {
				if (!row->object) {
					row->object = std::make_shared<SketcherObj>();
					// The sketch writes its own name into the messages it logs.
					row->object->setName(p_feature.GetName());
				}
			}
		}

		bool ExecuteSketch(Feature& p_feature)
		{
			SketcherObj* sketcher = SketcherObjectOf(p_feature);
			if (sketcher == nullptr) {
				return false;
			}
			// The faces, with the wires inside them drilled out as holes, are the sketch
			// object's: that is where the face maker runs (see SketcherObj::makeDone). What the
			// faces do not cover - the curves that enclose no region - is the rest of what the
			// user drew, and goes into the same shape beside them: the sketch is one thing on
			// screen and in the tree, and a reference to any of its curves resolves against the
			// same shape.
			std::vector<Part::TopoShape> parts;
			const Part::TopoShape faces = sketcher->getDoneFaceShape();
			if (!faces.isNull()) {
				for (Part::TopoShape& face : faces.getSubTopoShapes(TopAbs_FACE)) {
					parts.push_back(face);
				}
			}
			for (const Part::TopoShape& freeWire : sketcher->getDoneFreeWires()) {
				parts.push_back(freeWire);
			}

			Part::TopoShape shape;
			if (!parts.empty()) {
				// One part is the shape itself: a sketch of a single closed outline is its
				// face, which is what the features above want to be handed.
				shape.makeElementCompound(
					parts,
					nullptr,
					Part::TopoShape::SingleShapeCompoundCreationPolicy::returnShape);
			}
			p_feature.setResultShape(shape);
			CORE_INFO("[Sketcher] {0}: built", p_feature.GetName());
			return true;
		}

		Feature* AsSketch(Feature* p_feature)
		{
			if (p_feature == nullptr || !IsType(*p_feature, "SketcherFeature")) {
				return nullptr;
			}
			return p_feature;
		}

		SketcherObj* SketchObjectUnder(Feature& p_feature)
		{
			if (SketcherObj* own = SketcherObjectOf(p_feature)) {
				return own;
			}
			Feature* profile = GetProfile(p_feature);
			return profile != nullptr ? SketcherObjectOf(*profile) : nullptr;
		}

		void SetProfile(Feature& p_feature, Feature* p_profile)
		{
			MOON::SetProfile(p_feature, p_profile);
		}

		gp_Vec ExtrudeDirection(Feature const& p_feature)
		{
			// The pad has no class of its own any more, so its direction is the row only; a
			// linear pattern keeps two directions in the same row type.
			if (DirectionData* row
				= GetEcsContext.GetDirectionManager().Find(p_feature.GetEntity())) {
				return row->direction;
			}
			return gp_Vec(0.0, 0.0, 1.0);
		}

		void SetExtrudeDirection(Feature& p_feature, const gp_Vec& p_direction)
		{
			EcsManager<DirectionData>& manager = GetEcsContext.GetDirectionManager();
			if (!manager.HasComponent(p_feature.GetEntity())) {
				manager.Create(p_feature.GetEntity());
			}
			if (DirectionData* row = manager.Find(p_feature.GetEntity())) {
				row->direction = p_direction;
			}
		}

		gp_Ax1 RevolveAxis(Feature const& p_feature)
		{
			// A revolve and a circular pattern each have an axis in their row; one row type
			// serves both, and only one of them can apply to a feature.
			if (AxisData* row = GetEcsContext.GetAxisManager().Find(p_feature.GetEntity())) {
				return row->axis;
			}
			return gp_Ax1();
		}

		void SetRevolveAxis(Feature& p_feature, const gp_Ax1& p_axis)
		{
			EcsManager<AxisData>& manager = GetEcsContext.GetAxisManager();
			if (!manager.HasComponent(p_feature.GetEntity())) {
				manager.Create(p_feature.GetEntity());
			}
			if (AxisData* row = manager.Find(p_feature.GetEntity())) {
				row->axis = p_axis;
			}
		}

		gp_Ax1 PolarAxis(Feature const& p_feature)
		{
			return RevolveAxis(p_feature);
		}

		void SetPolarAxis(Feature& p_feature, const gp_Ax1& p_axis)
		{
			SetRevolveAxis(p_feature, p_axis);
		}

		gp_Ax2 MirrorPlane(Feature const& p_feature)
		{
			// The mirror has no class of its own any more, so its plane is the row only.
			if (PlaneData* row = GetEcsContext.GetPlaneManager().Find(p_feature.GetEntity())) {
				return row->plane;
			}
			return gp_Ax2();
		}

		void SetMirrorPlane(Feature& p_feature, const gp_Ax2& p_plane)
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
}
