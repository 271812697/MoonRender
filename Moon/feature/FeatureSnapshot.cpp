#include "feature/FeatureSnapshot.h"

namespace MOON
{
	FeatureSnapshotStore& FeatureSnapshotStore::Get()
	{
		static FeatureSnapshotStore store;
		return store;
	}

	void FeatureSnapshotStore::Seed(FeatureParameters::FeatureSnapshot p_snapshot)
	{
		if (!p_snapshot.feature)
		{
			return;
		}
		std::lock_guard lock(m_lock);
		Entry entry;
		entry.appliedRevision = p_snapshot.revision;
		entry.pending = 0;
		entry.snapshot = std::move(p_snapshot);
		m_entries[entry.snapshot.feature.value] = std::move(entry);
	}

	void FeatureSnapshotStore::Erase(Geometry::FeatureHandle p_feature)
	{
		if (!p_feature)
		{
			return;
		}
		std::lock_guard lock(m_lock);
		m_entries.erase(p_feature.value);
	}

	void FeatureSnapshotStore::NotePending(Geometry::FeatureHandle p_feature)
	{
		if (!p_feature)
		{
			return;
		}
		std::lock_guard lock(m_lock);
		const auto it = m_entries.find(p_feature.value);
		if (it != m_entries.end())
		{
			++it->second.pending;
		}
	}

	void FeatureSnapshotStore::Apply(FeatureParameters::FeatureSnapshot p_snapshot)
	{
		if (!p_snapshot.feature)
		{
			return;
		}
		std::lock_guard lock(m_lock);
		const auto it = m_entries.find(p_snapshot.feature.value);
		if (it == m_entries.end())
		{
			// The feature was destroyed (or never seeded): a stale notification is dropped.
			return;
		}
		Entry& entry = it->second;
		if (entry.pending > 0)
		{
			--entry.pending;
		}
		// Snapshots are produced on the single geometry thread in command order; the guard
		// only keeps an older notification from overwriting a newer one if delivery ever
		// becomes asynchronous.
		if (p_snapshot.revision > entry.appliedRevision)
		{
			entry.appliedRevision = p_snapshot.revision;
			entry.snapshot = std::move(p_snapshot);
		}
	}

	void FeatureSnapshotStore::Clear()
	{
		std::lock_guard lock(m_lock);
		m_entries.clear();
	}

	bool FeatureSnapshotStore::ReadReady(
		Geometry::FeatureHandle p_feature, uint32_t p_property,
		FeatureParameters::FeatureSnapshotValue& p_out) const
	{
		if (!p_feature)
		{
			return false;
		}
		const auto it = m_entries.find(p_feature.value);
		if (it == m_entries.end() || it->second.pending != 0)
		{
			return false;
		}
		const auto value = it->second.snapshot.values.find(p_property);
		if (value == it->second.snapshot.values.end())
		{
			return false;
		}
		p_out = value->second;
		return true;
	}

	bool FeatureSnapshotStore::TryGetNumber(
		Geometry::FeatureHandle p_feature, uint32_t p_property, double& p_out) const
	{
		std::lock_guard lock(m_lock);
		FeatureParameters::FeatureSnapshotValue value;
		if (!ReadReady(p_feature, p_property, value)
			|| value.kind != FeatureParameters::FeatureSnapshotValueKind::Number)
		{
			return false;
		}
		p_out = value.number;
		return true;
	}

	bool FeatureSnapshotStore::TryGetVector(
		Geometry::FeatureHandle p_feature, uint32_t p_property,
		Maths::FVector3& p_out) const
	{
		std::lock_guard lock(m_lock);
		FeatureParameters::FeatureSnapshotValue value;
		if (!ReadReady(p_feature, p_property, value)
			|| value.kind != FeatureParameters::FeatureSnapshotValueKind::Vector)
		{
			return false;
		}
		p_out = value.v1;
		return true;
	}

	bool FeatureSnapshotStore::TryGetVec(
		Geometry::FeatureHandle p_feature, uint32_t p_property,
		Maths::FVector3& p_out) const
	{
		std::lock_guard lock(m_lock);
		FeatureParameters::FeatureSnapshotValue value;
		if (!ReadReady(p_feature, p_property, value)
			|| value.kind != FeatureParameters::FeatureSnapshotValueKind::Vec)
		{
			return false;
		}
		p_out = value.v1;
		return true;
	}

	bool FeatureSnapshotStore::TryGetAxis(
		Geometry::FeatureHandle p_feature, uint32_t p_property,
		Maths::FVector3& p_origin, Maths::FVector3& p_direction) const
	{
		std::lock_guard lock(m_lock);
		FeatureParameters::FeatureSnapshotValue value;
		if (!ReadReady(p_feature, p_property, value)
			|| value.kind != FeatureParameters::FeatureSnapshotValueKind::Axis)
		{
			return false;
		}
		p_origin = value.v1;
		p_direction = value.v2;
		return true;
	}

	bool FeatureSnapshotStore::TryGetPlane(
		Geometry::FeatureHandle p_feature, uint32_t p_property,
		Maths::FVector3& p_origin, Maths::FVector3& p_normal) const
	{
		std::lock_guard lock(m_lock);
		FeatureParameters::FeatureSnapshotValue value;
		if (!ReadReady(p_feature, p_property, value)
			|| value.kind != FeatureParameters::FeatureSnapshotValueKind::Plane)
		{
			return false;
		}
		p_origin = value.v1;
		p_normal = value.v2;
		return true;
	}

	bool FeatureSnapshotStore::TryGetLink(
		Geometry::FeatureHandle p_feature, uint32_t p_property,
		Geometry::FeatureHandle& p_out) const
	{
		std::lock_guard lock(m_lock);
		FeatureParameters::FeatureSnapshotValue value;
		if (!ReadReady(p_feature, p_property, value)
			|| value.kind != FeatureParameters::FeatureSnapshotValueKind::Link)
		{
			return false;
		}
		p_out = value.link;
		return true;
	}

	bool FeatureSnapshotStore::TryGetLinks(
		Geometry::FeatureHandle p_feature, uint32_t p_property,
		std::vector<Geometry::FeatureHandle>& p_out) const
	{
		std::lock_guard lock(m_lock);
		FeatureParameters::FeatureSnapshotValue value;
		if (!ReadReady(p_feature, p_property, value)
			|| value.kind != FeatureParameters::FeatureSnapshotValueKind::Links)
		{
			return false;
		}
		p_out = value.links;
		return true;
	}

	bool FeatureSnapshotStore::TryGetText(
		Geometry::FeatureHandle p_feature, uint32_t p_property,
		std::string& p_out) const
	{
		std::lock_guard lock(m_lock);
		FeatureParameters::FeatureSnapshotValue value;
		if (!ReadReady(p_feature, p_property, value)
			|| value.kind != FeatureParameters::FeatureSnapshotValueKind::Text)
		{
			return false;
		}
		p_out = value.text;
		return true;
	}

	bool FeatureSnapshotStore::TryGetStrings(
		Geometry::FeatureHandle p_feature, uint32_t p_property,
		std::vector<std::string>& p_out) const
	{
		std::lock_guard lock(m_lock);
		FeatureParameters::FeatureSnapshotValue value;
		if (!ReadReady(p_feature, p_property, value)
			|| value.kind != FeatureParameters::FeatureSnapshotValueKind::Strings)
		{
			return false;
		}
		p_out = value.strings;
		return true;
	}

	bool FeatureSnapshotStore::TryGetSubValues(
		Geometry::FeatureHandle p_feature, std::vector<std::string>& p_out) const
	{
		if (!p_feature)
		{
			return false;
		}
		std::lock_guard lock(m_lock);
		const auto it = m_entries.find(p_feature.value);
		if (it == m_entries.end() || it->second.pending != 0)
		{
			return false;
		}
		p_out = it->second.snapshot.subValues;
		return true;
	}

	bool FeatureSnapshotStore::TryGetReferenceNames(
		Geometry::FeatureHandle p_feature,
		std::vector<std::vector<std::string>>& p_out) const
	{
		if (!p_feature)
		{
			return false;
		}
		std::lock_guard lock(m_lock);
		const auto it = m_entries.find(p_feature.value);
		if (it == m_entries.end() || it->second.pending != 0)
		{
			return false;
		}
		p_out = it->second.snapshot.referenceNames;
		return true;
	}

	bool FeatureSnapshotStore::TryGetShapePresence(
		Geometry::FeatureHandle p_feature, bool& p_hasShape,
		bool& p_hasToolShape) const
	{
		if (!p_feature)
		{
			return false;
		}
		std::lock_guard lock(m_lock);
		const auto it = m_entries.find(p_feature.value);
		if (it == m_entries.end() || it->second.pending != 0)
		{
			return false;
		}
		p_hasShape = it->second.snapshot.hasShape;
		p_hasToolShape = it->second.snapshot.hasToolShape;
		return true;
	}
}
