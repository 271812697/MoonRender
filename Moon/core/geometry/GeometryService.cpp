#include "core/geometry/GeometryService.h"

#include "core/geometry/GeometryQueries.h"
#include "feature/FeatureSnapshot.h"
#include "feature/SubShapeRef.h"
#include "core/geometry/GeometryTessellation.h"
#include "core/log.h"
#include "feature/Feature.h"
#include "feature/FeatureBaseProfile.h"

#include <TopAbs_ShapeEnum.hxx>

#include <exception>
#include <memory>
#include <stdexcept>
#include <utility>

namespace MOON::Geometry
{
	namespace
	{
		// One recorded geometry command is tiny, and one FIFO ring carries the whole serialized
		// geometry stream: feature/sketch commands, queries, export and BuildTessellation.
		constexpr size_t kRequiredBatchBytes = 64 * 1024;
		constexpr size_t kCommandRingBytes = 1024 * 1024;
	}

	GeometryService& GeometryService::Get()
	{
		// Deliberately never destroyed: Feature destructors may unbind handles while static
		// destruction runs, and the worker is joined explicitly through Shutdown().
		static GeometryService* service = new GeometryService();
		return *service;
	}

	GeometryService::GeometryService()
		: m_features(),
		m_results(),
		m_driver(m_features, m_results),
		m_queue(kRequiredBatchBytes, kCommandRingBytes),
		m_commands(m_driver, m_queue.GetCircularBuffer())
	{
	}

	GeometryService::~GeometryService() = default;

	void GeometryService::Init()
	{
		std::unique_lock lock(m_stateMutex);
		if (m_thread.joinable())
		{
			return;
		}
		m_ready = false;
		m_stopping.store(false, std::memory_order_release);
		m_driver.SetStopping(false);
		m_thread = std::thread([this]() { WorkerLoop(); });
		m_readyCondition.wait(lock, [this]() { return m_ready; });
	}

	void GeometryService::Shutdown()
	{
		{
			std::lock_guard lock(m_stateMutex);
			if (!m_thread.joinable())
			{
				return;
			}
			m_stopping.store(true, std::memory_order_release);
		}
		m_driver.SetStopping(true);
		m_queue.RequestExit();
		if (m_thread.joinable())
		{
			m_thread.join();
		}
		m_results.FailAll(std::make_exception_ptr(
			std::runtime_error("geometry service stopped")));
	}

	bool GeometryService::IsRunning() const
	{
		std::lock_guard lock(m_stateMutex);
		return m_running;
	}

	bool GeometryService::IsGeometryThread() const
	{
		std::lock_guard lock(m_stateMutex);
		return m_running && std::this_thread::get_id() == m_workerId;
	}

	bool GeometryService::IsStopping() const
	{
		return m_stopping.load(std::memory_order_acquire);
	}

	void GeometryService::WorkerLoop()
	{
		{
			std::lock_guard lock(m_stateMutex);
			m_workerId = std::this_thread::get_id();
			m_running = true;
			m_ready = true;
		}
		m_readyCondition.notify_all();

		for (;;)
		{
			// WaitForCommands returns an empty list when exit was requested; it blocks on the
			// queue's own condition otherwise. The consumer drains batches in FIFO order.
			const std::vector<Core::Command::CommandBufferQueue::Range> batches
				= m_queue.WaitForCommands();
			if (batches.empty())
			{
				break;
			}
			for (const Core::Command::CommandBufferQueue::Range& range : batches)
			{
				m_commands.Execute(range.begin, range.end);
				m_queue.ReleaseBuffer(range);
			}
			if (m_stopping.load(std::memory_order_acquire))
			{
				break;
			}
		}

		std::lock_guard lock(m_stateMutex);
		m_running = false;
		m_workerId = std::thread::id{};
	}

	GeometryResultHandle GeometryService::CompleteInlineBool(bool p_ok)
	{
		GeometryResult result;
		result.ok = p_ok;
		return CompleteInlineResult(std::move(result));
	}

	GeometryResultHandle GeometryService::CompleteInlineShape(Part::TopoShape p_shape)
	{
		GeometryResult result;
		result.ok = true;
		result.hasShape = true;
		result.shape = std::move(p_shape);
		return CompleteInlineResult(std::move(result));
	}

	GeometryResultHandle GeometryService::CompleteInlineResult(GeometryResult p_result)
	{
		const GeometryResultHandle handle = m_results.Allocate();
		m_results.Complete(handle, std::move(p_result));
		return handle;
	}

	GeometryResultHandle GeometryService::FailInline(std::exception_ptr p_error)
	{
		const GeometryResultHandle handle = m_results.Allocate();
		m_results.Fail(handle, std::move(p_error));
		return handle;
	}

	Part::TopoShape GeometryService::BaseSolidShapeInline(Feature& p_feature) const
	{
		for (Feature* base = p_feature.getBaseFeature(); base != nullptr;
			base = base->getBaseFeature())
		{
			Part::TopoShape shape = base->getWorldTopoShape();
			if (shape.isNull())
			{
				continue;
			}
			if (shape.countSubShapes(TopAbs_SOLID) > 0)
			{
				return shape;
			}
		}
		return {};
	}

	GeometryResultHandle GeometryService::ExecuteFeature(FeatureHandle p_feature)
	{
		FeatureSnapshotStore::Get().NotePending(p_feature);
		if (!IsRunning() || IsGeometryThread())
		{
			Feature* const feature = m_features.Find(p_feature);
			const bool ok = feature != nullptr && feature->execute();
			if (feature != nullptr)
			{
				m_driver.PublishFeatureSnapshot(p_feature);
			}
			return CompleteInlineBool(ok);
		}
		const GeometryResultHandle result = m_results.Allocate();
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.ExecuteFeature(p_feature, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::ExecuteFeaturePreview(FeatureHandle p_feature)
	{
		FeatureSnapshotStore::Get().NotePending(p_feature);
		if (!IsRunning() || IsGeometryThread())
		{
			GeometryResult result;
			if (Feature* const feature = m_features.Find(p_feature))
			{
				result.ok = feature->execute();
				if (result.ok)
				{
					result.shape = feature->getPreviewShape();
					result.hasShape = !result.shape.isNull();
				}
				m_driver.PublishFeatureSnapshot(p_feature);
			}
			return CompleteInlineResult(std::move(result));
		}
		const GeometryResultHandle result = m_results.Allocate();
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.ExecuteFeaturePreview(p_feature, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::CreateFeature(
		const std::string& p_type,
		const std::string& p_name,
		const std::string& p_tag,
		int p_addSubType)
	{
		const GeometryResultHandle result = m_results.Allocate();
		if (!IsRunning() || IsGeometryThread())
		{
			m_driver.CreateFeature(p_type, p_name, p_tag, p_addSubType, result);
			return result;
		}
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.CreateFeature(p_type, p_name, p_tag, p_addSubType, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::DestroyFeature(FeatureHandle p_feature)
	{
		const GeometryResultHandle result = m_results.Allocate();
		if (!IsRunning() || IsGeometryThread())
		{
			m_driver.DestroyFeature(p_feature, result);
			return result;
		}
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.DestroyFeature(p_feature, result);
			m_queue.Flush();
		}
		return result;
	}

	std::string GeometryService::FeatureType(FeatureHandle p_feature) const
	{
		return m_features.TypeOf(p_feature);
	}

	bool GeometryService::IsFeature3D(FeatureHandle p_feature) const
	{
		return m_features.Is3D(p_feature);
	}

	GeometryResultHandle GeometryService::GetFeatureFloat(
		FeatureHandle p_feature, uint32_t p_property)
	{
		{
			double value = 0.0;
			if (FeatureSnapshotStore::Get().TryGetNumber(p_feature, p_property, value))
			{
				GeometryResult cached;
				cached.ok = true;
				cached.value = value;
				return CompleteInlineResult(std::move(cached));
			}
		}
		const GeometryResultHandle result = m_results.Allocate();
		if (!IsRunning() || IsGeometryThread())
		{
			m_driver.GetFeatureFloat(p_feature, p_property, result);
			return result;
		}
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.GetFeatureFloat(p_feature, p_property, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::SetFeatureFloat(
		FeatureHandle p_feature, uint32_t p_property, double p_value)
	{
		FeatureSnapshotStore::Get().NotePending(p_feature);
		const GeometryResultHandle result = m_results.Allocate();
		if (!IsRunning() || IsGeometryThread())
		{
			m_driver.SetFeatureFloat(p_feature, p_property, p_value, result);
			return result;
		}
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.SetFeatureFloat(p_feature, p_property, p_value, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::GetFeatureDouble(
		FeatureHandle p_feature, uint32_t p_property)
	{
		{
			double value = 0.0;
			if (FeatureSnapshotStore::Get().TryGetNumber(p_feature, p_property, value))
			{
				GeometryResult cached;
				cached.ok = true;
				cached.value = value;
				return CompleteInlineResult(std::move(cached));
			}
		}
		const GeometryResultHandle result = m_results.Allocate();
		if (!IsRunning() || IsGeometryThread())
		{
			m_driver.GetFeatureDouble(p_feature, p_property, result);
			return result;
		}
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.GetFeatureDouble(p_feature, p_property, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::SetFeatureDouble(
		FeatureHandle p_feature, uint32_t p_property, double p_value)
	{
		FeatureSnapshotStore::Get().NotePending(p_feature);
		const GeometryResultHandle result = m_results.Allocate();
		if (!IsRunning() || IsGeometryThread())
		{
			m_driver.SetFeatureDouble(p_feature, p_property, p_value, result);
			return result;
		}
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.SetFeatureDouble(p_feature, p_property, p_value, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::GetFeatureInt(
		FeatureHandle p_feature, uint32_t p_property)
	{
		{
			double value = 0.0;
			if (FeatureSnapshotStore::Get().TryGetNumber(p_feature, p_property, value))
			{
				GeometryResult cached;
				cached.ok = true;
				cached.value = value;
				return CompleteInlineResult(std::move(cached));
			}
		}
		const GeometryResultHandle result = m_results.Allocate();
		if (!IsRunning() || IsGeometryThread())
		{
			m_driver.GetFeatureInt(p_feature, p_property, result);
			return result;
		}
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.GetFeatureInt(p_feature, p_property, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::SetFeatureInt(
		FeatureHandle p_feature, uint32_t p_property, int32_t p_value)
	{
		FeatureSnapshotStore::Get().NotePending(p_feature);
		const GeometryResultHandle result = m_results.Allocate();
		if (!IsRunning() || IsGeometryThread())
		{
			m_driver.SetFeatureInt(p_feature, p_property, p_value, result);
			return result;
		}
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.SetFeatureInt(p_feature, p_property, p_value, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::GetFeatureBool(
		FeatureHandle p_feature, uint32_t p_property)
	{
		{
			double value = 0.0;
			if (FeatureSnapshotStore::Get().TryGetNumber(p_feature, p_property, value))
			{
				GeometryResult cached;
				cached.ok = true;
				cached.value = value;
				return CompleteInlineResult(std::move(cached));
			}
		}
		const GeometryResultHandle result = m_results.Allocate();
		if (!IsRunning() || IsGeometryThread())
		{
			m_driver.GetFeatureBool(p_feature, p_property, result);
			return result;
		}
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.GetFeatureBool(p_feature, p_property, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::SetFeatureBool(
		FeatureHandle p_feature, uint32_t p_property, bool p_value)
	{
		FeatureSnapshotStore::Get().NotePending(p_feature);
		const GeometryResultHandle result = m_results.Allocate();
		if (!IsRunning() || IsGeometryThread())
		{
			m_driver.SetFeatureBool(p_feature, p_property, p_value, result);
			return result;
		}
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.SetFeatureBool(p_feature, p_property, p_value, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::GetFeatureVector(
		FeatureHandle p_feature, uint32_t p_property)
	{
		{
			Maths::FVector3 value;
			if (FeatureSnapshotStore::Get().TryGetVector(p_feature, p_property, value))
			{
				GeometryResult cached;
				cached.ok = true;
				cached.hasPoint = true;
				cached.point = value;
				return CompleteInlineResult(std::move(cached));
			}
		}
		const GeometryResultHandle result = m_results.Allocate();
		if (!IsRunning() || IsGeometryThread())
		{
			m_driver.GetFeatureVector(p_feature, p_property, result);
			return result;
		}
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.GetFeatureVector(p_feature, p_property, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::SetFeatureVector(
		FeatureHandle p_feature, uint32_t p_property, const Maths::FVector3& p_value)
	{
		FeatureSnapshotStore::Get().NotePending(p_feature);
		const GeometryResultHandle result = m_results.Allocate();
		if (!IsRunning() || IsGeometryThread())
		{
			m_driver.SetFeatureVector(p_feature, p_property, p_value, result);
			return result;
		}
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.SetFeatureVector(p_feature, p_property, p_value, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::GetFeatureVec(
		FeatureHandle p_feature, uint32_t p_property)
	{
		{
			Maths::FVector3 value;
			if (FeatureSnapshotStore::Get().TryGetVec(p_feature, p_property, value))
			{
				GeometryResult cached;
				cached.ok = true;
				cached.hasDirection = true;
				cached.direction = value;
				return CompleteInlineResult(std::move(cached));
			}
		}
		const GeometryResultHandle result = m_results.Allocate();
		if (!IsRunning() || IsGeometryThread())
		{
			m_driver.GetFeatureVec(p_feature, p_property, result);
			return result;
		}
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.GetFeatureVec(p_feature, p_property, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::SetFeatureVec(
		FeatureHandle p_feature, uint32_t p_property, const Maths::FVector3& p_direction)
	{
		FeatureSnapshotStore::Get().NotePending(p_feature);
		const GeometryResultHandle result = m_results.Allocate();
		if (!IsRunning() || IsGeometryThread())
		{
			m_driver.SetFeatureVec(p_feature, p_property, p_direction, result);
			return result;
		}
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.SetFeatureVec(p_feature, p_property, p_direction, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::GetFeatureAxis(
		FeatureHandle p_feature, uint32_t p_property)
	{
		{
			Maths::FVector3 origin;
			Maths::FVector3 direction;
			if (FeatureSnapshotStore::Get().TryGetAxis(
				p_feature, p_property, origin, direction))
			{
				GeometryResult cached;
				cached.ok = true;
				cached.hasPoint = true;
				cached.point = origin;
				cached.hasDirection = true;
				cached.direction = direction;
				return CompleteInlineResult(std::move(cached));
			}
		}
		const GeometryResultHandle result = m_results.Allocate();
		if (!IsRunning() || IsGeometryThread())
		{
			m_driver.GetFeatureAxis(p_feature, p_property, result);
			return result;
		}
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.GetFeatureAxis(p_feature, p_property, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::SetFeatureAxis(
		FeatureHandle p_feature,
		uint32_t p_property,
		const Maths::FVector3& p_origin,
		const Maths::FVector3& p_direction)
	{
		FeatureSnapshotStore::Get().NotePending(p_feature);
		const GeometryResultHandle result = m_results.Allocate();
		if (!IsRunning() || IsGeometryThread())
		{
			m_driver.SetFeatureAxis(p_feature, p_property, p_origin, p_direction, result);
			return result;
		}
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.SetFeatureAxis(
				p_feature, p_property, p_origin, p_direction, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::GetFeaturePlane(
		FeatureHandle p_feature, uint32_t p_property)
	{
		{
			Maths::FVector3 origin;
			Maths::FVector3 normal;
			if (FeatureSnapshotStore::Get().TryGetPlane(
				p_feature, p_property, origin, normal))
			{
				GeometryResult cached;
				cached.ok = true;
				cached.hasPoint = true;
				cached.point = origin;
				cached.hasDirection = true;
				cached.direction = normal;
				return CompleteInlineResult(std::move(cached));
			}
		}
		const GeometryResultHandle result = m_results.Allocate();
		if (!IsRunning() || IsGeometryThread())
		{
			m_driver.GetFeaturePlane(p_feature, p_property, result);
			return result;
		}
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.GetFeaturePlane(p_feature, p_property, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::SetFeaturePlane(
		FeatureHandle p_feature,
		uint32_t p_property,
		const Maths::FVector3& p_origin,
		const Maths::FVector3& p_normal)
	{
		FeatureSnapshotStore::Get().NotePending(p_feature);
		const GeometryResultHandle result = m_results.Allocate();
		if (!IsRunning() || IsGeometryThread())
		{
			m_driver.SetFeaturePlane(p_feature, p_property, p_origin, p_normal, result);
			return result;
		}
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.SetFeaturePlane(p_feature, p_property, p_origin, p_normal, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::GetFeatureLink(
		FeatureHandle p_feature, uint32_t p_property)
	{
		{
			FeatureHandle linked;
			if (FeatureSnapshotStore::Get().TryGetLink(p_feature, p_property, linked))
			{
				GeometryResult cached;
				cached.ok = true;
				cached.feature = linked;
				return CompleteInlineResult(std::move(cached));
			}
		}
		const GeometryResultHandle result = m_results.Allocate();
		if (!IsRunning() || IsGeometryThread())
		{
			m_driver.GetFeatureLink(p_feature, p_property, result);
			return result;
		}
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.GetFeatureLink(p_feature, p_property, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::SetFeatureLink(
		FeatureHandle p_feature, uint32_t p_property, FeatureHandle p_linked)
	{
		FeatureSnapshotStore::Get().NotePending(p_feature);
		const GeometryResultHandle result = m_results.Allocate();
		if (!IsRunning() || IsGeometryThread())
		{
			m_driver.SetFeatureLink(p_feature, p_property, p_linked, result);
			return result;
		}
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.SetFeatureLink(p_feature, p_property, p_linked, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::GetFeatureLinks(
		FeatureHandle p_feature, uint32_t p_property)
	{
		{
			std::vector<FeatureHandle> linked;
			if (FeatureSnapshotStore::Get().TryGetLinks(p_feature, p_property, linked))
			{
				GeometryResult cached;
				cached.ok = true;
				cached.features = std::move(linked);
				return CompleteInlineResult(std::move(cached));
			}
		}
		const GeometryResultHandle result = m_results.Allocate();
		if (!IsRunning() || IsGeometryThread())
		{
			m_driver.GetFeatureLinks(p_feature, p_property, result);
			return result;
		}
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.GetFeatureLinks(p_feature, p_property, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::SetFeatureLinks(
		FeatureHandle p_feature,
		uint32_t p_property,
		const std::vector<FeatureHandle>& p_linked)
	{
		FeatureSnapshotStore::Get().NotePending(p_feature);
		const GeometryResultHandle result = m_results.Allocate();
		if (!IsRunning() || IsGeometryThread())
		{
			m_driver.SetFeatureLinks(p_feature, p_property, p_linked, result);
			return result;
		}
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.SetFeatureLinks(p_feature, p_property, p_linked, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::GetFeatureSubValues(FeatureHandle p_feature)
	{
		{
			std::vector<std::string> values;
			if (FeatureSnapshotStore::Get().TryGetSubValues(p_feature, values))
			{
				GeometryResult cached;
				cached.ok = true;
				cached.strings = std::move(values);
				return CompleteInlineResult(std::move(cached));
			}
		}
		const GeometryResultHandle result = m_results.Allocate();
		if (!IsRunning() || IsGeometryThread())
		{
			m_driver.GetFeatureSubValues(p_feature, result);
			return result;
		}
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.GetFeatureSubValues(p_feature, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::SetFeatureSubValues(
		FeatureHandle p_feature, const std::vector<std::string>& p_values)
	{
		FeatureSnapshotStore::Get().NotePending(p_feature);
		const GeometryResultHandle result = m_results.Allocate();
		if (!IsRunning() || IsGeometryThread())
		{
			m_driver.SetFeatureSubValues(p_feature, p_values, result);
			return result;
		}
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.SetFeatureSubValues(p_feature, p_values, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::GetFeatureReferenceNames(FeatureHandle p_feature)
	{
		{
			std::vector<std::vector<std::string>> names;
			if (FeatureSnapshotStore::Get().TryGetReferenceNames(p_feature, names))
			{
				GeometryResult cached;
				cached.ok = true;
				cached.stringLists = std::move(names);
				return CompleteInlineResult(std::move(cached));
			}
		}
		const GeometryResultHandle result = m_results.Allocate();
		if (!IsRunning() || IsGeometryThread())
		{
			m_driver.GetFeatureReferenceNames(p_feature, result);
			return result;
		}
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.GetFeatureReferenceNames(p_feature, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::SetFeatureReferenceNames(
		FeatureHandle p_feature,
		const std::vector<std::vector<std::string>>& p_names)
	{
		FeatureSnapshotStore::Get().NotePending(p_feature);
		const GeometryResultHandle result = m_results.Allocate();
		if (!IsRunning() || IsGeometryThread())
		{
			m_driver.SetFeatureReferenceNames(p_feature, p_names, result);
			return result;
		}
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.SetFeatureReferenceNames(p_feature, p_names, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::GetFeatureText(
		FeatureHandle p_feature, uint32_t p_property)
	{
		{
			std::string text;
			if (FeatureSnapshotStore::Get().TryGetText(p_feature, p_property, text))
			{
				GeometryResult cached;
				cached.ok = true;
				cached.hasText = true;
				cached.text = std::move(text);
				return CompleteInlineResult(std::move(cached));
			}
		}
		const GeometryResultHandle result = m_results.Allocate();
		if (!IsRunning() || IsGeometryThread())
		{
			m_driver.GetFeatureText(p_feature, p_property, result);
			return result;
		}
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.GetFeatureText(p_feature, p_property, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::SetFeatureText(
		FeatureHandle p_feature, uint32_t p_property, const std::string& p_value)
	{
		FeatureSnapshotStore::Get().NotePending(p_feature);
		const GeometryResultHandle result = m_results.Allocate();
		if (!IsRunning() || IsGeometryThread())
		{
			m_driver.SetFeatureText(p_feature, p_property, p_value, result);
			return result;
		}
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.SetFeatureText(p_feature, p_property, p_value, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::GetFeatureStrings(
		FeatureHandle p_feature, uint32_t p_property)
	{
		{
			std::vector<std::string> value;
			if (FeatureSnapshotStore::Get().TryGetStrings(p_feature, p_property, value))
			{
				GeometryResult cached;
				cached.ok = true;
				cached.strings = std::move(value);
				return CompleteInlineResult(std::move(cached));
			}
		}
		const GeometryResultHandle result = m_results.Allocate();
		if (!IsRunning() || IsGeometryThread())
		{
			m_driver.GetFeatureStrings(p_feature, p_property, result);
			return result;
		}
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.GetFeatureStrings(p_feature, p_property, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::SetFeatureStrings(
		FeatureHandle p_feature,
		uint32_t p_property,
		const std::vector<std::string>& p_value)
	{
		FeatureSnapshotStore::Get().NotePending(p_feature);
		const GeometryResultHandle result = m_results.Allocate();
		if (!IsRunning() || IsGeometryThread())
		{
			m_driver.SetFeatureStrings(p_feature, p_property, p_value, result);
			return result;
		}
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.SetFeatureStrings(p_feature, p_property, p_value, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::GetFeatureShape(FeatureHandle p_feature)
	{
		const GeometryResultHandle result = m_results.Allocate();
		if (!IsRunning() || IsGeometryThread())
		{
			m_driver.GetFeatureShape(p_feature, result);
			return result;
		}
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.GetFeatureShape(p_feature, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::GetFeatureToolShape(FeatureHandle p_feature)
	{
		const GeometryResultHandle result = m_results.Allocate();
		if (!IsRunning() || IsGeometryThread())
		{
			m_driver.GetFeatureToolShape(p_feature, result);
			return result;
		}
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.GetFeatureToolShape(p_feature, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::GetFeaturePreviewShape(FeatureHandle p_feature)
	{
		const GeometryResultHandle result = m_results.Allocate();
		if (!IsRunning() || IsGeometryThread())
		{
			m_driver.GetFeaturePreviewShape(p_feature, result);
			return result;
		}
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.GetFeaturePreviewShape(p_feature, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::QueryFeatureDependencies(FeatureHandle p_feature)
	{
		const GeometryResultHandle result = m_results.Allocate();
		if (!IsRunning() || IsGeometryThread())
		{
			m_driver.QueryFeatureDependencies(p_feature, result);
			return result;
		}
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.QueryFeatureDependencies(p_feature, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::QueryDependentFeatures(
		FeatureHandle p_origin, const std::vector<FeatureHandle>& p_candidates)
	{
		const GeometryResultHandle result = m_results.Allocate();
		if (!IsRunning() || IsGeometryThread())
		{
			m_driver.QueryDependentFeatures(p_origin, p_candidates, result);
			return result;
		}
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.QueryDependentFeatures(p_origin, p_candidates, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::ResolveFeatureSubShape(
		FeatureHandle p_feature, const std::string& p_reference)
	{
		if (!IsRunning() || IsGeometryThread())
		{
			GeometryResult result;
			result.ok = true;
			try
			{
				if (Feature* const feature = m_features.Find(p_feature))
				{
					std::vector<std::string> names;
					result.shape = ResolveSubShapeRef(
						*feature, p_reference, names, std::string{});
				}
				result.hasShape = !result.shape.isNull();
				return CompleteInlineResult(std::move(result));
			}
			catch (...)
			{
				return FailInline(std::current_exception());
			}
		}
		const GeometryResultHandle handle = m_results.Allocate();
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.ResolveFeatureSubShape(p_feature, p_reference, handle);
			m_queue.Flush();
		}
		return handle;
	}

	GeometryResultHandle GeometryService::SetFeatureShape(
		FeatureHandle p_feature, const Part::TopoShape& p_shape)
	{
		FeatureSnapshotStore::Get().NotePending(p_feature);
		const GeometryResultHandle result = m_results.Allocate();
		if (!IsRunning() || IsGeometryThread())
		{
			m_driver.SetFeatureShape(p_feature, p_shape, result);
			return result;
		}
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.SetFeatureShape(p_feature, p_shape, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::QueryFeatureReference(
		FeatureHandle p_feature,
		const std::string& p_reference,
		SubShapeQueryKind p_kind)
	{
		const GeometryResultHandle result = m_results.Allocate();
		if (!IsRunning() || IsGeometryThread())
		{
			m_driver.QueryFeatureReference(
				p_feature, p_reference, static_cast<int32_t>(p_kind), result);
			return result;
		}
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.QueryFeatureReference(
				p_feature, p_reference, static_cast<int32_t>(p_kind), result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::SetSketchResult(
		FeatureHandle p_feature,
		const Part::TopoShape& p_shape,
		const Part::TopoShape& p_profile_shape)
	{
		FeatureSnapshotStore::Get().NotePending(p_feature);
		const GeometryResultHandle result = m_results.Allocate();
		if (!IsRunning() || IsGeometryThread())
		{
			m_driver.SetSketchResult(p_feature, p_shape, p_profile_shape, result);
			return result;
		}
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.SetSketchResult(p_feature, p_shape, p_profile_shape, result);
			m_queue.Flush();
		}
		return result;
	}

	void GeometryService::SetFeatureTransform(
		FeatureHandle p_feature,
		const Base::Matrix4D& p_localMatrix,
		const Maths::FVector3& p_localPosition,
		const Maths::FVector3& p_worldPosition,
		const Maths::FVector3& p_worldForward,
		const Maths::FVector3& p_worldRight,
		const Maths::FVector3& p_worldUp)
	{
		if (!IsRunning() || IsGeometryThread())
		{
			m_driver.SetFeatureTransform(
				p_feature,
				p_localMatrix,
				p_localPosition,
				p_worldPosition,
				p_worldForward,
				p_worldRight,
				p_worldUp);
			return;
		}
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.SetFeatureTransform(
				p_feature,
				p_localMatrix,
				p_localPosition,
				p_worldPosition,
				p_worldForward,
				p_worldRight,
				p_worldUp);
			m_queue.Flush();
		}
	}

	GeometryResultHandle GeometryService::SetExtrudeUpToFaceTarget(
		FeatureHandle p_feature,
		FeatureHandle p_target,
		const std::string& p_reference,
		const std::vector<std::string>& p_names)
	{
		FeatureSnapshotStore::Get().NotePending(p_feature);
		const GeometryResultHandle result = m_results.Allocate();
		if (!IsRunning() || IsGeometryThread())
		{
			m_driver.SetExtrudeUpToFaceTarget(
				p_feature, p_target, p_reference, p_names, result);
			return result;
		}
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.SetExtrudeUpToFaceTarget(
				p_feature, p_target, p_reference, p_names, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::ApplyExtrudeUpToFace(
		FeatureHandle p_feature,
		const Part::TopoShape& p_picked,
		FeatureHandle p_target,
		const std::string& p_reference)
	{
		FeatureSnapshotStore::Get().NotePending(p_feature);
		const GeometryResultHandle result = m_results.Allocate();
		if (!IsRunning() || IsGeometryThread())
		{
			m_driver.ApplyExtrudeUpToFace(
				p_feature, p_picked, p_target, p_reference, result);
			return result;
		}
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.ApplyExtrudeUpToFace(
				p_feature, p_picked, p_target, p_reference, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::MirrorApplyPlaneFromFace(
		FeatureHandle p_feature, const Part::TopoShape& p_face)
	{
		FeatureSnapshotStore::Get().NotePending(p_feature);
		const GeometryResultHandle result = m_results.Allocate();
		if (!IsRunning() || IsGeometryThread())
		{
			m_driver.MirrorApplyPlaneFromFace(p_feature, p_face, result);
			return result;
		}
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.MirrorApplyPlaneFromFace(p_feature, p_face, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::MirrorApplyPlaneFromReference(
		FeatureHandle p_feature, FeatureHandle p_base, const std::string& p_reference)
	{
		FeatureSnapshotStore::Get().NotePending(p_feature);
		const GeometryResultHandle result = m_results.Allocate();
		if (!IsRunning() || IsGeometryThread())
		{
			m_driver.MirrorApplyPlaneFromReference(
				p_feature, p_base, p_reference, result);
			return result;
		}
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.MirrorApplyPlaneFromReference(
				p_feature, p_base, p_reference, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::RefineFeature(FeatureHandle p_feature)
	{
		if (!IsRunning() || IsGeometryThread())
		{
			Feature* const feature = m_features.Find(p_feature);
			if (feature != nullptr)
			{
				feature->refineResultShape();
			}
			return CompleteInlineBool(feature != nullptr);
		}
		const GeometryResultHandle result = m_results.Allocate();
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.RefineFeature(p_feature, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::CommitFeature(
		FeatureHandle p_feature, uint64_t p_entityTag, uint64_t p_generation)
	{
		const GeometryResultHandle result = m_results.Allocate();
		if (!IsRunning() || IsGeometryThread())
		{
			m_driver.CommitFeature(p_feature, p_entityTag, p_generation, result);
			return result;
		}
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.CommitFeature(p_feature, p_entityTag, p_generation, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::ExecuteRefineCommitFeature(
		FeatureHandle p_feature, uint64_t p_entityTag, uint64_t p_generation)
	{
		FeatureSnapshotStore::Get().NotePending(p_feature);
		const GeometryResultHandle result = m_results.Allocate();
		if (!IsRunning() || IsGeometryThread())
		{
			m_driver.ExecuteRefineCommitFeature(
				p_feature, p_entityTag, p_generation, result);
			return result;
		}
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.ExecuteRefineCommitFeature(
				p_feature, p_entityTag, p_generation, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::MakeDoneFeature(
		FeatureHandle p_feature, uint64_t p_entityTag, uint64_t p_generation)
	{
		FeatureSnapshotStore::Get().NotePending(p_feature);
		const GeometryResultHandle result = m_results.Allocate();
		if (!IsRunning() || IsGeometryThread())
		{
			m_driver.MakeDoneFeature(p_feature, p_entityTag, p_generation, result);
			return result;
		}
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.MakeDoneFeature(p_feature, p_entityTag, p_generation, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::RebuildDependents(
		std::vector<FeatureCommitTarget> p_targets,
		GeometryResultHandle p_condition)
	{
		for (const FeatureCommitTarget& target : p_targets)
		{
			FeatureSnapshotStore::Get().NotePending(target.feature);
		}
		const GeometryResultHandle result = m_results.Allocate();
		m_results.Retain(p_condition);
		if (!IsRunning() || IsGeometryThread())
		{
			m_driver.RebuildDependents(
				std::move(p_targets), p_condition, result);
			return result;
		}
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.RebuildDependents(
				std::move(p_targets), p_condition, result);
			m_queue.Flush();
		}
		return result;
	}

	void GeometryService::RecomputeFeature(
		FeatureHandle p_feature,
		uint64_t p_generation,
		bool p_execute,
		const std::vector<FeatureHandle>& p_candidates)
	{
		FeatureSnapshotStore::Get().NotePending(p_feature);
		for (FeatureHandle candidate : p_candidates)
		{
			if (candidate && candidate != p_feature)
			{
				FeatureSnapshotStore::Get().NotePending(candidate);
			}
		}
		std::vector<FeatureHandle> candidates = p_candidates;
		if (!IsRunning() || IsGeometryThread())
		{
			m_driver.RecomputeFeature(
				p_feature, p_generation, p_execute ? 1 : 0, std::move(candidates));
			return;
		}
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.RecomputeFeature(
				p_feature, p_generation, p_execute ? 1 : 0, std::move(candidates));
			m_queue.Flush();
		}
	}

	GeometryResultHandle GeometryService::QueryWorldTopoShape(FeatureHandle p_feature)
	{
		if (!IsRunning() || IsGeometryThread())
		{
			Feature* const feature = m_features.Find(p_feature);
			return CompleteInlineShape(
				feature != nullptr ? feature->getWorldTopoShape() : Part::TopoShape{});
		}
		const GeometryResultHandle result = m_results.Allocate();
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.QueryWorldTopoShape(p_feature, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::QueryBaseSolidShape(FeatureHandle p_feature)
	{
		if (!IsRunning() || IsGeometryThread())
		{
			Feature* const feature = m_features.Find(p_feature);
			return CompleteInlineShape(
				feature != nullptr ? BaseSolidShapeInline(*feature) : Part::TopoShape{});
		}
		const GeometryResultHandle result = m_results.Allocate();
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.QueryBaseSolidShape(p_feature, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::QueryBaseSubShapes(FeatureHandle p_feature)
	{
		if (!IsRunning() || IsGeometryThread())
		{
			GeometryResult result;
			result.ok = true;
			if (Feature* const feature = m_features.Find(p_feature))
			{
				result.shapes = feature->getBaseTopoFaceShapes();
			}
			return CompleteInlineResult(std::move(result));
		}
		const GeometryResultHandle handle = m_results.Allocate();
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.QueryBaseSubShapes(p_feature, handle);
			m_queue.Flush();
		}
		return handle;
	}

	GeometryResultHandle GeometryService::QueryProfileFace(FeatureHandle p_feature)
	{
		if (!IsRunning() || IsGeometryThread())
		{
			GeometryResult result;
			result.ok = true;
			if (Feature* const feature = m_features.Find(p_feature))
			{
				if (auto* const profile = dynamic_cast<FeatureBaseProfile*>(feature))
				{
					result.shape = profile->getProfileFace();
				}
			}
			result.hasShape = !result.shape.isNull();
			return CompleteInlineResult(std::move(result));
		}
		const GeometryResultHandle handle = m_results.Allocate();
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.QueryProfileFace(p_feature, handle);
			m_queue.Flush();
		}
		return handle;
	}

	GeometryResultHandle GeometryService::QuerySubShape(
		const TopoDS_Shape& p_shape, int32_t p_type, int32_t p_index)
	{
		if (!IsRunning() || IsGeometryThread())
		{
			try
			{
				return CompleteInlineResult(
					QuerySubShapeInline(p_shape, p_type, p_index));
			}
			catch (...)
			{
				return FailInline(std::current_exception());
			}
		}
		const GeometryResultHandle result = m_results.Allocate();
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.QuerySubShape(p_shape, p_type, p_index, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::MeasureShape(
		const TopoDS_Shape& p_shape, ShapeMeasureKind p_kind)
	{
		if (!IsRunning() || IsGeometryThread())
		{
			try
			{
				return CompleteInlineResult(MeasureShapeInline(p_shape, p_kind));
			}
			catch (...)
			{
				return FailInline(std::current_exception());
			}
		}
		const GeometryResultHandle result = m_results.Allocate();
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.MeasureShape(p_shape, static_cast<int32_t>(p_kind), result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::QueryFacePlane(const TopoDS_Shape& p_shape)
	{
		if (!IsRunning() || IsGeometryThread())
		{
			try
			{
				return CompleteInlineResult(QueryFacePlaneInline(p_shape));
			}
			catch (...)
			{
				return FailInline(std::current_exception());
			}
		}
		const GeometryResultHandle result = m_results.Allocate();
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.QueryFacePlane(p_shape, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::QueryFaceNormal(const TopoDS_Shape& p_shape)
	{
		if (!IsRunning() || IsGeometryThread())
		{
			try
			{
				return CompleteInlineResult(QueryFaceNormalInline(p_shape));
			}
			catch (...)
			{
				return FailInline(std::current_exception());
			}
		}
		const GeometryResultHandle result = m_results.Allocate();
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.QueryFaceNormal(p_shape, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::QueryCurveAxis(const TopoDS_Shape& p_shape)
	{
		if (!IsRunning() || IsGeometryThread())
		{
			try
			{
				return CompleteInlineResult(QueryCurveAxisInline(p_shape));
			}
			catch (...)
			{
				return FailInline(std::current_exception());
			}
		}
		const GeometryResultHandle result = m_results.Allocate();
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.QueryCurveAxis(p_shape, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::QueryDistance(
		const TopoDS_Shape& p_shapeA, const TopoDS_Shape& p_shapeB)
	{
		if (!IsRunning() || IsGeometryThread())
		{
			try
			{
				return CompleteInlineResult(QueryDistanceInline(p_shapeA, p_shapeB));
			}
			catch (...)
			{
				return FailInline(std::current_exception());
			}
		}
		const GeometryResultHandle result = m_results.Allocate();
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.QueryDistance(p_shapeA, p_shapeB, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::ComputeUpToFace(
		const TopoDS_Shape& p_upToFace,
		const TopoDS_Shape& p_support,
		const TopoDS_Shape& p_sketch,
		const std::string& p_method,
		const Maths::FVector3& p_dir)
	{
		if (!IsRunning() || IsGeometryThread())
		{
			try
			{
				return CompleteInlineResult(ComputeUpToFaceInline(
					p_upToFace, p_support, p_sketch, p_method, p_dir));
			}
			catch (...)
			{
				return FailInline(std::current_exception());
			}
		}
		const GeometryResultHandle result = m_results.Allocate();
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.ComputeUpToFace(
				p_upToFace, p_support, p_sketch, p_method, p_dir, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::QueryContinuousEdges(
		const TopoDS_Shape& p_shape, const TopoDS_Shape& p_face)
	{
		if (!IsRunning() || IsGeometryThread())
		{
			try
			{
				return CompleteInlineResult(QueryContinuousEdgesInline(p_shape, p_face));
			}
			catch (...)
			{
				return FailInline(std::current_exception());
			}
		}
		const GeometryResultHandle result = m_results.Allocate();
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.QueryContinuousEdges(p_shape, p_face, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::QueryAdjacentFacesFromEdge(
		const TopoDS_Shape& p_edge, const TopoDS_Shape& p_base)
	{
		if (!IsRunning() || IsGeometryThread())
		{
			try
			{
				return CompleteInlineResult(
					QueryAdjacentFacesFromEdgeInline(p_edge, p_base));
			}
			catch (...)
			{
				return FailInline(std::current_exception());
			}
		}
		const GeometryResultHandle result = m_results.Allocate();
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.QueryAdjacentFacesFromEdge(p_edge, p_base, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::QueryDraggerPlacement(
		const TopoDS_Shape& p_edge, const TopoDS_Shape& p_face)
	{
		if (!IsRunning() || IsGeometryThread())
		{
			try
			{
				return CompleteInlineResult(
					QueryDraggerPlacementInline(p_edge, p_face));
			}
			catch (...)
			{
				return FailInline(std::current_exception());
			}
		}
		const GeometryResultHandle result = m_results.Allocate();
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.QueryDraggerPlacement(p_edge, p_face, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::QueryProfileCenter(const TopoDS_Shape& p_profile)
	{
		if (!IsRunning() || IsGeometryThread())
		{
			try
			{
				return CompleteInlineResult(QueryProfileCenterInline(p_profile));
			}
			catch (...)
			{
				return FailInline(std::current_exception());
			}
		}
		const GeometryResultHandle result = m_results.Allocate();
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.QueryProfileCenter(p_profile, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::QueryEdgeDressupPlacement(FeatureHandle p_feature)
	{
		const GeometryResultHandle result = m_results.Allocate();
		if (!IsRunning() || IsGeometryThread())
		{
			m_driver.QueryEdgeDressupPlacement(p_feature, result);
			return result;
		}
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.QueryEdgeDressupPlacement(p_feature, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::MakeBox(
		double p_width, double p_depth, double p_height)
	{
		if (!IsRunning() || IsGeometryThread())
		{
			try
			{
				return CompleteInlineResult(MakeBoxInline(p_width, p_depth, p_height));
			}
			catch (...)
			{
				return FailInline(std::current_exception());
			}
		}
		const GeometryResultHandle result = m_results.Allocate();
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.MakeBox(p_width, p_depth, p_height, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::MakeCylinder(double p_radius, double p_height)
	{
		if (!IsRunning() || IsGeometryThread())
		{
			try
			{
				return CompleteInlineResult(MakeCylinderInline(p_radius, p_height));
			}
			catch (...)
			{
				return FailInline(std::current_exception());
			}
		}
		const GeometryResultHandle result = m_results.Allocate();
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.MakeCylinder(p_radius, p_height, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::MakeSphere(double p_radius)
	{
		if (!IsRunning() || IsGeometryThread())
		{
			try
			{
				return CompleteInlineResult(MakeSphereInline(p_radius));
			}
			catch (...)
			{
				return FailInline(std::current_exception());
			}
		}
		const GeometryResultHandle result = m_results.Allocate();
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.MakeSphere(p_radius, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::MakeCone(
		double p_radiusBottom, double p_radiusTop, double p_height)
	{
		if (!IsRunning() || IsGeometryThread())
		{
			try
			{
				return CompleteInlineResult(
					MakeConeInline(p_radiusBottom, p_radiusTop, p_height));
			}
			catch (...)
			{
				return FailInline(std::current_exception());
			}
		}
		const GeometryResultHandle result = m_results.Allocate();
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.MakeCone(p_radiusBottom, p_radiusTop, p_height, result);
			m_queue.Flush();
		}
		return result;
	}

	GeometryResultHandle GeometryService::TransformShape(
		GeometryResultHandle p_shape, const Base::Matrix4D& p_matrix)
	{
		const GeometryResultHandle result = m_results.Allocate();
		if (!IsRunning() || IsGeometryThread())
		{
			GeometryResult input;
			if (!m_results.TryRead(p_shape, input) || !input.hasShape
				|| input.shape.isNull())
			{
				m_results.Fail(result, std::make_exception_ptr(std::runtime_error(
					"geometry TransformShape used an invalid or failed shape result")));
				return result;
			}
			try
			{
				m_results.Complete(result,
					TransformShapeInline(input.shape.getShape(), p_matrix));
			}
			catch (...)
			{
				m_results.Fail(result, std::current_exception());
			}
			return result;
		}
		m_results.Retain(p_shape);
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.TransformShape(p_shape, p_matrix, result);
			m_queue.Flush();
		}
		return result;
	}

	void GeometryService::ExportShape(
		const TopoDS_Shape& p_shape,
		const std::string& p_path,
		ShapeExportFormat p_format)
	{
		if (!IsRunning() || IsGeometryThread())
		{
			try
			{
				ExportShapeInline(p_shape, p_path, p_format);
			}
			catch (const std::exception& e)
			{
				CORE_ERROR("[Geometry] export failed: {0}", e.what());
			}
			catch (...)
			{
				CORE_ERROR("[Geometry] export failed");
			}
			return;
		}
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.ExportShape(p_shape, p_path, static_cast<int32_t>(p_format));
			m_queue.Flush();
		}
	}

	void GeometryService::RequestTessellation(
		TopoDS_Shape p_shape, uint64_t p_entityTag, uint64_t p_generation)
	{
		if (!IsRunning() || IsGeometryThread())
		{
			// Only tools/tests without a started service reach the first branch; the normal path
			// records BuildTessellation as a normal command in the geometry FIFO stream.
			m_driver.BuildTessellation(std::move(p_shape), p_entityTag, p_generation);
			return;
		}
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.BuildTessellation(
				std::move(p_shape), p_entityTag, p_generation);
			m_queue.Flush();
		}
	}

	void GeometryService::RequestTessellation(
		GeometryResultHandle p_shape, uint64_t p_entityTag, uint64_t p_generation)
	{
		if (!IsRunning() || IsGeometryThread())
		{
			GeometryResult input;
			if (m_results.TryRead(p_shape, input) && input.hasShape
				&& !input.shape.isNull())
			{
				m_driver.BuildTessellation(
					input.shape.getShape(), p_entityTag, p_generation);
			}
			else
			{
				CORE_ERROR("[Geometry] tessellation command used an invalid or failed shape result");
			}
			return;
		}
		m_results.Retain(p_shape);
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.BuildTessellationFromResult(p_shape, p_entityTag, p_generation);
			m_queue.Flush();
		}
	}

	void GeometryService::RequestFeatureTessellation(
		FeatureHandle p_feature, uint64_t p_entityTag, uint64_t p_generation)
	{
		if (!IsRunning() || IsGeometryThread())
		{
			m_driver.BuildFeatureTessellation(p_feature, p_entityTag, p_generation);
			return;
		}
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.BuildFeatureTessellation(p_feature, p_entityTag, p_generation);
			m_queue.Flush();
		}
	}

	GeometryResult GeometryService::WaitResult(GeometryResultHandle p_result)
	{
		return m_results.Wait(p_result);
	}

	GeometryResult GeometryService::TakeResult(GeometryResultHandle p_result)
	{
		try
		{
			GeometryResult result = m_results.Wait(p_result);
			m_results.Release(p_result);
			return result;
		}
		catch (...)
		{
			m_results.Release(p_result);
			throw;
		}
	}

	bool GeometryService::TakeOk(GeometryResultHandle p_result)
	{
		return TakeResult(p_result).ok;
	}

	Part::TopoShape GeometryService::TakeShape(GeometryResultHandle p_result)
	{
		GeometryResult result = TakeResult(p_result);
		return std::move(result.shape);
	}

	bool GeometryService::TryResult(
		GeometryResultHandle p_result, GeometryResult& p_resultOut) const
	{
		return m_results.TryRead(p_result, p_resultOut);
	}

	bool GeometryService::IsResultDone(GeometryResultHandle p_result) const
	{
		return m_results.IsDone(p_result);
	}

	void GeometryService::ReleaseResult(GeometryResultHandle p_result)
	{
		m_results.Release(p_result);
	}

	void GeometryService::SetResultCompletionHandler(
		GeometryResultTable::CompletionHandler p_handler, void* p_context)
	{
		m_results.SetCompletionHandler(p_handler, p_context);
	}

	void GeometryService::SetTessellationHandler(TessellationHandler p_handler, void* p_context)
	{
		m_driver.SetTessellationHandler(p_handler, p_context);
	}

	void GeometryService::SetFeatureCommitHandler(
		FeatureCommitHandler p_handler, void* p_context)
	{
		m_driver.SetFeatureCommitHandler(p_handler, p_context);
	}

	void GeometryService::SetFeatureSnapshotHandler(
		FeatureSnapshotHandler p_handler, void* p_context)
	{
		m_driver.SetFeatureSnapshotHandler(p_handler, p_context);
	}

}
