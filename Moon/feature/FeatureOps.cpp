#include "feature/FeatureOps.h"
#include "feature/FeatureParameters.h"

// The restored feature headers carry a Part::TopoShape by value (their tool shape), so the
// complete type has to come first - the same order the other feature sources use.
#include "TopoShape.h"

#include "core/FeatureEntity.h"
#include "core/log.h"
#include "core/geometry/GeometryCompletion.h"
#include "core/geometry/GeometryService.h"
#include "core/component/CTopoShape.h"
#include "core/component/TopoShapePresentation.h"
#include "feature/ChamferFeature.h"
#include "feature/DatumLineFeature.h"
#include "feature/DatumPlaneFeature.h"
#include "feature/ExtrudeFeature.h"
#include "feature/Feature.h"
#include "feature/FeatureSnapshot.h"
#include "feature/FeatureBaseProfile.h"
#include "feature/FeatureBody.h"
#include "feature/FeatureManager.h"
#include "feature/FeatureType.h"
#include "feature/FilletFeature.h"
#include "feature/HelixFeature.h"
#include "feature/LinearPatternFeature.h"
#include "feature/LoftFeature.h"
#include "feature/MirrorFeature.h"
#include "feature/PipeFeature.h"
#include "feature/PolarPatternFeature.h"
#include "feature/RevolveFeature.h"
#include "feature/SketcherFeature.h"
#include "feature/ThicknessFeature.h"
#include "feature/TransformMode.h"

#include <Ecs/Scene.h>
#include <algorithm>
#include <cstddef>
#include <Ecs/TransformManager.h>

#include <TopAbs.hxx>

#include <cstring>
#include <iterator>

namespace MOON
{
	FeatureRef::FeatureRef(Feature const& p_feature) noexcept
		: handle(p_feature.GetGeometryHandle())
	{
	}

	FeatureRef::FeatureRef(Feature const* p_feature) noexcept
		: handle(p_feature != nullptr
			? p_feature->GetGeometryHandle() : Geometry::FeatureHandle{})
	{
	}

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

			/// Writes one of the raw float[3] members (FilletFeature::origin1, ...).
			void SetVector(float (&p_values)[3], float p_x, float p_y, float p_z)
			{
				p_values[0] = p_x;
				p_values[1] = p_y;
				p_values[2] = p_z;
			}

			/// Zeroes one of the raw float[3] members.
			void ClearVector(float (&p_values)[3])
			{
				SetVector(p_values, 0.0f, 0.0f, 0.0f);
			}

			Maths::FVector3 VectorFrom(float const (&p_values)[3])
			{
				return Maths::FVector3(p_values[0], p_values[1], p_values[2]);
			}

			/// The one list. Adding a feature type means adding a line here and nothing else:
			// the document reads, FeatureOps::IsKnown and AllTypes() all come from it.
			const Entry kEntries[] =
			{
				{ "SketcherFeature", [](const std::string& n, const std::string&, int) -> Feature* {
					// The sketch feature only stores the final TopoShape; the sketch editing
					// object lives on the business side (SketcherObjManager).
					return new SketcherFeature(n); } },
				{ "ExtrudeFeature", [](const std::string& n, const std::string&, int add) -> Feature* {
					auto* feature = new ExtrudeFeature(n, add);
					// The class leaves its direction to be set; the old default was +Z.
					feature->finalDir = gp_Vec(0.0, 0.0, 1.0);
					return feature; } },
				{ "RevolveFeature", [](const std::string& n, const std::string&, int add) -> Feature* {
					auto* feature = new RevolveFeature(n, add);
					// The class leaves its origin array uninitialised; it starts at the origin.
					ClearVector(feature->origin);
					return feature; } },
				{ "FilletFeature", [](const std::string& n, const std::string&, int) -> Feature* {
					auto* feature = new FilletFeature(n);
					// The four handle vectors start at the origin, not at whatever was in memory.
					ClearVector(feature->origin1);
					ClearVector(feature->origin2);
					ClearVector(feature->dir1);
					ClearVector(feature->dir2);
					return feature; } },
				{ "ChamferFeature", [](const std::string& n, const std::string&, int) -> Feature* {
					auto* feature = new ChamferFeature(n);
					ClearVector(feature->origin1);
					ClearVector(feature->origin2);
					ClearVector(feature->dir1);
					ClearVector(feature->dir2);
					return feature; } },
				{ "ThicknessFeature", [](const std::string& n, const std::string&, int) -> Feature* {
					auto* feature = new ThicknessFeature(n);
					// The two raw arrays are uninitialised in the class; the old defaults were
					// +Z for the direction and the origin for the handle point.
					SetVector(feature->dir, 0.0f, 0.0f, 1.0f);
					ClearVector(feature->midPoint);
					return feature; } },
				{ "DatumLineFeature", [](const std::string& n, const std::string&, int) -> Feature* {
					return new DatumLineFeature(n); } },
				{ "DatumPlaneFeature", [](const std::string& n, const std::string&, int) -> Feature* {
					return new DatumPlaneFeature(n); } },
				{ "PipeFeature", [](const std::string& n, const std::string&, int add) -> Feature* {
					return new PipeFeature(n, add); } },
				{ "PolarPatternFeature", [](const std::string& n, const std::string&, int) -> Feature* {
					return new PolarPatternFeature(n); } },
				{ "LinearPatternFeature", [](const std::string& n, const std::string&, int) -> Feature* {
					return new LinearPatternFeature(n); } },
				{ "MirrorFeature", [](const std::string& n, const std::string&, int) -> Feature* {
					return new MirrorFeature(n); } },
				{ "LoftFeature", [](const std::string& n, const std::string&, int add) -> Feature* {
					return new LoftFeature(n, add); } },
				{ "HelixFeature", [](const std::string& n, const std::string&, int add) -> Feature* {
					return new HelixFeature(n, add); } },
				// A shape on its own: an imported one, or a primitive. It is a Feature3D so
				// FeatureTypeOf() answers "Feature3D" for it, and it takes the tag it was given.
				{ "Feature3D", [](const std::string& n, const std::string& tag, int) -> Feature* {
					return new Feature3D(n, tag); } },
			};

			Entry const* FindCreateEntry(std::string const& p_type)
			{
				for (Entry const& entry : kEntries) {
					if (p_type == entry.name) {
						return &entry;
					}
				}
				return nullptr;
			}
		}

		Feature* ConstructFeature(
			const std::string& p_type,
			const std::string& p_name,
			const std::string& p_tag,
			int p_addSubType)
		{
			Entry const* entry = FindCreateEntry(p_type);
			return entry != nullptr ? entry->create(p_name, p_tag, p_addSubType) : nullptr;
		}

		FeatureRef Create(
			const std::string& p_type,
			const std::string& p_name,
			const std::string& p_tag,
			int p_addSubType)
		{
			FeatureEntity::SceneLock lock;
			GeometryService& geometry = GeometryService::Get();
			const Geometry::GeometryResult result = geometry.TakeResult(
				geometry.CreateFeature(p_type, p_name, p_tag, p_addSubType));
			if (!result.ok || !result.feature) {
				return FeatureRef{};
			}
			if (result.parameterSnapshot)
			{
				FeatureSnapshotStore::Get().Seed(*result.parameterSnapshot);
			}
			// The model object is owned by the backend store; the editor only keeps the
			// handle, attaches it to the active body and creates its entity.
			FeatureBody* const body = FeatureBody::Active();
			if (body != nullptr) {
				body->addFeatureHandle(result.feature);
			}
			else {
				CORE_WARN(
					"[Feature] {0} was made without a body, so it belongs to no chain", p_name);
			}
			// The feature object is pure model data; the external bridge creates the entity
			// that owns it (name/tag row, parent under the body node, presentation, tree row).
			FeatureEntity::Create(result.feature, p_name, p_tag, body);
			return FeatureRef(result.feature);
		}

		std::vector<const char*> AllTypes()
		{
			std::vector<const char*> types;
			types.reserve(std::size(kEntries));
			for (Entry const& entry : kEntries) {
				types.push_back(entry.name);
			}
			return types;
		}

		bool IsKnown(const std::string& p_type)
		{
			return FindCreateEntry(p_type) != nullptr;
		}

		std::string FeatureType(FeatureRef p_feature)
		{
			return GeometryService::Get().FeatureType(p_feature.GetGeometryHandle());
		}

		std::vector<std::string> SubValues(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			return geometry.TakeResult(
				geometry.GetFeatureSubValues(p_feature.GetGeometryHandle())).strings;
		}

		void SetSubValues(FeatureRef p_feature, const std::vector<std::string>& p_values)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureSubValues(
				p_feature.GetGeometryHandle(), p_values));
		}

		std::vector<std::vector<std::string>> ReferenceNames(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			return geometry.TakeResult(
				geometry.GetFeatureReferenceNames(p_feature.GetGeometryHandle())).stringLists;
		}

		void SetReferenceNames(
			FeatureRef p_feature,
			const std::vector<std::vector<std::string>>& p_names)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureReferenceNames(
				p_feature.GetGeometryHandle(), p_names));
		}

		FeatureRef BaseFeature(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			return FeatureRef(geometry.TakeResult(geometry.GetFeatureLink(
				p_feature.GetGeometryHandle(),
				static_cast<uint32_t>(
					FeatureParameters::FeaturePropertyId::BaseFeature))).feature);
		}

		void SetBaseFeature(FeatureRef p_feature, FeatureRef p_base)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureLink(
				p_feature.GetGeometryHandle(),
				static_cast<uint32_t>(
					FeatureParameters::FeaturePropertyId::BaseFeature),
				p_base.GetGeometryHandle()));
		}

		bool IsType(FeatureRef p_feature, const char* p_type)
		{
			if (p_type == nullptr)
			{
				return false;
			}
			return GeometryService::Get().FeatureType(p_feature.GetGeometryHandle())
				== p_type;
		}

		bool IsToolSubtractive(FeatureRef p_feature)
		{
			// The predicate is virtual on the concrete class, so it is answered on the geometry
			// backend by the read-only ToolSubtractive property.
			GeometryService& geometry = GeometryService::Get();
			const double value = geometry.TakeResult(geometry.GetFeatureBool(
				p_feature.GetGeometryHandle(),
				static_cast<uint32_t>(
					FeatureParameters::FeaturePropertyId::ToolSubtractive))).value;
			return value != 0.0;
		}

		bool Execute(FeatureRef p_feature)
		{
			FeatureEntity::SceneLock lock;
			// Modelling reads the pose of the features it is built on, and those poses are a
			// cache of the entities' transform rows: refresh them before building.
			FeatureEntity::SyncAllPoses();
			// The operation each type is lives in its own virtual execute(); the geometry backend
			// runs it on the single shape thread, addressed by the feature's geometry handle.
			return GeometryService::Get().TakeOk(
				GeometryService::Get().ExecuteFeature(p_feature.GetGeometryHandle()));
		}

		namespace
		{
			Geometry::FeatureCommitTarget CommitTargetFor(FeatureRef p_feature)
			{
				const FeatureEntity::CommitToken token
					= FeatureEntity::PrepareCommit(p_feature);
				Geometry::FeatureCommitTarget target;
				target.feature = p_feature.GetGeometryHandle();
				target.entityTag = token.entityTag;
				target.generation = token.generation;
				return target;
			}

			std::vector<Geometry::FeatureCommitTarget> CollectDependentTargets(
				FeatureRef p_feature)
			{
				std::vector<Geometry::FeatureCommitTarget> targets;
				// The body holds the handle chain and the backend answers which of its
				// features depend on the origin (QueryDependentFeatures); the editor never
				// walks the model's link graph.
				const Geometry::FeatureHandle handle = p_feature.GetGeometryHandle();
				FeatureBody* const body = FeatureBody::Containing(handle);
				if (body == nullptr)
				{
					return targets;
				}
				const std::vector<Geometry::FeatureHandle> dependents
					= body->getDependentsToRebuild(handle);
				targets.reserve(dependents.size());
				for (Geometry::FeatureHandle dependent : dependents)
				{
					if (dependent)
					{
						targets.push_back(CommitTargetFor(FeatureRef(dependent)));
					}
				}
				return targets;
			}

			/** One-way trigger for the feature system: the editor records the recompute
			 * command and returns. The backend executes the root, finds its transitive
			 * dependents among the body's feature handles and rebuilds them together; the
			 * committed shapes reach the scene through the commit handler. */
			void StartAsyncCommit(FeatureRef p_feature, bool p_execute)
			{
				GeometryService& geometry = GeometryService::Get();
				if (!geometry.IsRunning() || geometry.IsGeometryThread())
				{
					geometry.ReleaseResult(
						p_execute ? ExecuteAndMakeDoneCommand(p_feature)
							: MakeDoneCommand(p_feature));
					return;
				}
				FeatureEntity::SceneLock lock;
				FeatureEntity::SyncAllPoses();
				const Geometry::FeatureHandle handle
					= p_feature.GetGeometryHandle();
				FeatureBody* const body = FeatureBody::Containing(handle);
				std::vector<Geometry::FeatureHandle> candidates;
				if (body != nullptr)
				{
					candidates = body->getFeatureHandles();
				}
				const uint64_t generation = FeatureEntity::ReserveGeneration();
				geometry.RecomputeFeature(
					handle, generation, p_execute, candidates);
			}
		}

		GeometryResultHandle ExecuteCommand(FeatureRef p_feature)
		{
			FeatureEntity::SceneLock lock;
			FeatureEntity::SyncAllPoses();
			return GeometryService::Get().ExecuteFeature(p_feature.GetGeometryHandle());
		}

		GeometryResultHandle RefineCommand(FeatureRef p_feature)
		{
			FeatureEntity::SceneLock lock;
			return GeometryService::Get().RefineFeature(p_feature.GetGeometryHandle());
		}

		GeometryResultHandle CommitCommand(FeatureRef p_feature)
		{
			FeatureEntity::SceneLock lock;
			const FeatureEntity::CommitToken token
				= FeatureEntity::PrepareCommit(p_feature);
			return GeometryService::Get().CommitFeature(
				p_feature.GetGeometryHandle(), token.entityTag, token.generation);
		}

		GeometryResultHandle ExecuteRefineCommitCommand(FeatureRef p_feature)
		{
			FeatureEntity::SceneLock lock;
			FeatureEntity::SyncAllPoses();
			const FeatureEntity::CommitToken token
				= FeatureEntity::PrepareCommit(p_feature);
			return GeometryService::Get().ExecuteRefineCommitFeature(
				p_feature.GetGeometryHandle(), token.entityTag, token.generation);
		}

		GeometryResultHandle MakeDoneCommand(FeatureRef p_feature)
		{
			FeatureEntity::SceneLock lock;
			FeatureEntity::SyncAllPoses();
			const FeatureEntity::CommitToken token
				= FeatureEntity::PrepareCommit(p_feature);
			GeometryService& geometry = GeometryService::Get();
			const GeometryResultHandle parent = geometry.MakeDoneFeature(
				p_feature.GetGeometryHandle(), token.entityTag, token.generation);
			std::vector<Geometry::FeatureCommitTarget> targets
				= CollectDependentTargets(p_feature);
			if (targets.empty())
			{
				return parent;
			}
			const GeometryResultHandle dependents
				= geometry.RebuildDependents(std::move(targets), parent);
			geometry.ReleaseResult(parent);
			return dependents;
		}

		GeometryResultHandle ExecuteAndMakeDoneCommand(FeatureRef p_feature)
		{
			FeatureEntity::SceneLock lock;
			FeatureEntity::SyncAllPoses();
			const FeatureEntity::CommitToken token
				= FeatureEntity::PrepareCommit(p_feature);
			GeometryService& geometry = GeometryService::Get();
			const GeometryResultHandle parent = geometry.ExecuteRefineCommitFeature(
				p_feature.GetGeometryHandle(), token.entityTag, token.generation);
			std::vector<Geometry::FeatureCommitTarget> targets
				= CollectDependentTargets(p_feature);
			if (targets.empty())
			{
				return parent;
			}
			const GeometryResultHandle dependents
				= geometry.RebuildDependents(std::move(targets), parent);
			geometry.ReleaseResult(parent);
			return dependents;
		}

		GeometryResultHandle RebuildDependentsCommand(FeatureRef p_feature)
		{
			FeatureEntity::SceneLock lock;
			FeatureEntity::SyncAllPoses();
			std::vector<Geometry::FeatureCommitTarget> targets
				= CollectDependentTargets(p_feature);
			return GeometryService::Get().RebuildDependents(std::move(targets));
		}

		void MakeDoneAsync(FeatureRef p_feature)
		{
			StartAsyncCommit(p_feature, false);
		}

		void ExecuteAndMakeDoneAsync(FeatureRef p_feature)
		{
			StartAsyncCommit(p_feature, true);
		}

		bool ExecuteRefineCommit(FeatureRef p_feature)
		{
			GeometryResultHandle const result = ExecuteRefineCommitCommand(p_feature);
			return GeometryService::Get().TakeOk(result);
		}

		bool MakeDone(FeatureRef p_feature)
		{
			GeometryResultHandle const result = MakeDoneCommand(p_feature);
			return GeometryService::Get().TakeOk(result);
		}

		bool Refine(FeatureRef p_feature)
		{
			GeometryResultHandle const result = RefineCommand(p_feature);
			return GeometryService::Get().TakeOk(result);
		}

		void ExecuteAsync(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(ExecuteCommand(p_feature));
		}

		void RefineAsync(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(RefineCommand(p_feature));
		}

		bool ExecuteAndMakeDone(FeatureRef p_feature)
		{
			GeometryResultHandle const result = ExecuteAndMakeDoneCommand(p_feature);
			return GeometryService::Get().TakeOk(result);
		}

		bool RebuildDependents(FeatureRef p_feature)
		{
			GeometryResultHandle const result = RebuildDependentsCommand(p_feature);
			return GeometryService::Get().TakeOk(result);
		}

		// ------------------------------------------------------------ datum plane

		DatumPlaneMapMode DatumPlaneMapModeOf(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const double value = geometry.TakeResult(geometry.GetFeatureInt(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::DatumPlaneMapMode))).value;
			return static_cast<DatumPlaneMapMode>(static_cast<int>(value));
		}

		void SetDatumPlaneMapMode(FeatureRef p_feature, DatumPlaneMapMode p_map_mode)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureInt(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::DatumPlaneMapMode), static_cast<int>(p_map_mode)));
		}

		Maths::FVector3 DatumPlaneOffset(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			return geometry.TakeResult(geometry.GetFeatureVector(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::DatumPlaneOffset))).point;
		}

		void SetDatumPlaneOffset(FeatureRef p_feature, const Maths::FVector3& p_offset)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureVector(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::DatumPlaneOffset), p_offset));
		}

		float DatumPlaneRotation(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const double value = geometry.TakeResult(geometry.GetFeatureFloat(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::DatumPlaneRotation))).value;
			return static_cast<float>(value);
		}

		void SetDatumPlaneRotation(FeatureRef p_feature, float p_rotation)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureFloat(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::DatumPlaneRotation), static_cast<double>(p_rotation)));
		}

		bool DatumPlaneAutomaticSize(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const double value = geometry.TakeResult(geometry.GetFeatureBool(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::DatumPlaneAutomaticSize))).value;
			return value != 0.0;
		}

		void SetDatumPlaneAutomaticSize(FeatureRef p_feature, bool p_automatic_size)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureBool(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::DatumPlaneAutomaticSize), p_automatic_size));
		}

		float DatumPlaneLength(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const double value = geometry.TakeResult(geometry.GetFeatureFloat(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::DatumPlaneLength))).value;
			return static_cast<float>(value);
		}

		void SetDatumPlaneLength(FeatureRef p_feature, float p_length)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureFloat(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::DatumPlaneLength), static_cast<double>(p_length)));
		}

		float DatumPlaneWidth(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const double value = geometry.TakeResult(geometry.GetFeatureFloat(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::DatumPlaneWidth))).value;
			return static_cast<float>(value);
		}

		void SetDatumPlaneWidth(FeatureRef p_feature, float p_width)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureFloat(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::DatumPlaneWidth), static_cast<double>(p_width)));
		}

		Maths::FVector3 DatumPlaneOrigin(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			return geometry.TakeResult(geometry.GetFeatureVector(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::DatumPlaneOrigin))).point;
		}

		void SetDatumPlaneOrigin(FeatureRef p_feature, const Maths::FVector3& p_origin)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureVector(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::DatumPlaneOrigin), p_origin));
		}

		Maths::FVector3 DatumPlaneNormal(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			return geometry.TakeResult(geometry.GetFeatureVector(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::DatumPlaneNormal))).point;
		}

		void SetDatumPlaneNormal(FeatureRef p_feature, const Maths::FVector3& p_normal)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureVector(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::DatumPlaneNormal), p_normal));
		}

		Maths::FVector3 DatumPlaneXAxis(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			return geometry.TakeResult(geometry.GetFeatureVector(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::DatumPlaneXAxis))).point;
		}

		void SetDatumPlaneXAxis(FeatureRef p_feature, const Maths::FVector3& p_x_axis)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureVector(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::DatumPlaneXAxis), p_x_axis));
		}

		// ---------------------------------------------------------------- fillet

		float FilletRadius(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const double value = geometry.TakeResult(geometry.GetFeatureFloat(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::FilletRadius))).value;
			return static_cast<float>(value);
		}

		void SetFilletRadius(FeatureRef p_feature, float p_radius)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureFloat(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::FilletRadius), static_cast<double>(p_radius)));
		}

		float FilletLen(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const double value = geometry.TakeResult(geometry.GetFeatureFloat(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::FilletLen))).value;
			return static_cast<float>(value);
		}

		void SetFilletLen(FeatureRef p_feature, float p_len)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureFloat(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::FilletLen), static_cast<double>(p_len)));
		}

		bool FilletUseAllEdges(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const double value = geometry.TakeResult(geometry.GetFeatureBool(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::FilletUseAllEdges))).value;
			return value != 0.0;
		}

		void SetFilletUseAllEdges(FeatureRef p_feature, bool p_use_all_edges)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureBool(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::FilletUseAllEdges), p_use_all_edges));
		}

		bool FilletToolSubtractive(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const double value = geometry.TakeResult(geometry.GetFeatureBool(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::FilletToolSubtractive))).value;
			return value != 0.0;
		}

		void SetFilletToolSubtractive(FeatureRef p_feature, bool p_tool_subtractive)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureBool(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::FilletToolSubtractive), p_tool_subtractive));
		}

		Maths::FVector3 FilletOrigin1(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			return geometry.TakeResult(geometry.GetFeatureVector(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::FilletOrigin1))).point;
		}

		void SetFilletOrigin1(FeatureRef p_feature, const Maths::FVector3& p_origin)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureVector(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::FilletOrigin1), p_origin));
		}

		Maths::FVector3 FilletDir1(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			return geometry.TakeResult(geometry.GetFeatureVector(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::FilletDir1))).point;
		}

		void SetFilletDir1(FeatureRef p_feature, const Maths::FVector3& p_dir)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureVector(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::FilletDir1), p_dir));
		}

		Maths::FVector3 FilletOrigin2(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			return geometry.TakeResult(geometry.GetFeatureVector(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::FilletOrigin2))).point;
		}

		void SetFilletOrigin2(FeatureRef p_feature, const Maths::FVector3& p_origin)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureVector(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::FilletOrigin2), p_origin));
		}

		Maths::FVector3 FilletDir2(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			return geometry.TakeResult(geometry.GetFeatureVector(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::FilletDir2))).point;
		}

		void SetFilletDir2(FeatureRef p_feature, const Maths::FVector3& p_dir)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureVector(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::FilletDir2), p_dir));
		}

		// --------------------------------------------------------------- chamfer

		int ChamferType(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const double value = geometry.TakeResult(geometry.GetFeatureInt(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::ChamferType))).value;
			return static_cast<int>(value);
		}

		void SetChamferType(FeatureRef p_feature, int p_chamfer_type)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureInt(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::ChamferType), p_chamfer_type));
		}

		float ChamferSize(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const double value = geometry.TakeResult(geometry.GetFeatureFloat(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::ChamferSize))).value;
			return static_cast<float>(value);
		}

		void SetChamferSize(FeatureRef p_feature, float p_size)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureFloat(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::ChamferSize), static_cast<double>(p_size)));
		}

		float ChamferSize2(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const double value = geometry.TakeResult(geometry.GetFeatureFloat(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::ChamferSize2))).value;
			return static_cast<float>(value);
		}

		void SetChamferSize2(FeatureRef p_feature, float p_size2)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureFloat(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::ChamferSize2), static_cast<double>(p_size2)));
		}

		float ChamferAngle(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const double value = geometry.TakeResult(geometry.GetFeatureFloat(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::ChamferAngle))).value;
			return static_cast<float>(value);
		}

		void SetChamferAngle(FeatureRef p_feature, float p_angle)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureFloat(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::ChamferAngle), static_cast<double>(p_angle)));
		}

		float ChamferLen(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const double value = geometry.TakeResult(geometry.GetFeatureFloat(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::ChamferLen))).value;
			return static_cast<float>(value);
		}

		void SetChamferLen(FeatureRef p_feature, float p_len)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureFloat(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::ChamferLen), static_cast<double>(p_len)));
		}

		bool ChamferFlipDirection(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const double value = geometry.TakeResult(geometry.GetFeatureBool(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::ChamferFlipDirection))).value;
			return value != 0.0;
		}

		void SetChamferFlipDirection(FeatureRef p_feature, bool p_flip_direction)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureBool(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::ChamferFlipDirection), p_flip_direction));
		}

		bool ChamferUseAllEdges(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const double value = geometry.TakeResult(geometry.GetFeatureBool(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::ChamferUseAllEdges))).value;
			return value != 0.0;
		}

		void SetChamferUseAllEdges(FeatureRef p_feature, bool p_use_all_edges)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureBool(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::ChamferUseAllEdges), p_use_all_edges));
		}

		bool ChamferToolSubtractive(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const double value = geometry.TakeResult(geometry.GetFeatureBool(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::ChamferToolSubtractive))).value;
			return value != 0.0;
		}

		void SetChamferToolSubtractive(FeatureRef p_feature, bool p_tool_subtractive)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureBool(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::ChamferToolSubtractive), p_tool_subtractive));
		}

		Maths::FVector3 ChamferOrigin1(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			return geometry.TakeResult(geometry.GetFeatureVector(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::ChamferOrigin1))).point;
		}

		void SetChamferOrigin1(FeatureRef p_feature, const Maths::FVector3& p_origin)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureVector(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::ChamferOrigin1), p_origin));
		}

		Maths::FVector3 ChamferDir1(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			return geometry.TakeResult(geometry.GetFeatureVector(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::ChamferDir1))).point;
		}

		void SetChamferDir1(FeatureRef p_feature, const Maths::FVector3& p_dir)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureVector(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::ChamferDir1), p_dir));
		}

		Maths::FVector3 ChamferOrigin2(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			return geometry.TakeResult(geometry.GetFeatureVector(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::ChamferOrigin2))).point;
		}

		void SetChamferOrigin2(FeatureRef p_feature, const Maths::FVector3& p_origin)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureVector(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::ChamferOrigin2), p_origin));
		}

		Maths::FVector3 ChamferDir2(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			return geometry.TakeResult(geometry.GetFeatureVector(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::ChamferDir2))).point;
		}

		void SetChamferDir2(FeatureRef p_feature, const Maths::FVector3& p_dir)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureVector(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::ChamferDir2), p_dir));
		}

		// -------------------------------------------------------------- geometry

		gp_Vec ExtrudeDirection(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const Geometry::GeometryResult result = geometry.TakeResult(
				geometry.GetFeatureVec(p_feature.GetGeometryHandle(),
					static_cast<uint32_t>(
						FeatureParameters::FeaturePropertyId::ExtrudeDirection)));
			return gp_Vec(result.direction.x, result.direction.y, result.direction.z);
		}

		void SetExtrudeDirection(FeatureRef p_feature, const gp_Vec& p_direction)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureVec(
				p_feature.GetGeometryHandle(),
				static_cast<uint32_t>(
					FeatureParameters::FeaturePropertyId::ExtrudeDirection),
				Maths::FVector3(
					static_cast<float>(p_direction.X()),
					static_cast<float>(p_direction.Y()),
					static_cast<float>(p_direction.Z()))));
		}

		gp_Ax1 RevolveAxis(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const Geometry::GeometryResult result = geometry.TakeResult(
				geometry.GetFeatureAxis(p_feature.GetGeometryHandle(),
					static_cast<uint32_t>(
						FeatureParameters::FeaturePropertyId::RevolveAxis)));
			return gp_Ax1(
				gp_Pnt(result.point.x, result.point.y, result.point.z),
				gp_Dir(result.direction.x, result.direction.y, result.direction.z));
		}

		void SetRevolveAxis(FeatureRef p_feature, const gp_Ax1& p_axis)
		{
			const gp_Pnt& location = p_axis.Location();
			const gp_Dir& direction = p_axis.Direction();
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureAxis(
				p_feature.GetGeometryHandle(),
				static_cast<uint32_t>(
					FeatureParameters::FeaturePropertyId::RevolveAxis),
				Maths::FVector3(
					static_cast<float>(location.X()),
					static_cast<float>(location.Y()),
					static_cast<float>(location.Z())),
				Maths::FVector3(
					static_cast<float>(direction.X()),
					static_cast<float>(direction.Y()),
					static_cast<float>(direction.Z()))));
		}

		gp_Ax1 PolarAxis(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const Geometry::GeometryResult result = geometry.TakeResult(
				geometry.GetFeatureAxis(p_feature.GetGeometryHandle(),
					static_cast<uint32_t>(
						FeatureParameters::FeaturePropertyId::PolarAxis)));
			return gp_Ax1(
				gp_Pnt(result.point.x, result.point.y, result.point.z),
				gp_Dir(result.direction.x, result.direction.y, result.direction.z));
		}

		void SetPolarAxis(FeatureRef p_feature, const gp_Ax1& p_axis)
		{
			const gp_Pnt& location = p_axis.Location();
			const gp_Dir& direction = p_axis.Direction();
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureAxis(
				p_feature.GetGeometryHandle(),
				static_cast<uint32_t>(
					FeatureParameters::FeaturePropertyId::PolarAxis),
				Maths::FVector3(
					static_cast<float>(location.X()),
					static_cast<float>(location.Y()),
					static_cast<float>(location.Z())),
				Maths::FVector3(
					static_cast<float>(direction.X()),
					static_cast<float>(direction.Y()),
					static_cast<float>(direction.Z()))));
		}

		gp_Ax2 MirrorPlane(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const Geometry::GeometryResult result = geometry.TakeResult(
				geometry.GetFeaturePlane(p_feature.GetGeometryHandle(),
					static_cast<uint32_t>(
						FeatureParameters::FeaturePropertyId::MirrorPlane)));
			return gp_Ax2(
				gp_Pnt(result.point.x, result.point.y, result.point.z),
				gp_Dir(result.direction.x, result.direction.y, result.direction.z));
		}

		void SetMirrorPlane(FeatureRef p_feature, const gp_Ax2& p_plane)
		{
			const gp_Pnt& location = p_plane.Location();
			const gp_Dir& direction = p_plane.Direction();
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeaturePlane(
				p_feature.GetGeometryHandle(),
				static_cast<uint32_t>(
					FeatureParameters::FeaturePropertyId::MirrorPlane),
				Maths::FVector3(
					static_cast<float>(location.X()),
					static_cast<float>(location.Y()),
					static_cast<float>(location.Z())),
				Maths::FVector3(
					static_cast<float>(direction.X()),
					static_cast<float>(direction.Y()),
					static_cast<float>(direction.Z()))));
		}

		// ------------------------------------------------------------ datum line

		Maths::FVector3 DatumLineOrigin(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			return geometry.TakeResult(geometry.GetFeatureVector(
				p_feature.GetGeometryHandle(),
				static_cast<uint32_t>(
					FeatureParameters::FeaturePropertyId::DatumLineOrigin))).point;
		}

		void SetDatumLineOrigin(FeatureRef p_feature, const Maths::FVector3& p_origin)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureVector(
				p_feature.GetGeometryHandle(),
				static_cast<uint32_t>(
					FeatureParameters::FeaturePropertyId::DatumLineOrigin),
				p_origin));
		}

		Maths::FVector3 DatumLineDirection(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			return geometry.TakeResult(geometry.GetFeatureVector(
				p_feature.GetGeometryHandle(),
				static_cast<uint32_t>(
					FeatureParameters::FeaturePropertyId::DatumLineDirection))).point;
		}

		void SetDatumLineDirection(
			FeatureRef p_feature, const Maths::FVector3& p_direction)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureVector(
				p_feature.GetGeometryHandle(),
				static_cast<uint32_t>(
					FeatureParameters::FeaturePropertyId::DatumLineDirection),
				p_direction));
		}

		float DatumLineLength(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			return static_cast<float>(geometry.TakeResult(geometry.GetFeatureFloat(
				p_feature.GetGeometryHandle(),
				static_cast<uint32_t>(
					FeatureParameters::FeaturePropertyId::DatumLineLength))).value);
		}

		void SetDatumLineLength(FeatureRef p_feature, float p_length)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureFloat(
				p_feature.GetGeometryHandle(),
				static_cast<uint32_t>(
					FeatureParameters::FeaturePropertyId::DatumLineLength),
				static_cast<double>(p_length)));
		}

		// ---------------------------------------------------------------- thickness

		float ThicknessValue(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			return static_cast<float>(geometry.TakeResult(geometry.GetFeatureFloat(
				p_feature.GetGeometryHandle(),
				static_cast<uint32_t>(
					FeatureParameters::FeaturePropertyId::ThicknessValue))).value);
		}

		void SetThicknessValue(FeatureRef p_feature, float p_value)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureFloat(
				p_feature.GetGeometryHandle(),
				static_cast<uint32_t>(
					FeatureParameters::FeaturePropertyId::ThicknessValue),
				static_cast<double>(p_value)));
		}

		float ThicknessScale(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			return static_cast<float>(geometry.TakeResult(geometry.GetFeatureFloat(
				p_feature.GetGeometryHandle(),
				static_cast<uint32_t>(
					FeatureParameters::FeaturePropertyId::ThicknessScale))).value);
		}

		void SetThicknessScale(FeatureRef p_feature, float p_scale)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureFloat(
				p_feature.GetGeometryHandle(),
				static_cast<uint32_t>(
					FeatureParameters::FeaturePropertyId::ThicknessScale),
				static_cast<double>(p_scale)));
		}

		int ThicknessMode(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			return static_cast<int>(geometry.TakeResult(geometry.GetFeatureInt(
				p_feature.GetGeometryHandle(),
				static_cast<uint32_t>(
					FeatureParameters::FeaturePropertyId::ThicknessMode))).value);
		}

		void SetThicknessMode(FeatureRef p_feature, int p_mode)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureInt(
				p_feature.GetGeometryHandle(),
				static_cast<uint32_t>(
					FeatureParameters::FeaturePropertyId::ThicknessMode),
				p_mode));
		}

		int ThicknessJoinType(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			return static_cast<int>(geometry.TakeResult(geometry.GetFeatureInt(
				p_feature.GetGeometryHandle(),
				static_cast<uint32_t>(
					FeatureParameters::FeaturePropertyId::ThicknessJoinType))).value);
		}

		void SetThicknessJoinType(FeatureRef p_feature, int p_join_type)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureInt(
				p_feature.GetGeometryHandle(),
				static_cast<uint32_t>(
					FeatureParameters::FeaturePropertyId::ThicknessJoinType),
				p_join_type));
		}

		bool ThicknessReverse(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			return geometry.TakeResult(geometry.GetFeatureBool(
				p_feature.GetGeometryHandle(),
				static_cast<uint32_t>(
					FeatureParameters::FeaturePropertyId::ThicknessReverse))).value
				!= 0.0;
		}

		void SetThicknessReverse(FeatureRef p_feature, bool p_reverse)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureBool(
				p_feature.GetGeometryHandle(),
				static_cast<uint32_t>(
					FeatureParameters::FeaturePropertyId::ThicknessReverse),
				p_reverse));
		}

		bool ThicknessIntersection(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			return geometry.TakeResult(geometry.GetFeatureBool(
				p_feature.GetGeometryHandle(),
				static_cast<uint32_t>(
					FeatureParameters::FeaturePropertyId::ThicknessIntersection))).value
				!= 0.0;
		}

		void SetThicknessIntersection(FeatureRef p_feature, bool p_intersection)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureBool(
				p_feature.GetGeometryHandle(),
				static_cast<uint32_t>(
					FeatureParameters::FeaturePropertyId::ThicknessIntersection),
				p_intersection));
		}

		Maths::FVector3 ThicknessDir(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			return geometry.TakeResult(geometry.GetFeatureVector(
				p_feature.GetGeometryHandle(),
				static_cast<uint32_t>(
					FeatureParameters::FeaturePropertyId::ThicknessDir))).point;
		}

		void SetThicknessDir(FeatureRef p_feature, const Maths::FVector3& p_dir)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureVector(
				p_feature.GetGeometryHandle(),
				static_cast<uint32_t>(
					FeatureParameters::FeaturePropertyId::ThicknessDir),
				p_dir));
		}

		Maths::FVector3 ThicknessMidPoint(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			return geometry.TakeResult(geometry.GetFeatureVector(
				p_feature.GetGeometryHandle(),
				static_cast<uint32_t>(
					FeatureParameters::FeaturePropertyId::ThicknessMidPoint))).point;
		}

		void SetThicknessMidPoint(
			FeatureRef p_feature, const Maths::FVector3& p_mid_point)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureVector(
				p_feature.GetGeometryHandle(),
				static_cast<uint32_t>(
					FeatureParameters::FeaturePropertyId::ThicknessMidPoint),
				p_mid_point));
		}

		// ------------------------------------------------------------------ loft

		int LoftAddSubType(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			return static_cast<int>(geometry.TakeResult(geometry.GetFeatureInt(
				p_feature.GetGeometryHandle(),
				static_cast<uint32_t>(
					FeatureParameters::FeaturePropertyId::LoftAddSubType))).value);
		}

		void SetLoftAddSubType(FeatureRef p_feature, int p_add_sub_type)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureInt(
				p_feature.GetGeometryHandle(),
				static_cast<uint32_t>(
					FeatureParameters::FeaturePropertyId::LoftAddSubType),
				p_add_sub_type));
		}

		bool LoftRuled(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			return geometry.TakeResult(geometry.GetFeatureBool(
				p_feature.GetGeometryHandle(),
				static_cast<uint32_t>(
					FeatureParameters::FeaturePropertyId::LoftRuled))).value
				!= 0.0;
		}

		void SetLoftRuled(FeatureRef p_feature, bool p_ruled)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureBool(
				p_feature.GetGeometryHandle(),
				static_cast<uint32_t>(
					FeatureParameters::FeaturePropertyId::LoftRuled),
				p_ruled));
		}

		bool LoftClosed(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			return geometry.TakeResult(geometry.GetFeatureBool(
				p_feature.GetGeometryHandle(),
				static_cast<uint32_t>(
					FeatureParameters::FeaturePropertyId::LoftClosed))).value
				!= 0.0;
		}

		void SetLoftClosed(FeatureRef p_feature, bool p_closed)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureBool(
				p_feature.GetGeometryHandle(),
				static_cast<uint32_t>(
					FeatureParameters::FeaturePropertyId::LoftClosed),
				p_closed));
		}

		// -------------------------------------------------------- polar pattern

		int PolarMode(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const double value = geometry.TakeResult(geometry.GetFeatureInt(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::PolarMode))).value;
			return static_cast<int>(value);
		}

		void SetPolarMode(FeatureRef p_feature, int p_mode)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureInt(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::PolarMode), p_mode));
		}

		int PolarAxisType(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const double value = geometry.TakeResult(geometry.GetFeatureInt(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::PolarAxisType))).value;
			return static_cast<int>(value);
		}

		void SetPolarAxisType(FeatureRef p_feature, int p_axis_type)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureInt(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::PolarAxisType), p_axis_type));
		}

		int PolarOccurrences(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const double value = geometry.TakeResult(geometry.GetFeatureInt(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::PolarOccurrences))).value;
			return static_cast<int>(value);
		}

		void SetPolarOccurrences(FeatureRef p_feature, int p_occurrences)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureInt(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::PolarOccurrences), p_occurrences));
		}

		float PolarAngle(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const double value = geometry.TakeResult(geometry.GetFeatureFloat(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::PolarAngle))).value;
			return static_cast<float>(value);
		}

		void SetPolarAngle(FeatureRef p_feature, float p_angle)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureFloat(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::PolarAngle), static_cast<double>(p_angle)));
		}

		bool PolarReverse(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const double value = geometry.TakeResult(geometry.GetFeatureBool(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::PolarReverse))).value;
			return value != 0.0;
		}

		void SetPolarReverse(FeatureRef p_feature, bool p_reverse)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureBool(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::PolarReverse), p_reverse));
		}

		// ------------------------------------------------------- linear pattern

		int LinearMode(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const double value = geometry.TakeResult(geometry.GetFeatureInt(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::LinearMode))).value;
			return static_cast<int>(value);
		}

		void SetLinearMode(FeatureRef p_feature, int p_mode)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureInt(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::LinearMode), p_mode));
		}

		int LinearDirectionType(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const double value = geometry.TakeResult(geometry.GetFeatureInt(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::LinearDirectionType))).value;
			return static_cast<int>(value);
		}

		void SetLinearDirectionType(FeatureRef p_feature, int p_direction_type)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureInt(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::LinearDirectionType), p_direction_type));
		}

		int LinearDimensionMode(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const double value = geometry.TakeResult(geometry.GetFeatureInt(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::LinearDimensionMode))).value;
			return static_cast<int>(value);
		}

		void SetLinearDimensionMode(FeatureRef p_feature, int p_dimension_mode)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureInt(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::LinearDimensionMode), p_dimension_mode));
		}

		int LinearOccurrences(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const double value = geometry.TakeResult(geometry.GetFeatureInt(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::LinearOccurrences))).value;
			return static_cast<int>(value);
		}

		void SetLinearOccurrences(FeatureRef p_feature, int p_occurrences)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureInt(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::LinearOccurrences), p_occurrences));
		}

		float LinearLength(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const double value = geometry.TakeResult(geometry.GetFeatureFloat(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::LinearLength))).value;
			return static_cast<float>(value);
		}

		void SetLinearLength(FeatureRef p_feature, float p_length)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureFloat(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::LinearLength), static_cast<double>(p_length)));
		}

		bool LinearReverse(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const double value = geometry.TakeResult(geometry.GetFeatureBool(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::LinearReverse))).value;
			return value != 0.0;
		}

		void SetLinearReverse(FeatureRef p_feature, bool p_reverse)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureBool(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::LinearReverse), p_reverse));
		}

		int LinearDirectionType2(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const double value = geometry.TakeResult(geometry.GetFeatureInt(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::LinearDirectionType2))).value;
			return static_cast<int>(value);
		}

		void SetLinearDirectionType2(FeatureRef p_feature, int p_direction_type2)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureInt(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::LinearDirectionType2), p_direction_type2));
		}

		int LinearDimensionMode2(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const double value = geometry.TakeResult(geometry.GetFeatureInt(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::LinearDimensionMode2))).value;
			return static_cast<int>(value);
		}

		void SetLinearDimensionMode2(FeatureRef p_feature, int p_dimension_mode2)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureInt(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::LinearDimensionMode2), p_dimension_mode2));
		}

		int LinearOccurrences2(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const double value = geometry.TakeResult(geometry.GetFeatureInt(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::LinearOccurrences2))).value;
			return static_cast<int>(value);
		}

		void SetLinearOccurrences2(FeatureRef p_feature, int p_occurrences2)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureInt(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::LinearOccurrences2), p_occurrences2));
		}

		float LinearLength2(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const double value = geometry.TakeResult(geometry.GetFeatureFloat(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::LinearLength2))).value;
			return static_cast<float>(value);
		}

		void SetLinearLength2(FeatureRef p_feature, float p_length2)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureFloat(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::LinearLength2), static_cast<double>(p_length2)));
		}

		bool LinearReverse2(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const double value = geometry.TakeResult(geometry.GetFeatureBool(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::LinearReverse2))).value;
			return value != 0.0;
		}

		void SetLinearReverse2(FeatureRef p_feature, bool p_reverse2)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureBool(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::LinearReverse2), p_reverse2));
		}

		void SetLinearDirection(
			FeatureRef p_feature, int p_direction, const gp_Dir& p_direction_value)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureVec(
				p_feature.GetGeometryHandle(),
				static_cast<uint32_t>(p_direction == 2
					? FeatureParameters::FeaturePropertyId::LinearDirection2
					: FeatureParameters::FeaturePropertyId::LinearDirection),
				Maths::FVector3(
					static_cast<float>(p_direction_value.X()),
					static_cast<float>(p_direction_value.Y()),
					static_cast<float>(p_direction_value.Z()))));
		}

		gp_Vec LinearDirection(FeatureRef p_feature, int p_direction)
		{
			GeometryService& geometry = GeometryService::Get();
			const Geometry::GeometryResult result = geometry.TakeResult(geometry.GetFeatureVec(
				p_feature.GetGeometryHandle(),
				static_cast<uint32_t>(p_direction == 2
					? FeatureParameters::FeaturePropertyId::LinearDirection2
					: FeatureParameters::FeaturePropertyId::LinearDirection)));
			return gp_Vec(result.direction.x, result.direction.y, result.direction.z);
		}

		// ------------------------------------------------------------------ pad

		float ExtrudeLengthForward(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const double value = geometry.TakeResult(geometry.GetFeatureFloat(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::ExtrudeLengthForward))).value;
			return static_cast<float>(value);
		}

		void SetExtrudeLengthForward(FeatureRef p_feature, float p_length)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureFloat(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::ExtrudeLengthForward), static_cast<double>(p_length)));
		}

		double ExtrudeAngleForward(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const double value = geometry.TakeResult(geometry.GetFeatureDouble(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::ExtrudeAngleForward))).value;
			return value;
		}

		void SetExtrudeAngleForward(FeatureRef p_feature, double p_angle)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureDouble(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::ExtrudeAngleForward), p_angle));
		}

		double ExtrudeLengthRev(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const double value = geometry.TakeResult(geometry.GetFeatureDouble(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::ExtrudeLengthRev))).value;
			return value;
		}

		void SetExtrudeLengthRev(FeatureRef p_feature, double p_length)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureDouble(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::ExtrudeLengthRev), p_length));
		}

		double ExtrudeAngleRev(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const double value = geometry.TakeResult(geometry.GetFeatureDouble(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::ExtrudeAngleRev))).value;
			return value;
		}

		void SetExtrudeAngleRev(FeatureRef p_feature, double p_angle)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureDouble(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::ExtrudeAngleRev), p_angle));
		}

		int ExtrudeDirType(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const double value = geometry.TakeResult(geometry.GetFeatureInt(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::ExtrudeDirType))).value;
			return static_cast<int>(value);
		}

		void SetExtrudeDirType(FeatureRef p_feature, int p_dir_type)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureInt(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::ExtrudeDirType), p_dir_type));
		}

		int ExtrudeTypeOf(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const double value = geometry.TakeResult(geometry.GetFeatureInt(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::ExtrudeType))).value;
			return static_cast<int>(value);
		}

		void SetExtrudeTypeOf(FeatureRef p_feature, int p_extrude_type)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureInt(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::ExtrudeType), p_extrude_type));
		}

		int ExtrudeAddSubType(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const double value = geometry.TakeResult(geometry.GetFeatureInt(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::ExtrudeAddSubType))).value;
			return static_cast<int>(value);
		}

		void SetExtrudeAddSubType(FeatureRef p_feature, int p_add_sub_type)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureInt(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::ExtrudeAddSubType), p_add_sub_type));
		}

		FeatureRef ExtrudeUpToFaceFeature(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			return FeatureRef(geometry.TakeResult(
				geometry.GetFeatureLink(p_feature.GetGeometryHandle(),
					static_cast<uint32_t>(
						FeatureParameters::FeaturePropertyId::ExtrudeUpToFaceFeature))).feature);
		}

		std::string ExtrudeUpToFaceReference(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			return geometry.TakeResult(geometry.GetFeatureText(
				p_feature.GetGeometryHandle(),
				static_cast<uint32_t>(
					FeatureParameters::FeaturePropertyId::ExtrudeUpToFaceReference))).text;
		}

		std::vector<std::string> ExtrudeUpToFaceNames(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			return geometry.TakeResult(geometry.GetFeatureStrings(
				p_feature.GetGeometryHandle(),
				static_cast<uint32_t>(
					FeatureParameters::FeaturePropertyId::ExtrudeUpToFaceNames))).strings;
		}

		void SetExtrudeUpToFaceTarget(
			FeatureRef p_feature,
			FeatureRef p_target,
			const std::string& p_reference,
			const std::vector<std::string>& p_names)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetExtrudeUpToFaceTarget(
				p_feature.GetGeometryHandle(),
				p_target.GetGeometryHandle(),
				p_reference,
				p_names));
		}

		void ApplyExtrudeUpToFace(
			FeatureRef p_feature,
			const Part::TopoShape& p_picked,
			FeatureRef p_target,
			const std::string& p_reference)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.ApplyExtrudeUpToFace(
				p_feature.GetGeometryHandle(),
				p_picked,
				p_target.GetGeometryHandle(),
				p_reference));
		}

		// ---------------------------------------------------------------- helix

		int HelixAddSubType(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const double value = geometry.TakeResult(geometry.GetFeatureInt(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::HelixAddSubType))).value;
			return static_cast<int>(value);
		}

		void SetHelixAddSubType(FeatureRef p_feature, int p_add_sub_type)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureInt(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::HelixAddSubType), p_add_sub_type));
		}

		HelixMode HelixModeOf(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const double value = geometry.TakeResult(geometry.GetFeatureInt(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::HelixMode))).value;
			return static_cast<HelixMode>(static_cast<int>(value));
		}

		void SetHelixMode(FeatureRef p_feature, HelixMode p_mode)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureInt(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::HelixMode), static_cast<int>(p_mode)));
		}

		HelixAxisMode HelixAxisModeOf(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const double value = geometry.TakeResult(geometry.GetFeatureInt(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::HelixAxisMode))).value;
			return static_cast<HelixAxisMode>(static_cast<int>(value));
		}

		void SetHelixAxisMode(FeatureRef p_feature, HelixAxisMode p_axis_mode)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureInt(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::HelixAxisMode), static_cast<int>(p_axis_mode)));
		}

		double HelixPitch(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const double value = geometry.TakeResult(geometry.GetFeatureDouble(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::HelixPitch))).value;
			return value;
		}

		void SetHelixPitch(FeatureRef p_feature, double p_pitch)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureDouble(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::HelixPitch), p_pitch));
		}

		double HelixHeight(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const double value = geometry.TakeResult(geometry.GetFeatureDouble(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::HelixHeight))).value;
			return value;
		}

		void SetHelixHeight(FeatureRef p_feature, double p_height)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureDouble(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::HelixHeight), p_height));
		}

		double HelixTurns(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const double value = geometry.TakeResult(geometry.GetFeatureDouble(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::HelixTurns))).value;
			return value;
		}

		void SetHelixTurns(FeatureRef p_feature, double p_turns)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureDouble(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::HelixTurns), p_turns));
		}

		double HelixAngle(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const double value = geometry.TakeResult(geometry.GetFeatureDouble(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::HelixAngle))).value;
			return value;
		}

		void SetHelixAngle(FeatureRef p_feature, double p_angle)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureDouble(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::HelixAngle), p_angle));
		}

		double HelixGrowth(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const double value = geometry.TakeResult(geometry.GetFeatureDouble(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::HelixGrowth))).value;
			return value;
		}

		void SetHelixGrowth(FeatureRef p_feature, double p_growth)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureDouble(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::HelixGrowth), p_growth));
		}

		bool HelixLeftHanded(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const double value = geometry.TakeResult(geometry.GetFeatureBool(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::HelixLeftHanded))).value;
			return value != 0.0;
		}

		void SetHelixLeftHanded(FeatureRef p_feature, bool p_left_handed)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureBool(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::HelixLeftHanded), p_left_handed));
		}

		bool HelixReversed(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const double value = geometry.TakeResult(geometry.GetFeatureBool(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::HelixReversed))).value;
			return value != 0.0;
		}

		void SetHelixReversed(FeatureRef p_feature, bool p_reversed)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureBool(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::HelixReversed), p_reversed));
		}

		Maths::FVector3 HelixAxisBase(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			return geometry.TakeResult(geometry.GetFeatureVector(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::HelixAxisBase))).point;
		}

		void SetHelixAxisBase(FeatureRef p_feature, const Maths::FVector3& p_axis_base)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureVector(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::HelixAxisBase), p_axis_base));
		}

		Maths::FVector3 HelixAxisDirection(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			return geometry.TakeResult(geometry.GetFeatureVector(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::HelixAxisDirection))).point;
		}

		void SetHelixAxisDirection(
			FeatureRef p_feature, const Maths::FVector3& p_axis_direction)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureVector(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::HelixAxisDirection), p_axis_direction));
		}

		FeatureRef HelixAxisFeature(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			return FeatureRef(geometry.TakeResult(
				geometry.GetFeatureLink(p_feature.GetGeometryHandle(),
					static_cast<uint32_t>(
						FeatureParameters::FeaturePropertyId::HelixAxisFeature))).feature);
		}

		void SetHelixAxisFeature(FeatureRef p_feature, FeatureRef p_axis)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureLink(
				p_feature.GetGeometryHandle(),
				static_cast<uint32_t>(
					FeatureParameters::FeaturePropertyId::HelixAxisFeature),
				p_axis.GetGeometryHandle()));
		}

		// ---------------------------------------------------------------- pipe

		int PipeAddSubType(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const double value = geometry.TakeResult(geometry.GetFeatureInt(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::PipeAddSubType))).value;
			return static_cast<int>(value);
		}

		void SetPipeAddSubType(FeatureRef p_feature, int p_add_sub_type)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureInt(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::PipeAddSubType), p_add_sub_type));
		}

		PipeMode PipeModeOf(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const double value = geometry.TakeResult(geometry.GetFeatureInt(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::PipeMode))).value;
			return static_cast<PipeMode>(static_cast<int>(value));
		}

		void SetPipeMode(FeatureRef p_feature, PipeMode p_mode)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureInt(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::PipeMode), static_cast<int>(p_mode)));
		}

		PipeTransition PipeTransitionOf(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const double value = geometry.TakeResult(geometry.GetFeatureInt(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::PipeTransition))).value;
			return static_cast<PipeTransition>(static_cast<int>(value));
		}

		void SetPipeTransition(FeatureRef p_feature, PipeTransition p_transition)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureInt(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::PipeTransition), static_cast<int>(p_transition)));
		}

		Maths::FVector3 PipeBinormal(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			return geometry.TakeResult(geometry.GetFeatureVector(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::PipeBinormal))).point;
		}

		void SetPipeBinormal(FeatureRef p_feature, const Maths::FVector3& p_binormal)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureVector(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::PipeBinormal), p_binormal));
		}

		FeatureRef PipeSpine(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			return FeatureRef(geometry.TakeResult(
				geometry.GetFeatureLink(p_feature.GetGeometryHandle(),
					static_cast<uint32_t>(
						FeatureParameters::FeaturePropertyId::PipeSpine))).feature);
		}

		void SetPipeSpine(FeatureRef p_feature, FeatureRef p_spine)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureLink(
				p_feature.GetGeometryHandle(),
				static_cast<uint32_t>(
					FeatureParameters::FeaturePropertyId::PipeSpine),
				p_spine.GetGeometryHandle()));
		}

		// -------------------------------------------------------------- mirror

		int MirrorMode(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const double value = geometry.TakeResult(geometry.GetFeatureInt(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::MirrorMode))).value;
			return static_cast<int>(value);
		}

		void SetMirrorMode(FeatureRef p_feature, int p_mode)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureInt(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::MirrorMode), p_mode));
		}

		int MirrorPlaneType(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const double value = geometry.TakeResult(geometry.GetFeatureInt(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::MirrorPlaneType))).value;
			return static_cast<int>(value);
		}

		void SetMirrorPlaneType(FeatureRef p_feature, int p_plane_type)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureInt(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::MirrorPlaneType), p_plane_type));
		}

		bool MirrorApplyPlaneFromFace(FeatureRef p_feature, const Part::TopoShape& p_face)
		{
			GeometryService& geometry = GeometryService::Get();
			return geometry.TakeOk(geometry.MirrorApplyPlaneFromFace(
				p_feature.GetGeometryHandle(), p_face));
		}

		// -------------------------------------------------------------- profile

		Part::TopoShape ProfileFace(FeatureRef p_feature)
		{
			FeatureEntity::SyncAllPoses();
			// Profile-based features are FeatureBaseProfile: the sketch-or-sub-shape lookup
			// lives in its getProfileFace(), which the geometry backend evaluates because it
			// may build the face from the sketch and the feature's pose.
			GeometryService& geometry = GeometryService::Get();
			return geometry.TakeShape(
				geometry.QueryProfileFace(p_feature.GetGeometryHandle()));
		}

		Part::TopoShape BaseSolidShape(FeatureRef p_feature)
		{
			FeatureEntity::SyncAllPoses();
			// Walk down the base chain: the feature a pad/pocket/... is built on is normally the
			// body itself (a face of it was picked), and then the first step answers. When the
			// base is the profile sketch - a feature made from a sketch, which is how a sketch
			// drawn on a face is used - its shape is a face, and the body is what that sketch
			// sits on. Nothing below holds a solid for a first pad on a sketch on a datum plane,
			// and that is the empty answer (the pad is then its own shape). The query runs on the
			// geometry backend through the feature's handle.
			return GeometryService::Get().TakeShape(
				GeometryService::Get().QueryBaseSolidShape(
					p_feature.GetGeometryHandle()));
		}

		Part::TopoShape BaseWorldShape(FeatureRef p_feature)
		{
			const FeatureRef base = BaseFeature(p_feature);
			if (!base) {
				return Part::TopoShape();
			}
			GeometryService& geometry = GeometryService::Get();
			return geometry.TakeShape(
				geometry.QueryWorldTopoShape(base.GetGeometryHandle()));
		}

		Part::TopoShape BaseTopoFaceShape(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const std::vector<Part::TopoShape> shapes = geometry.TakeResult(
				geometry.QueryBaseSubShapes(p_feature.GetGeometryHandle())).shapes;
			return shapes.empty() ? Part::TopoShape() : shapes.front();
		}

		std::vector<Part::TopoShape> BaseTopoFaceShapes(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			return geometry.TakeResult(
				geometry.QueryBaseSubShapes(p_feature.GetGeometryHandle())).shapes;
		}

		Part::TopoShape BaseTopoEdgeShape(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const std::vector<Part::TopoShape> shapes = geometry.TakeResult(
				geometry.QueryBaseSubShapes(p_feature.GetGeometryHandle())).shapes;
			return shapes.empty() ? Part::TopoShape() : shapes.front();
		}

		std::vector<Part::TopoShape> BaseTopoEdgeShapes(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			return geometry.TakeResult(
				geometry.QueryBaseSubShapes(p_feature.GetGeometryHandle())).shapes;
		}

		FeatureRef FeatureOfEntity(::Ecs::Entity p_entity)
		{
			return FeatureEntity::FeatureOfEntity(p_entity);
		}

		// --------------------------------------------------- pose, shape and name

		namespace
		{
			/// The scene's transform rows for a feature's entity, or nullptr when it has no scene
			/// or no entity.
			Ecs::TransformManager const* TransformRowsOf(FeatureRef p_feature)
			{
				if (FeatureEntity::EntityOf(p_feature).isNull()) {
					return nullptr;
				}
				Ecs::Scene* scene = FeatureEntity::CurrentScene();
				if (scene == nullptr) {
					return nullptr;
				}
				return &scene->GetManagers().GetTransformManager();
			}

			bool TransformRowOf(
				FeatureRef p_feature,
				Ecs::TransformManager const*& p_manager,
				Ecs::TransformManager::Instance& p_instance)
			{
				const ::Ecs::Entity entity = FeatureEntity::EntityOf(p_feature);
				p_manager = TransformRowsOf(p_feature);
				if (entity.isNull() || p_manager == nullptr
					|| !p_manager->HasComponent(entity)) {
					return false;
				}
				p_instance = p_manager->GetInstance(entity);
				return true;
			}
		}

		Maths::FMatrix4 FeatureLocalMatrix(FeatureRef p_feature)
		{
			Ecs::TransformManager const* manager = nullptr;
			Ecs::TransformManager::Instance instance = 0;
			if (!TransformRowOf(p_feature, manager, instance)) {
				return Maths::FMatrix4();
			}
			return manager->GetLocalMatrix(instance);
		}

		Part::TopoShape FeatureShape(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			return geometry.TakeShape(
				geometry.GetFeatureShape(p_feature.GetGeometryHandle()));
		}

		void SetFeatureShape(FeatureRef p_feature, const Part::TopoShape& p_shape)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(
				geometry.SetFeatureShape(p_feature.GetGeometryHandle(), p_shape));
		}

		void SetSketchResult(
			FeatureRef p_feature,
			const Part::TopoShape& p_shape,
			const Part::TopoShape& p_profile_shape)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetSketchResult(
				p_feature.GetGeometryHandle(), p_shape, p_profile_shape));
		}

		Part::TopoShape ToolShape(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			return geometry.TakeShape(
				geometry.GetFeatureToolShape(p_feature.GetGeometryHandle()));
		}

		Part::TopoShape PreviewShape(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			return geometry.TakeShape(
				geometry.GetFeaturePreviewShape(p_feature.GetGeometryHandle()));
		}

		std::string FeatureName(FeatureRef p_feature)
		{
			std::string name;
			if (FeatureEntity::NameOf(p_feature, name))
			{
				// The editor-side row is what the tree and the panels show; it is kept in
				// step with the model by SetFeatureName/SetTag.
				return name;
			}
			GeometryService& geometry = GeometryService::Get();
			return geometry.TakeResult(geometry.GetFeatureText(
				p_feature.GetGeometryHandle(),
				static_cast<uint32_t>(
					FeatureParameters::FeaturePropertyId::Name))).text;
		}

		std::string FeatureTag(FeatureRef p_feature)
		{
			std::string tag;
			if (FeatureEntity::TagOf(p_feature, tag))
			{
				return tag;
			}
			GeometryService& geometry = GeometryService::Get();
			return geometry.TakeResult(geometry.GetFeatureText(
				p_feature.GetGeometryHandle(),
				static_cast<uint32_t>(
					FeatureParameters::FeaturePropertyId::Tag))).text;
		}

		void SetFeatureName(FeatureRef p_feature, const std::string& p_name)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureText(
				p_feature.GetGeometryHandle(),
				static_cast<uint32_t>(
					FeatureParameters::FeaturePropertyId::Name),
				p_name));
			FeatureEntity::SetEntityName(p_feature.GetGeometryHandle(), p_name);
		}

		void SetFeatureTag(FeatureRef p_feature, const std::string& p_tag)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureText(
				p_feature.GetGeometryHandle(),
				static_cast<uint32_t>(
					FeatureParameters::FeaturePropertyId::Tag),
				p_tag));
			FeatureEntity::SetEntityTag(p_feature.GetGeometryHandle(), p_tag);
		}

		std::string FeatureSourcePath(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			return geometry.TakeResult(geometry.GetFeatureText(
				p_feature.GetGeometryHandle(),
				static_cast<uint32_t>(
					FeatureParameters::FeaturePropertyId::FeatureSourcePath))).text;
		}

		void SetFeatureSourcePath(FeatureRef p_feature, const std::string& p_path)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureText(
				p_feature.GetGeometryHandle(),
				static_cast<uint32_t>(
					FeatureParameters::FeaturePropertyId::FeatureSourcePath),
				p_path));
		}

		Core::ECS::Components::CTopoShape* FeatureShapeHandle(FeatureRef p_feature)
		{
			const ::Ecs::Entity entity = FeatureEntity::EntityOf(p_feature);
			if (entity.isNull()) {
				return nullptr;
			}
			return TopoShapePresentation::Instance().Find(entity);
		}

		void RefreshShapeDisplay(FeatureRef p_feature)
		{
			FeatureEntity::RefreshPresentation(p_feature);
		}

		void FeatureLocalPose(
			FeatureRef p_feature,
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
			FeatureRef p_feature,
			const Maths::FVector3& p_position,
			const Maths::FQuaternion& p_rotation,
			const Maths::FVector3& p_scale)
		{
			const ::Ecs::Entity entity = FeatureEntity::EntityOf(p_feature);
			Ecs::Scene* scene = FeatureEntity::CurrentScene();
			if (entity.isNull() || scene == nullptr) {
				return;
			}
			Ecs::TransformManager& manager = scene->GetManagers().GetTransformManager();
			if (!manager.HasComponent(entity)) {
				return;
			}
			const Ecs::TransformManager::Instance instance =
				manager.GetInstance(entity);
			manager.SetLocalPosition(instance, p_position);
			manager.SetLocalRotation(instance, p_rotation);
			manager.SetLocalScale(instance, p_scale);
			// Keep the modelling cache in step with the entity row.
			FeatureEntity::SyncAllPoses();
		}

		Maths::FVector3 FeatureWorldPosition(FeatureRef p_feature)
		{
			Ecs::TransformManager const* manager = nullptr;
			Ecs::TransformManager::Instance instance = 0;
			if (!TransformRowOf(p_feature, manager, instance)) {
				return Maths::FVector3(0.0f, 0.0f, 0.0f);
			}
			return manager->GetWorldPosition(instance);
		}

		Maths::FVector3 FeatureWorldAxis(FeatureRef p_feature, int p_axis)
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

		// --------------------------------------------------------------- sketch

		FeatureRef AsSketch(FeatureRef p_feature)
		{
			return p_feature && IsType(p_feature, "SketcherFeature")
				? p_feature
				: FeatureRef{};
		}

		void SetProfile(FeatureRef p_feature, FeatureRef p_profile)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureLink(
				p_feature.GetGeometryHandle(),
				static_cast<uint32_t>(
					FeatureParameters::FeaturePropertyId::Profile),
				p_profile.GetGeometryHandle()));
		}

		// -------------------------------------------------------------- revolve

		float RevolveAngle(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const double value = geometry.TakeResult(geometry.GetFeatureFloat(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::RevolveAngle))).value;
			return static_cast<float>(value);
		}

		void SetRevolveAngle(FeatureRef p_feature, float p_angle)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureFloat(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::RevolveAngle), static_cast<double>(p_angle)));
		}

		int RevolveAddSubType(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const double value = geometry.TakeResult(geometry.GetFeatureInt(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::RevolveAddSubType))).value;
			return static_cast<int>(value);
		}

		void SetRevolveAddSubType(FeatureRef p_feature, int p_add_sub_type)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureInt(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::RevolveAddSubType), p_add_sub_type));
		}

		int RevolveAxisType(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const double value = geometry.TakeResult(geometry.GetFeatureInt(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::RevolveAxisType))).value;
			return static_cast<int>(value);
		}

		void SetRevolveAxisType(FeatureRef p_feature, int p_axis_type)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureInt(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::RevolveAxisType), p_axis_type));
		}

		bool RevolveReverse(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const double value = geometry.TakeResult(geometry.GetFeatureBool(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::RevolveReverse))).value;
			return value != 0.0;
		}

		void SetRevolveReverse(FeatureRef p_feature, bool p_reverse)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureBool(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::RevolveReverse), p_reverse));
		}

		Maths::FVector3 RevolveOrigin(FeatureRef p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			return geometry.TakeResult(geometry.GetFeatureVector(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::RevolveOrigin))).point;
		}

		void SetRevolveOrigin(FeatureRef p_feature, const Maths::FVector3& p_origin)
		{
			GeometryService& geometry = GeometryService::Get();
			geometry.ReleaseResult(geometry.SetFeatureVector(
				p_feature.GetGeometryHandle(), static_cast<uint32_t>(FeatureParameters::FeaturePropertyId::RevolveOrigin), p_origin));
		}
	}
}
