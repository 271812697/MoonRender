#include "feature/FeatureLinks.h"

#include "core/EcsContext.h"
#include "feature/Feature.h"
#include "feature/FeatureBody.h"
#include "feature/FeatureData.h"
#include "feature/FeatureLinkData.h"
#include "feature/FeatureOps.h"
#include "feature/FeatureOps.h"

#include <Core/SceneSystem/Scene.h>

#include <vector>

namespace MOON
{
	namespace
	{
		::Ecs::Entity EntityOf(const Feature* p_feature)
		{
			return p_feature != nullptr ? p_feature->GetEntity() : ::Ecs::Entity{};
		}

		/// The rows of the features a link list names, dropping the dead ones.
		std::vector<::Ecs::Entity> EntitiesOf(const std::vector<Feature*>& p_features)
		{
			std::vector<::Ecs::Entity> entities;
			entities.reserve(p_features.size());
			for (const Feature* feature : p_features) {
				if (feature != nullptr) {
					entities.push_back(EntityOf(feature));
				}
			}
			return entities;
		}

		/// The row of an entity, made on demand: a capability row exists for the features
		/// that have the capability, not for every feature in the document.
		template<typename T>
		T* RowOf(EcsManager<T>& p_manager, ::Ecs::Entity p_entity)
		{
			if (!p_manager.HasComponent(p_entity)) {
				p_manager.Create(p_entity);
			}
			return p_manager.Find(p_entity);
		}
	}

	void MirrorLinks(Feature& p_feature)
	{
		const ::Ecs::Entity entity = p_feature.GetEntity();
		EcsContext& context = GetEcsContext;

		// The two links every feature with a profile and every pipe has: they are fields of
		// FeatureData (they were added with it), and this is what fills them in. Read through
		// the row rather than a cast: since stage S5 most of these features are plain features
		// whose type is in their row, not FeatureBaseProfile subclasses.
		if (FeatureData* data = RowOf(context.GetFeatureManager(), entity)) {
			if (Feature* profile = GetProfile(p_feature)) {
				data->profile = profile->GetEntity();
			}
		}
		if (FeatureOps::IsType(p_feature, "PipeFeature")) {
			// The pipe has no class of its own any more: its path is the link in the row.
			if (FeatureData* data = RowOf(context.GetFeatureManager(), entity)) {
				Feature* spine = FeatureOps::PipeSpine(p_feature);
				data->spine = spine != nullptr ? spine->GetEntity() : ::Ecs::Entity{};
			}
		}

		// The capability rows: only the feature that has one gets one. The mirror has no
		// class of its own any more, so its list is recognised by the type in its row.
		if (FeatureOps::IsType(p_feature, "MirrorFeature")) {
			if (RepeatData* row = RowOf(context.GetRepeatManager(), entity)) {
				row->originals = EntitiesOf(GetOriginals(p_feature));
			}
		}
		else if (FeatureOps::IsType(p_feature, "PolarPatternFeature")) {
			if (RepeatData* row = RowOf(context.GetRepeatManager(), entity)) {
				row->originals = EntitiesOf(GetOriginals(p_feature));
			}
		}
		else if (FeatureOps::IsType(p_feature, "LinearPatternFeature")) {
			if (RepeatData* row = RowOf(context.GetRepeatManager(), entity)) {
				row->originals = EntitiesOf(GetOriginals(p_feature));
			}
		}
		else if (FeatureOps::IsType(p_feature, "HelixFeature")) {
			// The helix has no class of its own any more: the axis line is the link row.
			if (AxisLinkData* row = RowOf(context.GetAxisLinkManager(), entity)) {
				Feature* axis = FeatureOps::HelixAxisFeature(p_feature);
				row->axis = axis != nullptr ? axis->GetEntity() : ::Ecs::Entity{};
			}
		}
		else if (FeatureOps::IsType(p_feature, "ExtrudeFeature")) {
			// The pad has no class of its own any more: the reference is the row.
			if (UpToFaceData* row = RowOf(context.GetUpToFaceManager(), entity)) {
				Feature* target = FeatureOps::ExtrudeUpToFaceFeature(p_feature);
				row->feature
					= target != nullptr ? target->GetEntity() : ::Ecs::Entity{};
				row->reference = FeatureOps::ExtrudeUpToFaceReference(p_feature);
				row->names = FeatureOps::ExtrudeUpToFaceNames(p_feature);
			}
		}
	}

	Feature* ResolveLinkIn(Feature& p_owner, ::Ecs::Entity p_entity)
	{
		if (p_entity.isNull()) {
			return nullptr;
		}
		// The body whose chain the owner is part of, then the scene: a link names a feature, and
		// "which feature is this entity" is asked by entity (see FeatureOps::FeatureOfEntity).
		if (FeatureBody* body = p_owner.getBody()) {
			if (Feature* feature = body->FeatureOfEntity(p_entity)) {
				return feature;
			}
		}
		return FeatureOps::FeatureOfEntity(p_entity);
	}

	std::vector<Feature*> GetSections(Feature& p_loft)
	{
		std::vector<Feature*> sections;
		if (SectionsData* row
			= GetEcsContext.GetSectionsManager().Find(p_loft.GetEntity())) {
			sections.reserve(row->sections.size());
			for (const ::Ecs::Entity entity : row->sections) {
				if (Feature* section = ResolveLinkIn(p_loft, entity)) {
					sections.push_back(section);
				}
			}
		}
		return sections;
	}

	void SetSections(Feature& p_loft, const std::vector<Feature*>& p_sections)
	{
		if (SectionsData* row
			= RowOf(GetEcsContext.GetSectionsManager(), p_loft.GetEntity())) {
			row->sections = EntitiesOf(p_sections);
		}
	}

	std::vector<Feature*> GetOriginals(Feature& p_feature)
	{
		std::vector<Feature*> originals;
		if (RepeatData* row
			= GetEcsContext.GetRepeatManager().Find(p_feature.GetEntity())) {
			originals.reserve(row->originals.size());
			for (const ::Ecs::Entity entity : row->originals) {
				if (Feature* original = ResolveLinkIn(p_feature, entity)) {
					originals.push_back(original);
				}
			}
		}
		return originals;
	}

	void SetOriginals(Feature& p_feature, const std::vector<Feature*>& p_originals)
	{
		if (RepeatData* row
			= RowOf(GetEcsContext.GetRepeatManager(), p_feature.GetEntity())) {
			row->originals = EntitiesOf(p_originals);
		}
	}
	Feature* GetProfile(Feature& p_feature)
	{
		// The row is the only place the link lives now: every class that used to keep a member
		// of its own has been ported to a plain feature (stage S5 of docs/FeatureRebuild.md).
		FeatureData* data = GetEcsContext.GetFeatureManager().Find(p_feature.GetEntity());
		if (data == nullptr || data->profile.isNull()) {
			return nullptr;
		}
		return ResolveLinkIn(p_feature, data->profile);
	}

	void SetProfile(Feature& p_feature, Feature* p_profile)
	{
		if (FeatureData* data = RowOf(GetEcsContext.GetFeatureManager(), p_feature.GetEntity())) {
			data->profile = EntityOf(p_profile);
		}
	}
}
