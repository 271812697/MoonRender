#pragma once

// FeatureData: one feature of a body, as data.
//
// It is the record the feature system is being rebuilt around (see docs/FeatureRebuild.md):
// a feature is an entity with a row here, a TopoShapeData row (the shape it produced) and a
// Transform row (its pose) - not an Actor with a class hierarchy. This header is the record
// only; the operations (execute, refine, tool shape, resolving a sub-shape) are dispatched on
// `type` and will live in one place once the old Feature classes are gone.
//
// The links are entities, not pointers: an entity is an id with a generation, so a reference
// to a feature that has been deleted reads as "no longer alive" instead of pointing at freed
// memory.
//
// The fields here are the ones the old `Feature` carried (base feature, body, the sub-shape
// references and their mapped names, the preview shape) plus what the document already writes
// (the type and the source path). Nothing here is read yet: the old classes are still the
// source of truth until stage S3/S5 of the plan.

#include <Ecs/Entity.h>

#include <Maths/FVector3.h>

#include "TopoShape.h"

#include <map>
#include <string>
#include <variant>
#include <vector>

namespace MOON
{
	/** One parameter of a feature, as the document already stores them: <Parameters> is a
	 * key/value block, so the value is a variant rather than a member of a subclass. */
	using FeatureParam = std::variant<std::monostate, bool, int, double, std::string, Maths::FVector3>;

	struct FeatureData
	{
		/// The document's type name ("Extrude", "Fillet", ...) - the same string the file
		/// writes and the dispatch key the operations use. Empty for a plain shape.
		std::string type;

		// (No name/tag here: the editor-facing identity is the scene's Ecs::EntityInfoManager,
		// keyed by this entity - the row Actor::GetName/SetName already goes through, and what
		// FeatureOps::FeatureName/Tag read and SetFeatureName/Tag write. A copy in this row
		// would be a second truth that a rename leaves stale, for nothing - the same rule as
		// the visibility flag at the bottom of this struct.)

		/// The chain this feature is in, and the feature it is built on (null entity = the
		/// first one in its body).
		::Ecs::Entity body;
		::Ecs::Entity base;
		/// Links a profile/pipe feature keeps in other features (see writeFeature's
		/// "profile"/"spine" attributes in MoonDocument).
		::Ecs::Entity profile;
		::Ecs::Entity spine;
		/// Where an imported shape came from: a document cannot write a shape, it writes
		/// where it was read from (see Feature3D).
		std::string sourcePath;

		/// The sub-shapes this feature references, as the task panels write them
		/// ("Edge_3"), and the mapped names each of them resolved to.
		std::vector<std::string> subValues;
		std::vector<std::vector<std::string>> referenceNames;

		/// The feature's own parameters (the old subclass members).
		std::map<std::string, FeatureParam> parameters;

		/// What the feature shows while its task panel is open: a shape built by the panel,
		/// not the feature's result (see Feature::getPreviewShape). It used to live in a
		/// pimpl that held nothing else, which is why that pimpl is gone.
		Part::TopoShape previewShape;

		/// What the tree's eye switched off. Not stored here: the flag lives in the scene's
		/// EntityInfoManager, keyed by this feature's entity, and Actor::SetActive writes it
		/// there (see MoonRender/include/Ecs/EntityInfoManager.h). A copy in this row would be
		/// a second truth to keep in step for nothing.
		// (No field: read it with scene->GetManagers().GetEntityInfoManager().IsActive(entity).)

		// ---- typed access to `parameters` ----------------------------------------------
		// The keys are the ones the document already writes ("origin", "length", ...), so a
		// feature's values and its file are the same thing under two spellings - which is
		// the point of moving them here (stage S5 in docs/FeatureRebuild.md).

		double Number(std::string const& p_key, double p_default = 0.0) const
		{
			auto const it = parameters.find(p_key);
			if (it == parameters.end()) {
				return p_default;
			}
			if (auto const* value = std::get_if<double>(&it->second)) {
				return *value;
			}
			if (auto const* value = std::get_if<int>(&it->second)) {
				return static_cast<double>(*value);
			}
			return p_default;
		}

		void SetNumber(std::string const& p_key, double p_value) { parameters[p_key] = p_value; }

		int Integer(std::string const& p_key, int p_default = 0) const
		{
			auto const it = parameters.find(p_key);
			if (it == parameters.end()) {
				return p_default;
			}
			if (auto const* value = std::get_if<int>(&it->second)) {
				return *value;
			}
			if (auto const* value = std::get_if<double>(&it->second)) {
				return static_cast<int>(*value);
			}
			return p_default;
		}

		void SetInteger(std::string const& p_key, int p_value) { parameters[p_key] = p_value; }

		bool Flag(std::string const& p_key, bool p_default = false) const
		{
			auto const it = parameters.find(p_key);
			if (it == parameters.end()) {
				return p_default;
			}
			if (auto const* value = std::get_if<bool>(&it->second)) {
				return *value;
			}
			return p_default;
		}

		void SetFlag(std::string const& p_key, bool p_value) { parameters[p_key] = p_value; }

		Maths::FVector3 Vector(
			std::string const& p_key,
			Maths::FVector3 const& p_default = Maths::FVector3()) const
		{
			auto const it = parameters.find(p_key);
			if (it == parameters.end()) {
				return p_default;
			}
			if (auto const* value = std::get_if<Maths::FVector3>(&it->second)) {
				return *value;
			}
			return p_default;
		}

		void SetVector(std::string const& p_key, Maths::FVector3 const& p_value)
		{
			parameters[p_key] = p_value;
		}
	};
}
