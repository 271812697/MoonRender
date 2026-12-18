#pragma once
#include "core/geometry/GeometryHandles.h"

#include <Maths/FVector3.h>

#include <cstdint>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace MOON::FeatureParameters
{
	enum class FeatureSnapshotValueKind : uint8_t
	{
		Number,
		Vector,
		Vec,
		Axis,
		Plane,
		Link,
		Links,
		Text,
		Strings,
	};

	/** One parameter of a FeatureSnapshot, stored by the shape its accessor produces.
	 * Number covers the float/double/int/bool tables; Vector/Vec/Axis/Plane keep the value
	 * in v1 (and v2 where the accessor has two vectors); links are handles, not pointers. */
	struct FeatureSnapshotValue
	{
		FeatureSnapshotValueKind kind = FeatureSnapshotValueKind::Number;
		double number = 0.0;
		Maths::FVector3 v1;
		Maths::FVector3 v2;
		Geometry::FeatureHandle link;
		std::vector<Geometry::FeatureHandle> links;
		std::string text;
		std::vector<std::string> strings;
	};

	/** A complete copy of a Feature's parameter model, captured on the geometry thread.
	 * The editor reads it instead of sending a GetFeature* command through the FIFO; the
	 * backend fills it again after every parameter-changing command (and after an execute,
	 * which may write derived parameters) so the copy never goes stale. */
	struct FeatureSnapshot
	{
		Geometry::FeatureHandle feature;
		uint64_t revision = 0;
		std::unordered_map<uint32_t, FeatureSnapshotValue> values;
		/* Base Feature fields that are not property ids. */
		std::vector<std::string> subValues;
		std::vector<std::vector<std::string>> referenceNames;
		/** Model shape state; lets the editor answer "was this ever built / does it carry
		 * material of its own" without pulling the TopoShape onto the UI thread. */
		bool hasShape = false;
		bool hasToolShape = false;
	};
}

namespace MOON
{
	/** Editor-side cache of the backend-owned feature parameters.
	 *
	 * Seed() installs the snapshot returned by CreateFeature. NotePending() is called before
	 * a parameter-changing command is recorded; Apply() runs on the geometry thread from the
	 * snapshot handler and clears one pending mark per notification. A read is served from
	 * the cache only while no recorded command is still awaiting its notification - a
	 * read-after-write therefore keeps the old synchronous ordering, while the steady-state
	 * read (panel init, selection handling, property refresh) does not touch the FIFO at all.
	 * The store has its own mutex; it is never touched under SceneLock by the geometry thread. */
	class FeatureSnapshotStore final
	{
	public:
		static FeatureSnapshotStore& Get();

		/** Installs the initial snapshot of a newly created feature. */
		void Seed(FeatureParameters::FeatureSnapshot p_snapshot);
		/** Drops the snapshot of a destroyed feature. */
		void Erase(Geometry::FeatureHandle p_feature);
		/** One parameter-changing command was recorded for the feature and will publish one
		 * snapshot when the backend executes it. */
		void NotePending(Geometry::FeatureHandle p_feature);
		/** Backend notification: this snapshot answers one recorded command. */
		void Apply(FeatureParameters::FeatureSnapshot p_snapshot);
		/** Drops every entry (document close / shutdown). */
		void Clear();

		bool TryGetNumber(
			Geometry::FeatureHandle p_feature, uint32_t p_property, double& p_out) const;
		bool TryGetVector(
			Geometry::FeatureHandle p_feature, uint32_t p_property,
			Maths::FVector3& p_out) const;
		bool TryGetVec(
			Geometry::FeatureHandle p_feature, uint32_t p_property,
			Maths::FVector3& p_out) const;
		bool TryGetAxis(
			Geometry::FeatureHandle p_feature, uint32_t p_property,
			Maths::FVector3& p_origin, Maths::FVector3& p_direction) const;
		bool TryGetPlane(
			Geometry::FeatureHandle p_feature, uint32_t p_property,
			Maths::FVector3& p_origin, Maths::FVector3& p_normal) const;
		bool TryGetLink(
			Geometry::FeatureHandle p_feature, uint32_t p_property,
			Geometry::FeatureHandle& p_out) const;
		bool TryGetLinks(
			Geometry::FeatureHandle p_feature, uint32_t p_property,
			std::vector<Geometry::FeatureHandle>& p_out) const;
		bool TryGetText(
			Geometry::FeatureHandle p_feature, uint32_t p_property,
			std::string& p_out) const;
		bool TryGetStrings(
			Geometry::FeatureHandle p_feature, uint32_t p_property,
			std::vector<std::string>& p_out) const;
		bool TryGetSubValues(
			Geometry::FeatureHandle p_feature, std::vector<std::string>& p_out) const;
		bool TryGetReferenceNames(
			Geometry::FeatureHandle p_feature,
			std::vector<std::vector<std::string>>& p_out) const;
		bool TryGetShapePresence(
			Geometry::FeatureHandle p_feature, bool& p_hasShape,
			bool& p_hasToolShape) const;

	private:
		FeatureSnapshotStore() = default;
		FeatureSnapshotStore(const FeatureSnapshotStore&) = delete;
		FeatureSnapshotStore& operator=(const FeatureSnapshotStore&) = delete;

		bool ReadReady(
			Geometry::FeatureHandle p_feature, uint32_t p_property,
			FeatureParameters::FeatureSnapshotValue& p_out) const;

		struct Entry
		{
			FeatureParameters::FeatureSnapshot snapshot;
			uint64_t appliedRevision = 0;
			uint32_t pending = 0;
		};

		mutable std::mutex m_lock;
		std::unordered_map<uint64_t, Entry> m_entries;
	};
}
