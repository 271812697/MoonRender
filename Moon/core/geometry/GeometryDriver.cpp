#include "core/geometry/GeometryDriver.h"

#include "core/geometry/GeometryDispatcher.h"
#include "core/geometry/GeometryQueries.h"
#include "core/geometry/GeometryTessellation.h"
#include "core/log.h"
#include "feature/Feature.h"
#include "feature/FeatureBaseProfile.h"
#include "feature/FeatureOps.h"
#include "feature/FeatureParameters.h"
#include "feature/ExtrudeFeature.h"
#include "feature/HelixFeature.h"
#include "feature/LinearPatternFeature.h"
#include "feature/LoftFeature.h"
#include "feature/MirrorFeature.h"
#include "feature/PipeFeature.h"
#include "feature/PolarPatternFeature.h"
#include "feature/SketcherFeature.h"
#include "feature/SubShapeRef.h"

#include <Standard_Failure.hxx>
#include <TopAbs_ShapeEnum.hxx>
#include <base/Exception.h>

#include <algorithm>
#include <exception>
#include <memory>
#include <stdexcept>
#include <utility>

namespace MOON::Geometry
{
	namespace
	{
		[[noreturn]] void UnknownFeatureProperty(uint32_t p_property)
		{
			throw std::runtime_error(
				"geometry command used an unknown feature property "
				+ std::to_string(p_property));
		}

		/** Releases the input result reference retained by the recording side when a command
		 * that consumes an earlier result finishes. */
		struct InputResultLease
		{
			GeometryResultTable& table;
			GeometryResultHandle handle;

			~InputResultLease()
			{
				table.Release(handle);
			}
		};

		template <typename Fn>
		void RunQuery(
			GeometryResultTable& p_results,
			GeometryResultHandle p_result,
			Fn&& p_query)
		{
			try
			{
				p_results.Complete(p_result, p_query());
			}
			catch (...)
			{
				p_results.Fail(p_result, std::current_exception());
			}
		}

		/** The features a feature is built from, directly: the shape it is stacked on, the
		 * profile it uses, a pipe's path, a pad's up-to-face target, a pattern's originals, a
		 * loft's sections and a helix's axis. Deduplicated, in a stable order. */
		void CollectFeatureDependencies(Feature& p_feature, std::vector<Feature*>& p_out)
		{
			const auto add = [&p_out](Feature* p_dependency) {
				if (p_dependency == nullptr
					|| std::find(p_out.begin(), p_out.end(), p_dependency) != p_out.end()) {
					return;
				}
				p_out.push_back(p_dependency);
			};
			add(p_feature.getBaseFeature());
			if (auto* profile = dynamic_cast<FeatureBaseProfile*>(&p_feature)) {
				add(profile->getProfile());
			}
			if (auto* pipe = dynamic_cast<PipeFeature*>(&p_feature)) {
				add(pipe->spineFeature);
			}
			if (auto* extrude = dynamic_cast<ExtrudeFeature*>(&p_feature)) {
				add(extrude->upToFaceFeature);
			}
			if (auto* polar = dynamic_cast<PolarPatternFeature*>(&p_feature)) {
				for (Feature* original : polar->originals) {
					add(original);
				}
			}
			if (auto* linear = dynamic_cast<LinearPatternFeature*>(&p_feature)) {
				for (Feature* original : linear->originals) {
					add(original);
				}
			}
			if (auto* mirror = dynamic_cast<MirrorFeature*>(&p_feature)) {
				for (Feature* original : mirror->originals) {
					add(original);
				}
			}
			if (auto* loft = dynamic_cast<LoftFeature*>(&p_feature)) {
				for (Feature* section : loft->sections) {
					add(section);
				}
			}
			if (auto* helix = dynamic_cast<HelixFeature*>(&p_feature)) {
				add(helix->axisFeature);
			}
		}

		/** Whether p_candidate depends on p_origin through the feature link graph. */
		bool DependsOnFeature(Feature* p_origin, Feature* p_candidate)
		{
			std::vector<Feature*> stack{ p_candidate };
			std::vector<Feature*> visited;
			while (!stack.empty())
			{
				Feature* current = stack.back();
				stack.pop_back();
				if (current == p_origin)
				{
					return true;
				}
				if (current == nullptr
					|| std::find(visited.begin(), visited.end(), current)
						!= visited.end())
				{
					continue;
				}
				visited.push_back(current);
				std::vector<Feature*> dependencies;
				CollectFeatureDependencies(*current, dependencies);
				for (Feature* dependency : dependencies)
				{
					stack.push_back(dependency);
				}
			}
			return false;
		}
	}

	GeometryDriver::GeometryDriver(
		FeatureStore& p_features,
		GeometryResultTable& p_results)
		: m_features(p_features), m_results(p_results)
	{
	}

	GeometryDispatcher GeometryDriver::GetDispatcher() const
	{
		return ConcreteDispatcher<GeometryDriver>::Make();
	}

	void GeometryDriver::SetTessellationHandler(TessellationHandler p_handler, void* p_context)
	{
		std::lock_guard lock(m_handlerMutex);
		m_tessellationHandler = p_handler;
		m_tessellationContext = p_context;
	}

	void GeometryDriver::SetFeatureCommitHandler(
		FeatureCommitHandler p_handler, void* p_context)
	{
		std::lock_guard lock(m_handlerMutex);
		m_featureCommitHandler = p_handler;
		m_featureCommitContext = p_context;
	}

	void GeometryDriver::SetFeatureSnapshotHandler(
		FeatureSnapshotHandler p_handler, void* p_context)
	{
		std::lock_guard lock(m_handlerMutex);
		m_featureSnapshotHandler = p_handler;
		m_featureSnapshotContext = p_context;
	}

	void GeometryDriver::SetStopping(bool p_stopping)
	{
		m_stopping.store(p_stopping, std::memory_order_release);
	}

	void GeometryDriver::PublishFeatureSnapshot(FeatureHandle p_feature)
	{
		if (!p_feature)
		{
			return;
		}
		Feature* const feature = m_features.Find(p_feature);
		if (feature == nullptr)
		{
			return;
		}
		FeatureParameters::FeatureSnapshot snapshot;
		try
		{
			snapshot = FeatureParameters::CaptureSnapshot(*feature);
		}
		catch (...)
		{
			CORE_ERROR("[Geometry] could not capture the parameters of a feature");
			return;
		}
		snapshot.revision = ++m_snapshotRevision;
		FeatureSnapshotHandler handler = nullptr;
		void* context = nullptr;
		{
			std::lock_guard lock(m_handlerMutex);
			handler = m_featureSnapshotHandler;
			context = m_featureSnapshotContext;
		}
		if (handler != nullptr)
		{
			handler(context, std::move(snapshot));
		}
	}

	Feature* GeometryDriver::ResolveFeature(
		FeatureHandle p_handle, GeometryResultHandle p_result)
	{
		Feature* const feature = m_features.Find(p_handle);
		if (feature == nullptr)
		{
			Fail(p_result, std::make_exception_ptr(
				std::runtime_error("geometry command used an invalid feature handle")));
		}
		return feature;
	}

	void GeometryDriver::CompleteBool(GeometryResultHandle p_result, bool p_ok)
	{
		GeometryResult result;
		result.ok = p_ok;
		m_results.Complete(p_result, std::move(result));
	}

	void GeometryDriver::CompleteShape(GeometryResultHandle p_result, Part::TopoShape p_shape)
	{
		GeometryResult result;
		result.ok = true;
		result.hasShape = true;
		result.shape = std::move(p_shape);
		m_results.Complete(p_result, std::move(result));
	}

	void GeometryDriver::CompleteResult(
		GeometryResultHandle p_result, GeometryResult p_value)
	{
		m_results.Complete(p_result, std::move(p_value));
	}

	void GeometryDriver::Fail(GeometryResultHandle p_result, std::exception_ptr p_error)
	{
		m_results.Fail(p_result, std::move(p_error));
	}

	void GeometryDriver::NotifyFeatureCommit(
		FeatureHandle p_feature,
		uint64_t p_entityTag,
		uint64_t p_generation,
		const TopoDS_Shape& p_shape)
	{
		if (!p_feature || p_shape.IsNull())
		{
			return;
		}
		FeatureCommitHandler handler = nullptr;
		void* context = nullptr;
		{
			std::lock_guard lock(m_handlerMutex);
			handler = m_featureCommitHandler;
			context = m_featureCommitContext;
		}
		if (handler != nullptr)
		{
			handler(context, p_feature, p_entityTag, p_generation, p_shape);
		}
	}

	void GeometryDriver::CreateFeature(
		std::string p_type,
		std::string p_name,
		std::string p_tag,
		int32_t p_addSubType,
		GeometryResultHandle p_result)
	{
		try
		{
			std::unique_ptr<Feature> feature(
				FeatureOps::ConstructFeature(p_type, p_name, p_tag, p_addSubType));
			if (!feature)
			{
				CompleteBool(p_result, false);
				return;
			}
			const FeatureHandle handle = m_features.Create(std::move(feature));
			if (!handle)
			{
				CompleteBool(p_result, false);
				return;
			}
			GeometryResult result;
			result.ok = true;
			result.feature = handle;
			if (Feature* const created = m_features.Find(handle))
			{
				FeatureParameters::FeatureSnapshot snapshot
					= FeatureParameters::CaptureSnapshot(*created);
				snapshot.revision = ++m_snapshotRevision;
				result.parameterSnapshot = std::make_shared<const FeatureParameters::FeatureSnapshot>(
					std::move(snapshot));
			}
			CompleteResult(p_result, std::move(result));
		}
		catch (...)
		{
			Fail(p_result, std::current_exception());
		}
	}

	void GeometryDriver::DestroyFeature(
		FeatureHandle p_feature, GeometryResultHandle p_result)
	{
		try
		{
			CompleteBool(p_result, m_features.Destroy(p_feature));
		}
		catch (...)
		{
			Fail(p_result, std::current_exception());
		}
	}

	void GeometryDriver::GetFeatureFloat(
		FeatureHandle p_feature, uint32_t p_property, GeometryResultHandle p_result)
	{
		Feature* const feature = ResolveFeature(p_feature, p_result);
		if (feature == nullptr)
		{
			return;
		}
		try
		{
			float value = 0.0f;
			if (!FeatureParameters::GetFloat(*feature, p_property, value))
			{
				UnknownFeatureProperty(p_property);
			}
			GeometryResult result;
			result.ok = true;
			result.value = value;
			CompleteResult(p_result, std::move(result));
		}
		catch (...)
		{
			Fail(p_result, std::current_exception());
		}
	}

	void GeometryDriver::SetFeatureFloat(
		FeatureHandle p_feature, uint32_t p_property, double p_value,
		GeometryResultHandle p_result)
	{
		Feature* const feature = ResolveFeature(p_feature, p_result);
		if (feature == nullptr)
		{
			return;
		}
		try
		{
			if (!FeatureParameters::SetFloat(
				*feature, p_property, static_cast<float>(p_value)))
			{
				UnknownFeatureProperty(p_property);
			}
			PublishFeatureSnapshot(p_feature);
			CompleteBool(p_result, true);
		}
		catch (...)
		{
			PublishFeatureSnapshot(p_feature);
			Fail(p_result, std::current_exception());
		}
	}

	void GeometryDriver::GetFeatureDouble(
		FeatureHandle p_feature, uint32_t p_property, GeometryResultHandle p_result)
	{
		Feature* const feature = ResolveFeature(p_feature, p_result);
		if (feature == nullptr)
		{
			return;
		}
		try
		{
			double value = 0.0;
			if (!FeatureParameters::GetDouble(*feature, p_property, value))
			{
				UnknownFeatureProperty(p_property);
			}
			GeometryResult result;
			result.ok = true;
			result.value = value;
			CompleteResult(p_result, std::move(result));
		}
		catch (...)
		{
			Fail(p_result, std::current_exception());
		}
	}

	void GeometryDriver::SetFeatureDouble(
		FeatureHandle p_feature, uint32_t p_property, double p_value,
		GeometryResultHandle p_result)
	{
		Feature* const feature = ResolveFeature(p_feature, p_result);
		if (feature == nullptr)
		{
			return;
		}
		try
		{
			if (!FeatureParameters::SetDouble(*feature, p_property, p_value))
			{
				UnknownFeatureProperty(p_property);
			}
			PublishFeatureSnapshot(p_feature);
			CompleteBool(p_result, true);
		}
		catch (...)
		{
			PublishFeatureSnapshot(p_feature);
			Fail(p_result, std::current_exception());
		}
	}

	void GeometryDriver::GetFeatureInt(
		FeatureHandle p_feature, uint32_t p_property, GeometryResultHandle p_result)
	{
		Feature* const feature = ResolveFeature(p_feature, p_result);
		if (feature == nullptr)
		{
			return;
		}
		try
		{
			int value = 0;
			if (!FeatureParameters::GetInt(*feature, p_property, value))
			{
				UnknownFeatureProperty(p_property);
			}
			GeometryResult result;
			result.ok = true;
			result.value = static_cast<double>(value);
			CompleteResult(p_result, std::move(result));
		}
		catch (...)
		{
			Fail(p_result, std::current_exception());
		}
	}

	void GeometryDriver::SetFeatureInt(
		FeatureHandle p_feature, uint32_t p_property, int32_t p_value,
		GeometryResultHandle p_result)
	{
		Feature* const feature = ResolveFeature(p_feature, p_result);
		if (feature == nullptr)
		{
			return;
		}
		try
		{
			if (!FeatureParameters::SetInt(
				*feature, p_property, static_cast<int>(p_value)))
			{
				UnknownFeatureProperty(p_property);
			}
			PublishFeatureSnapshot(p_feature);
			CompleteBool(p_result, true);
		}
		catch (...)
		{
			PublishFeatureSnapshot(p_feature);
			Fail(p_result, std::current_exception());
		}
	}

	void GeometryDriver::GetFeatureBool(
		FeatureHandle p_feature, uint32_t p_property, GeometryResultHandle p_result)
	{
		Feature* const feature = ResolveFeature(p_feature, p_result);
		if (feature == nullptr)
		{
			return;
		}
		try
		{
			bool value = false;
			if (!FeatureParameters::GetBool(*feature, p_property, value))
			{
				UnknownFeatureProperty(p_property);
			}
			GeometryResult result;
			result.ok = true;
			result.value = value ? 1.0 : 0.0;
			CompleteResult(p_result, std::move(result));
		}
		catch (...)
		{
			Fail(p_result, std::current_exception());
		}
	}

	void GeometryDriver::SetFeatureBool(
		FeatureHandle p_feature, uint32_t p_property, bool p_value,
		GeometryResultHandle p_result)
	{
		Feature* const feature = ResolveFeature(p_feature, p_result);
		if (feature == nullptr)
		{
			return;
		}
		try
		{
			if (!FeatureParameters::SetBool(*feature, p_property, p_value))
			{
				UnknownFeatureProperty(p_property);
			}
			PublishFeatureSnapshot(p_feature);
			CompleteBool(p_result, true);
		}
		catch (...)
		{
			PublishFeatureSnapshot(p_feature);
			Fail(p_result, std::current_exception());
		}
	}

	void GeometryDriver::GetFeatureVector(
		FeatureHandle p_feature, uint32_t p_property, GeometryResultHandle p_result)
	{
		Feature* const feature = ResolveFeature(p_feature, p_result);
		if (feature == nullptr)
		{
			return;
		}
		try
		{
			Maths::FVector3 value;
			if (!FeatureParameters::GetVector(*feature, p_property, value))
			{
				UnknownFeatureProperty(p_property);
			}
			GeometryResult result;
			result.ok = true;
			result.hasPoint = true;
			result.point = value;
			CompleteResult(p_result, std::move(result));
		}
		catch (...)
		{
			Fail(p_result, std::current_exception());
		}
	}

	void GeometryDriver::SetFeatureVector(
		FeatureHandle p_feature, uint32_t p_property, Maths::FVector3 p_value,
		GeometryResultHandle p_result)
	{
		Feature* const feature = ResolveFeature(p_feature, p_result);
		if (feature == nullptr)
		{
			return;
		}
		try
		{
			if (!FeatureParameters::SetVector(*feature, p_property, p_value))
			{
				UnknownFeatureProperty(p_property);
			}
			PublishFeatureSnapshot(p_feature);
			CompleteBool(p_result, true);
		}
		catch (...)
		{
			PublishFeatureSnapshot(p_feature);
			Fail(p_result, std::current_exception());
		}
	}

	void GeometryDriver::GetFeatureVec(
		FeatureHandle p_feature, uint32_t p_property, GeometryResultHandle p_result)
	{
		Feature* const feature = ResolveFeature(p_feature, p_result);
		if (feature == nullptr)
		{
			return;
		}
		try
		{
			Maths::FVector3 direction;
			if (!FeatureParameters::GetVec(*feature, p_property, direction))
			{
				UnknownFeatureProperty(p_property);
			}
			GeometryResult result;
			result.ok = true;
			result.hasDirection = true;
			result.direction = direction;
			CompleteResult(p_result, std::move(result));
		}
		catch (...)
		{
			Fail(p_result, std::current_exception());
		}
	}

	void GeometryDriver::SetFeatureVec(
		FeatureHandle p_feature, uint32_t p_property, Maths::FVector3 p_direction,
		GeometryResultHandle p_result)
	{
		Feature* const feature = ResolveFeature(p_feature, p_result);
		if (feature == nullptr)
		{
			return;
		}
		try
		{
			if (!FeatureParameters::SetVec(*feature, p_property, p_direction))
			{
				UnknownFeatureProperty(p_property);
			}
			PublishFeatureSnapshot(p_feature);
			CompleteBool(p_result, true);
		}
		catch (...)
		{
			PublishFeatureSnapshot(p_feature);
			Fail(p_result, std::current_exception());
		}
	}

	void GeometryDriver::GetFeatureAxis(
		FeatureHandle p_feature, uint32_t p_property, GeometryResultHandle p_result)
	{
		Feature* const feature = ResolveFeature(p_feature, p_result);
		if (feature == nullptr)
		{
			return;
		}
		try
		{
			Maths::FVector3 origin;
			Maths::FVector3 direction;
			if (!FeatureParameters::GetAxis(*feature, p_property, origin, direction))
			{
				UnknownFeatureProperty(p_property);
			}
			GeometryResult result;
			result.ok = true;
			result.hasPoint = true;
			result.point = origin;
			result.hasDirection = true;
			result.direction = direction;
			CompleteResult(p_result, std::move(result));
		}
		catch (...)
		{
			Fail(p_result, std::current_exception());
		}
	}

	void GeometryDriver::SetFeatureAxis(
		FeatureHandle p_feature,
		uint32_t p_property,
		Maths::FVector3 p_origin,
		Maths::FVector3 p_direction,
		GeometryResultHandle p_result)
	{
		Feature* const feature = ResolveFeature(p_feature, p_result);
		if (feature == nullptr)
		{
			return;
		}
		try
		{
			if (!FeatureParameters::SetAxis(*feature, p_property, p_origin, p_direction))
			{
				UnknownFeatureProperty(p_property);
			}
			PublishFeatureSnapshot(p_feature);
			CompleteBool(p_result, true);
		}
		catch (...)
		{
			PublishFeatureSnapshot(p_feature);
			Fail(p_result, std::current_exception());
		}
	}

	void GeometryDriver::GetFeaturePlane(
		FeatureHandle p_feature, uint32_t p_property, GeometryResultHandle p_result)
	{
		Feature* const feature = ResolveFeature(p_feature, p_result);
		if (feature == nullptr)
		{
			return;
		}
		try
		{
			Maths::FVector3 origin;
			Maths::FVector3 normal;
			if (!FeatureParameters::GetPlane(*feature, p_property, origin, normal))
			{
				UnknownFeatureProperty(p_property);
			}
			GeometryResult result;
			result.ok = true;
			result.hasPoint = true;
			result.point = origin;
			result.hasDirection = true;
			result.direction = normal;
			CompleteResult(p_result, std::move(result));
		}
		catch (...)
		{
			Fail(p_result, std::current_exception());
		}
	}

	void GeometryDriver::SetFeaturePlane(
		FeatureHandle p_feature,
		uint32_t p_property,
		Maths::FVector3 p_origin,
		Maths::FVector3 p_normal,
		GeometryResultHandle p_result)
	{
		Feature* const feature = ResolveFeature(p_feature, p_result);
		if (feature == nullptr)
		{
			return;
		}
		try
		{
			if (!FeatureParameters::SetPlane(*feature, p_property, p_origin, p_normal))
			{
				UnknownFeatureProperty(p_property);
			}
			PublishFeatureSnapshot(p_feature);
			CompleteBool(p_result, true);
		}
		catch (...)
		{
			PublishFeatureSnapshot(p_feature);
			Fail(p_result, std::current_exception());
		}
	}

	void GeometryDriver::GetFeatureLink(
		FeatureHandle p_feature, uint32_t p_property, GeometryResultHandle p_result)
	{
		Feature* const feature = ResolveFeature(p_feature, p_result);
		if (feature == nullptr)
		{
			return;
		}
		try
		{
			Feature* linked = nullptr;
			if (!FeatureParameters::GetLink(*feature, p_property, linked))
			{
				UnknownFeatureProperty(p_property);
			}
			GeometryResult result;
			result.ok = true;
			if (linked != nullptr)
			{
				result.feature = linked->GetGeometryHandle();
			}
			CompleteResult(p_result, std::move(result));
		}
		catch (...)
		{
			Fail(p_result, std::current_exception());
		}
	}

	void GeometryDriver::SetFeatureLink(
		FeatureHandle p_feature,
		uint32_t p_property,
		FeatureHandle p_linked,
		GeometryResultHandle p_result)
	{
		Feature* const feature = ResolveFeature(p_feature, p_result);
		if (feature == nullptr)
		{
			return;
		}
		try
		{
			Feature* linked = nullptr;
			if (p_linked)
			{
				linked = m_features.Find(p_linked);
				if (linked == nullptr)
				{
					PublishFeatureSnapshot(p_feature);
					Fail(p_result, std::make_exception_ptr(std::runtime_error(
						"geometry command used an invalid linked feature handle")));
					return;
				}
			}
			if (!FeatureParameters::SetLink(*feature, p_property, linked))
			{
				UnknownFeatureProperty(p_property);
			}
			PublishFeatureSnapshot(p_feature);
			CompleteBool(p_result, true);
		}
		catch (...)
		{
			PublishFeatureSnapshot(p_feature);
			Fail(p_result, std::current_exception());
		}
	}

	void GeometryDriver::GetFeatureLinks(
		FeatureHandle p_feature, uint32_t p_property, GeometryResultHandle p_result)
	{
		Feature* const feature = ResolveFeature(p_feature, p_result);
		if (feature == nullptr)
		{
			return;
		}
		try
		{
			std::vector<Feature*> linked;
			if (!FeatureParameters::GetLinks(*feature, p_property, linked))
			{
				UnknownFeatureProperty(p_property);
			}
			GeometryResult result;
			result.ok = true;
			result.features.reserve(linked.size());
			for (Feature* entry : linked)
			{
				result.features.push_back(
					entry != nullptr ? entry->GetGeometryHandle() : FeatureHandle{});
			}
			CompleteResult(p_result, std::move(result));
		}
		catch (...)
		{
			Fail(p_result, std::current_exception());
		}
	}

	void GeometryDriver::SetFeatureLinks(
		FeatureHandle p_feature,
		uint32_t p_property,
		std::vector<FeatureHandle> p_linked,
		GeometryResultHandle p_result)
	{
		Feature* const feature = ResolveFeature(p_feature, p_result);
		if (feature == nullptr)
		{
			return;
		}
		try
		{
			std::vector<Feature*> linked;
			linked.reserve(p_linked.size());
			for (FeatureHandle handle : p_linked)
			{
				if (!handle)
				{
					linked.push_back(nullptr);
					continue;
				}
				Feature* entry = m_features.Find(handle);
				if (entry == nullptr)
				{
					PublishFeatureSnapshot(p_feature);
					Fail(p_result, std::make_exception_ptr(std::runtime_error(
						"geometry command used an invalid linked feature handle")));
					return;
				}
				linked.push_back(entry);
			}
			if (!FeatureParameters::SetLinks(*feature, p_property, linked))
			{
				UnknownFeatureProperty(p_property);
			}
			PublishFeatureSnapshot(p_feature);
			CompleteBool(p_result, true);
		}
		catch (...)
		{
			PublishFeatureSnapshot(p_feature);
			Fail(p_result, std::current_exception());
		}
	}

	void GeometryDriver::GetFeatureSubValues(
		FeatureHandle p_feature, GeometryResultHandle p_result)
	{
		Feature* const feature = ResolveFeature(p_feature, p_result);
		if (feature == nullptr)
		{
			return;
		}
		try
		{
			GeometryResult result;
			result.ok = true;
			FeatureParameters::GetSubValues(*feature, result.strings);
			CompleteResult(p_result, std::move(result));
		}
		catch (...)
		{
			Fail(p_result, std::current_exception());
		}
	}

	void GeometryDriver::SetFeatureSubValues(
		FeatureHandle p_feature, std::vector<std::string> p_values,
		GeometryResultHandle p_result)
	{
		Feature* const feature = ResolveFeature(p_feature, p_result);
		if (feature == nullptr)
		{
			return;
		}
		try
		{
			FeatureParameters::SetSubValues(*feature, p_values);
			PublishFeatureSnapshot(p_feature);
			CompleteBool(p_result, true);
		}
		catch (...)
		{
			PublishFeatureSnapshot(p_feature);
			Fail(p_result, std::current_exception());
		}
	}

	void GeometryDriver::GetFeatureReferenceNames(
		FeatureHandle p_feature, GeometryResultHandle p_result)
	{
		Feature* const feature = ResolveFeature(p_feature, p_result);
		if (feature == nullptr)
		{
			return;
		}
		try
		{
			GeometryResult result;
			result.ok = true;
			FeatureParameters::GetReferenceNames(*feature, result.stringLists);
			CompleteResult(p_result, std::move(result));
		}
		catch (...)
		{
			Fail(p_result, std::current_exception());
		}
	}

	void GeometryDriver::SetFeatureReferenceNames(
		FeatureHandle p_feature,
		std::vector<std::vector<std::string>> p_names,
		GeometryResultHandle p_result)
	{
		Feature* const feature = ResolveFeature(p_feature, p_result);
		if (feature == nullptr)
		{
			return;
		}
		try
		{
			FeatureParameters::SetReferenceNames(*feature, p_names);
			PublishFeatureSnapshot(p_feature);
			CompleteBool(p_result, true);
		}
		catch (...)
		{
			PublishFeatureSnapshot(p_feature);
			Fail(p_result, std::current_exception());
		}
	}

	void GeometryDriver::GetFeatureText(
		FeatureHandle p_feature, uint32_t p_property, GeometryResultHandle p_result)
	{
		Feature* const feature = ResolveFeature(p_feature, p_result);
		if (feature == nullptr)
		{
			return;
		}
		try
		{
			std::string value;
			if (!FeatureParameters::GetText(*feature, p_property, value))
			{
				UnknownFeatureProperty(p_property);
			}
			GeometryResult result;
			result.ok = true;
			result.hasText = true;
			result.text = std::move(value);
			CompleteResult(p_result, std::move(result));
		}
		catch (...)
		{
			Fail(p_result, std::current_exception());
		}
	}

	void GeometryDriver::SetFeatureText(
		FeatureHandle p_feature, uint32_t p_property, std::string p_value,
		GeometryResultHandle p_result)
	{
		Feature* const feature = ResolveFeature(p_feature, p_result);
		if (feature == nullptr)
		{
			return;
		}
		try
		{
			if (!FeatureParameters::SetText(*feature, p_property, p_value))
			{
				UnknownFeatureProperty(p_property);
			}
			PublishFeatureSnapshot(p_feature);
			CompleteBool(p_result, true);
		}
		catch (...)
		{
			PublishFeatureSnapshot(p_feature);
			Fail(p_result, std::current_exception());
		}
	}

	void GeometryDriver::GetFeatureStrings(
		FeatureHandle p_feature, uint32_t p_property, GeometryResultHandle p_result)
	{
		Feature* const feature = ResolveFeature(p_feature, p_result);
		if (feature == nullptr)
		{
			return;
		}
		try
		{
			std::vector<std::string> value;
			if (!FeatureParameters::GetStrings(*feature, p_property, value))
			{
				UnknownFeatureProperty(p_property);
			}
			GeometryResult result;
			result.ok = true;
			result.strings = std::move(value);
			CompleteResult(p_result, std::move(result));
		}
		catch (...)
		{
			Fail(p_result, std::current_exception());
		}
	}

	void GeometryDriver::SetFeatureStrings(
		FeatureHandle p_feature, uint32_t p_property, std::vector<std::string> p_value,
		GeometryResultHandle p_result)
	{
		Feature* const feature = ResolveFeature(p_feature, p_result);
		if (feature == nullptr)
		{
			return;
		}
		try
		{
			if (!FeatureParameters::SetStrings(*feature, p_property, p_value))
			{
				UnknownFeatureProperty(p_property);
			}
			PublishFeatureSnapshot(p_feature);
			CompleteBool(p_result, true);
		}
		catch (...)
		{
			PublishFeatureSnapshot(p_feature);
			Fail(p_result, std::current_exception());
		}
	}

	void GeometryDriver::GetFeatureShape(
		FeatureHandle p_feature, GeometryResultHandle p_result)
	{
		Feature* const feature = ResolveFeature(p_feature, p_result);
		if (feature == nullptr)
		{
			return;
		}
		try
		{
			GeometryResult result;
			result.ok = true;
			const Part::TopoShape& shape = feature->GetTopoShape();
			result.hasShape = !shape.isNull();
			result.shape = shape;
			CompleteResult(p_result, std::move(result));
		}
		catch (...)
		{
			Fail(p_result, std::current_exception());
		}
	}

	void GeometryDriver::GetFeatureToolShape(
		FeatureHandle p_feature, GeometryResultHandle p_result)
	{
		Feature* const feature = ResolveFeature(p_feature, p_result);
		if (feature == nullptr)
		{
			return;
		}
		try
		{
			GeometryResult result;
			result.ok = true;
			result.shape = feature->getToolShape();
			result.hasShape = !result.shape.isNull();
			CompleteResult(p_result, std::move(result));
		}
		catch (...)
		{
			Fail(p_result, std::current_exception());
		}
	}

	void GeometryDriver::GetFeaturePreviewShape(
		FeatureHandle p_feature, GeometryResultHandle p_result)
	{
		Feature* const feature = ResolveFeature(p_feature, p_result);
		if (feature == nullptr)
		{
			return;
		}
		try
		{
			GeometryResult result;
			result.ok = true;
			result.shape = feature->getPreviewShape();
			result.hasShape = !result.shape.isNull();
			CompleteResult(p_result, std::move(result));
		}
		catch (...)
		{
			Fail(p_result, std::current_exception());
		}
	}

	void GeometryDriver::QueryFeatureDependencies(
		FeatureHandle p_feature, GeometryResultHandle p_result)
	{
		Feature* const feature = ResolveFeature(p_feature, p_result);
		if (feature == nullptr)
		{
			return;
		}
		try
		{
			std::vector<Feature*> dependencies;
			CollectFeatureDependencies(*feature, dependencies);
			GeometryResult result;
			result.ok = true;
			result.features.reserve(dependencies.size());
			for (Feature* dependency : dependencies)
			{
				result.features.push_back(dependency->GetGeometryHandle());
			}
			CompleteResult(p_result, std::move(result));
		}
		catch (...)
		{
			Fail(p_result, std::current_exception());
		}
	}

	void GeometryDriver::QueryDependentFeatures(
		FeatureHandle p_origin,
		std::vector<FeatureHandle> p_candidates,
		GeometryResultHandle p_result)
	{
		Feature* const origin = ResolveFeature(p_origin, p_result);
		if (origin == nullptr)
		{
			return;
		}
		try
		{
			GeometryResult result;
			result.ok = true;
			for (FeatureHandle handle : p_candidates)
			{
				if (!handle || handle == p_origin)
				{
					continue;
				}
				Feature* const candidate = m_features.Find(handle);
				if (candidate != nullptr && DependsOnFeature(origin, candidate))
				{
					result.features.push_back(handle);
				}
			}
			CompleteResult(p_result, std::move(result));
		}
		catch (...)
		{
			Fail(p_result, std::current_exception());
		}
	}

	void GeometryDriver::ResolveFeatureSubShape(
		FeatureHandle p_feature, std::string p_reference, GeometryResultHandle p_result)
	{
		Feature* const feature = ResolveFeature(p_feature, p_result);
		if (feature == nullptr)
		{
			return;
		}
		try
		{
			std::vector<std::string> names;
			GeometryResult result;
			result.ok = true;
			result.shape = ResolveSubShapeRef(
				*feature, p_reference, names, std::string{});
			result.hasShape = !result.shape.isNull();
			CompleteResult(p_result, std::move(result));
		}
		catch (...)
		{
			Fail(p_result, std::current_exception());
		}
	}

	void GeometryDriver::QueryFeatureReference(
		FeatureHandle p_feature, std::string p_reference, int32_t p_kind,
		GeometryResultHandle p_result)
	{
		Feature* const feature = ResolveFeature(p_feature, p_result);
		if (feature == nullptr)
		{
			return;
		}
		RunQuery(m_results, p_result,
			[feature, reference = std::move(p_reference), p_kind]() {
				std::vector<std::string> names;
				Part::TopoShape shape = ResolveSubShapeRef(
					*feature, reference, names, std::string{});
				if (shape.isNull())
				{
					GeometryResult result;
					result.ok = false;
					return result;
				}
				switch (static_cast<SubShapeQueryKind>(p_kind))
				{
				case SubShapeQueryKind::Shape:
				{
					GeometryResult result;
					result.ok = true;
					result.hasShape = true;
					result.shape = std::move(shape);
					return result;
				}
				case SubShapeQueryKind::Exists:
				{
					GeometryResult result;
					result.ok = true;
					return result;
				}
				case SubShapeQueryKind::FacePlane:
					return QueryFacePlaneInline(shape.getShape());
				case SubShapeQueryKind::FaceNormal:
					return QueryFaceNormalInline(shape.getShape());
				case SubShapeQueryKind::CurveAxis:
					return QueryCurveAxisInline(shape.getShape());
				}
				GeometryResult result;
				result.ok = false;
				return result;
			});
	}

	void GeometryDriver::SetFeatureShape(
		FeatureHandle p_feature, Part::TopoShape p_shape, GeometryResultHandle p_result)
	{
		Feature* const feature = ResolveFeature(p_feature, p_result);
		if (feature == nullptr)
		{
			return;
		}
		try
		{
			feature->setTopoShape(std::move(p_shape));
			PublishFeatureSnapshot(p_feature);
			CompleteBool(p_result, true);
		}
		catch (...)
		{
			PublishFeatureSnapshot(p_feature);
			Fail(p_result, std::current_exception());
		}
	}

	void GeometryDriver::SetSketchResult(
		FeatureHandle p_feature,
		Part::TopoShape p_shape,
		Part::TopoShape p_profileShape,
		GeometryResultHandle p_result)
	{
		Feature* const feature = ResolveFeature(p_feature, p_result);
		if (feature == nullptr)
		{
			return;
		}
		try
		{
			auto* const sketch = dynamic_cast<SketcherFeature*>(feature);
			if (sketch == nullptr)
			{
				PublishFeatureSnapshot(p_feature);
				CompleteBool(p_result, false);
				return;
			}
			sketch->setTopoShape(std::move(p_shape));
			sketch->SetProfileShape(std::move(p_profileShape));
			PublishFeatureSnapshot(p_feature);
			CompleteBool(p_result, true);
		}
		catch (...)
		{
			PublishFeatureSnapshot(p_feature);
			Fail(p_result, std::current_exception());
		}
	}

	void GeometryDriver::SetFeatureTransform(
		FeatureHandle p_feature,
		Base::Matrix4D p_localMatrix,
		Maths::FVector3 p_localPosition,
		Maths::FVector3 p_worldPosition,
		Maths::FVector3 p_worldForward,
		Maths::FVector3 p_worldRight,
		Maths::FVector3 p_worldUp)
	{
		Feature* const feature = m_features.Find(p_feature);
		if (feature == nullptr)
		{
			return;
		}
		FeatureTransform& transform = feature->transform;
		transform.SetLocalMatrix(Maths::FMatrix4(
			static_cast<float>(p_localMatrix[0][0]),
			static_cast<float>(p_localMatrix[0][1]),
			static_cast<float>(p_localMatrix[0][2]),
			static_cast<float>(p_localMatrix[0][3]),
			static_cast<float>(p_localMatrix[1][0]),
			static_cast<float>(p_localMatrix[1][1]),
			static_cast<float>(p_localMatrix[1][2]),
			static_cast<float>(p_localMatrix[1][3]),
			static_cast<float>(p_localMatrix[2][0]),
			static_cast<float>(p_localMatrix[2][1]),
			static_cast<float>(p_localMatrix[2][2]),
			static_cast<float>(p_localMatrix[2][3]),
			static_cast<float>(p_localMatrix[3][0]),
			static_cast<float>(p_localMatrix[3][1]),
			static_cast<float>(p_localMatrix[3][2]),
			static_cast<float>(p_localMatrix[3][3])));
		transform.SetLocalPosition(p_localPosition);
		transform.SetWorldPose(
			p_worldPosition, p_worldForward, p_worldRight, p_worldUp);
	}

	void GeometryDriver::SetExtrudeUpToFaceTarget(
		FeatureHandle p_feature,
		FeatureHandle p_target,
		std::string p_reference,
		std::vector<std::string> p_names,
		GeometryResultHandle p_result)
	{
		Feature* const feature = ResolveFeature(p_feature, p_result);
		if (feature == nullptr)
		{
			return;
		}
		try
		{
			Feature* target = nullptr;
			if (p_target)
			{
				target = m_features.Find(p_target);
				if (target == nullptr)
				{
					PublishFeatureSnapshot(p_feature);
					Fail(p_result, std::make_exception_ptr(std::runtime_error(
						"geometry command used an invalid linked feature handle")));
					return;
				}
			}
			auto* const extrude = dynamic_cast<ExtrudeFeature*>(feature);
			if (extrude != nullptr)
			{
				extrude->upToFaceFeature = target;
				extrude->upToFaceRef = std::move(p_reference);
				extrude->upToFaceNames = std::move(p_names);
				// The snapshot belongs to the reference it was taken from; the next execute
				// resolves the new one (or falls back to the length when there is none).
				extrude->upToFace = Part::TopoShape();
			}
			PublishFeatureSnapshot(p_feature);
			CompleteBool(p_result, true);
		}
		catch (...)
		{
			PublishFeatureSnapshot(p_feature);
			Fail(p_result, std::current_exception());
		}
	}

	void GeometryDriver::ApplyExtrudeUpToFace(
		FeatureHandle p_feature,
		Part::TopoShape p_picked,
		FeatureHandle p_target,
		std::string p_reference,
		GeometryResultHandle p_result)
	{
		Feature* const feature = ResolveFeature(p_feature, p_result);
		if (feature == nullptr)
		{
			return;
		}
		try
		{
			auto* const extrude = dynamic_cast<ExtrudeFeature*>(feature);
			if (extrude == nullptr)
			{
				PublishFeatureSnapshot(p_feature);
				CompleteBool(p_result, false);
				return;
			}
			Feature* target = nullptr;
			if (p_target)
			{
				target = m_features.Find(p_target);
				if (target == nullptr)
				{
					PublishFeatureSnapshot(p_feature);
					Fail(p_result, std::make_exception_ptr(std::runtime_error(
						"geometry command used an invalid linked feature handle")));
					return;
				}
			}
			if (p_reference.empty())
			{
				extrude->upToFaceFeature = nullptr;
				extrude->upToFaceRef.clear();
				extrude->upToFaceNames.clear();
				extrude->upToFace = Part::TopoShape();
				PublishFeatureSnapshot(p_feature);
				CompleteBool(p_result, true);
				return;
			}
			extrude->setUpToFaceReference(p_picked, target, p_reference);
			PublishFeatureSnapshot(p_feature);
			CompleteBool(p_result, true);
		}
		catch (...)
		{
			PublishFeatureSnapshot(p_feature);
			Fail(p_result, std::current_exception());
		}
	}

	void GeometryDriver::MirrorApplyPlaneFromFace(
		FeatureHandle p_feature,
		Part::TopoShape p_face,
		GeometryResultHandle p_result)
	{
		Feature* const feature = ResolveFeature(p_feature, p_result);
		if (feature == nullptr)
		{
			return;
		}
		try
		{
			auto* const mirror = dynamic_cast<MirrorFeature*>(feature);
			const bool ok = mirror != nullptr && mirror->applyPlaneFromFace(p_face);
			PublishFeatureSnapshot(p_feature);
			CompleteBool(p_result, ok);
		}
		catch (...)
		{
			PublishFeatureSnapshot(p_feature);
			Fail(p_result, std::current_exception());
		}
	}

	void GeometryDriver::MirrorApplyPlaneFromReference(
		FeatureHandle p_feature, FeatureHandle p_base, std::string p_reference,
		GeometryResultHandle p_result)
	{
		Feature* const feature = ResolveFeature(p_feature, p_result);
		if (feature == nullptr)
		{
			return;
		}
		Feature* const base = m_features.Find(p_base);
		if (base == nullptr)
		{
			PublishFeatureSnapshot(p_feature);
			Fail(p_result, std::make_exception_ptr(std::runtime_error(
				"geometry command used an invalid linked feature handle")));
			return;
		}
		try
		{
			std::vector<std::string> names;
			Part::TopoShape face = ResolveSubShapeRef(
				*base, p_reference, names, std::string{});
			auto* const mirror = dynamic_cast<MirrorFeature*>(feature);
			const bool ok = mirror != nullptr && !face.isNull()
				&& mirror->applyPlaneFromFace(face);
			PublishFeatureSnapshot(p_feature);
			CompleteBool(p_result, ok);
		}
		catch (...)
		{
			PublishFeatureSnapshot(p_feature);
			Fail(p_result, std::current_exception());
		}
	}

	void GeometryDriver::ExecuteFeature(FeatureHandle p_feature, GeometryResultHandle p_result)
	{
		Feature* const feature = ResolveFeature(p_feature, p_result);
		if (feature == nullptr)
		{
			return;
		}
		try
		{
			const bool ok = feature->execute();
			PublishFeatureSnapshot(p_feature);
			CompleteBool(p_result, ok);
		}
		catch (...)
		{
			PublishFeatureSnapshot(p_feature);
			Fail(p_result, std::current_exception());
		}
	}

	void GeometryDriver::ExecuteFeaturePreview(
		FeatureHandle p_feature, GeometryResultHandle p_result)
	{
		Feature* const feature = ResolveFeature(p_feature, p_result);
		if (feature == nullptr)
		{
			return;
		}
		try
		{
			if (!feature->execute())
			{
				PublishFeatureSnapshot(p_feature);
				CompleteBool(p_result, false);
				return;
			}
			PublishFeatureSnapshot(p_feature);
			GeometryResult result;
			result.ok = true;
			result.shape = feature->getPreviewShape();
			result.hasShape = !result.shape.isNull();
			CompleteResult(p_result, std::move(result));
		}
		catch (...)
		{
			PublishFeatureSnapshot(p_feature);
			Fail(p_result, std::current_exception());
		}
	}

	void GeometryDriver::RefineFeature(FeatureHandle p_feature, GeometryResultHandle p_result)
	{
		Feature* const feature = ResolveFeature(p_feature, p_result);
		if (feature == nullptr)
		{
			return;
		}
		try
		{
			// Runs the refine body directly on this thread (Feature::refineResultShape checks
			// IsGeometryThread() and does not send another command back to the queue).
			feature->refineResultShape();
			CompleteBool(p_result, true);
		}
		catch (...)
		{
			Fail(p_result, std::current_exception());
		}
	}

	void GeometryDriver::CommitFeature(
		FeatureHandle p_feature, uint64_t p_entityTag, uint64_t p_generation,
		GeometryResultHandle p_result)
	{
		Feature* const feature = ResolveFeature(p_feature, p_result);
		if (feature == nullptr)
		{
			return;
		}
		try
		{
			feature->MarkShapeChanged();
			NotifyFeatureCommit(
				p_feature, p_entityTag, p_generation,
				feature->GetTopoShape().getShape());
			CompleteBool(p_result, true);
		}
		catch (...)
		{
			Fail(p_result, std::current_exception());
		}
	}

	void GeometryDriver::ExecuteRefineCommitFeature(
		FeatureHandle p_feature, uint64_t p_entityTag, uint64_t p_generation,
		GeometryResultHandle p_result)
	{
		Feature* const feature = ResolveFeature(p_feature, p_result);
		if (feature == nullptr)
		{
			return;
		}
		try
		{
			if (!feature->execute())
			{
				PublishFeatureSnapshot(p_feature);
				CompleteBool(p_result, false);
				return;
			}
			feature->refineResultShape();
			feature->MarkShapeChanged();
			NotifyFeatureCommit(
				p_feature, p_entityTag, p_generation,
				feature->GetTopoShape().getShape());
			PublishFeatureSnapshot(p_feature);
			CompleteBool(p_result, true);
		}
		catch (...)
		{
			PublishFeatureSnapshot(p_feature);
			Fail(p_result, std::current_exception());
		}
	}

	void GeometryDriver::MakeDoneFeature(
		FeatureHandle p_feature, uint64_t p_entityTag, uint64_t p_generation,
		GeometryResultHandle p_result)
	{
		Feature* const feature = ResolveFeature(p_feature, p_result);
		if (feature == nullptr)
		{
			return;
		}
		try
		{
			feature->refineResultShape();
			feature->MarkShapeChanged();
			NotifyFeatureCommit(
				p_feature, p_entityTag, p_generation,
				feature->GetTopoShape().getShape());
			PublishFeatureSnapshot(p_feature);
			CompleteBool(p_result, true);
		}
		catch (...)
		{
			PublishFeatureSnapshot(p_feature);
			Fail(p_result, std::current_exception());
		}
	}

	void GeometryDriver::RecomputeFeature(
		FeatureHandle p_feature,
		uint64_t p_generation,
		int32_t p_execute,
		std::vector<FeatureHandle> p_candidates)
	{
		// Every candidate the editor marked pending must see one snapshot notification, even
		// when the root fails before the rebuild reaches them; otherwise that feature would
		// keep falling back to synchronous reads for the rest of the session.
		const auto publishCandidates = [this, p_feature, &p_candidates]() {
			for (FeatureHandle handle : p_candidates)
			{
				if (!handle || handle == p_feature)
				{
					continue;
				}
				if (m_features.Find(handle) != nullptr)
				{
					PublishFeatureSnapshot(handle);
				}
			}
		};
		Feature* const root = m_features.Find(p_feature);
		if (root == nullptr)
		{
			CORE_ERROR("[Geometry] recompute used an invalid feature handle");
			publishCandidates();
			return;
		}
		try
		{
			if (p_execute != 0 && !root->execute())
			{
				PublishFeatureSnapshot(p_feature);
				publishCandidates();
				CORE_ERROR(
					"[Geometry] {0} could not be rebuilt", root->GetName());
				return;
			}
			root->refineResultShape();
			root->MarkShapeChanged();
			NotifyFeatureCommit(
				p_feature, 0, p_generation, root->GetTopoShape().getShape());
			PublishFeatureSnapshot(p_feature);
		}
		catch (const Base::Exception& e)
		{
			PublishFeatureSnapshot(p_feature);
			publishCandidates();
			CORE_ERROR("[Geometry] {0}: {1}", root->GetName(), e.what());
			return;
		}
		catch (Standard_Failure& e)
		{
			PublishFeatureSnapshot(p_feature);
			publishCandidates();
			CORE_ERROR(
				"[Geometry] {0}: {1}", root->GetName(), e.GetMessageString());
			return;
		}
		catch (const std::exception& e)
		{
			PublishFeatureSnapshot(p_feature);
			publishCandidates();
			CORE_ERROR("[Geometry] {0}: {1}", root->GetName(), e.what());
			return;
		}
		catch (...)
		{
			PublishFeatureSnapshot(p_feature);
			publishCandidates();
			CORE_ERROR("[Geometry] {0}: recompute failed", root->GetName());
			return;
		}
		for (FeatureHandle handle : p_candidates)
		{
			if (!handle || handle == p_feature)
			{
				continue;
			}
			Feature* const dependent = m_features.Find(handle);
			if (dependent == nullptr)
			{
				continue;
			}
			if (!DependsOnFeature(root, dependent))
			{
				PublishFeatureSnapshot(handle);
				continue;
			}
			try
			{
				if (!dependent->execute())
				{
					CORE_ERROR(
						"[Geometry] {0} could not be rebuilt",
						dependent->GetName());
					PublishFeatureSnapshot(handle);
					continue;
				}
				dependent->refineResultShape();
				dependent->MarkShapeChanged();
				NotifyFeatureCommit(
					handle, 0, p_generation,
					dependent->GetTopoShape().getShape());
			}
			catch (const Base::Exception& e)
			{
				CORE_ERROR(
					"[Geometry] {0}: {1}", dependent->GetName(), e.what());
			}
			catch (Standard_Failure& e)
			{
				CORE_ERROR(
					"[Geometry] {0}: {1}",
					dependent->GetName(),
					e.GetMessageString());
			}
			catch (const std::exception& e)
			{
				CORE_ERROR(
					"[Geometry] {0}: {1}", dependent->GetName(), e.what());
			}
			catch (...)
			{
				CORE_ERROR(
					"[Geometry] {0}: rebuild failed", dependent->GetName());
			}
			PublishFeatureSnapshot(handle);
		}
	}

	void GeometryDriver::RebuildDependents(
		std::vector<FeatureCommitTarget> p_targets,
		GeometryResultHandle p_condition,
		GeometryResultHandle p_result)
	{
		InputResultLease const lease{ m_results, p_condition };
		if (p_condition.value != 0)
		{
			GeometryResult condition;
			if (!m_results.TryRead(p_condition, condition) || !condition.ok)
			{
				CompleteBool(p_result, false);
				return;
			}
		}

		bool allOk = true;
		for (const FeatureCommitTarget& target : p_targets)
		{
			Feature* const feature = m_features.Find(target.feature);
			if (feature == nullptr)
			{
				allOk = false;
				CORE_ERROR("[Geometry] rebuild used an invalid feature handle");
				continue;
			}
			try
			{
				if (!feature->execute())
				{
					allOk = false;
					CORE_ERROR("[Geometry] {0} could not be built", feature->GetName());
				}
				else
				{
					feature->refineResultShape();
					feature->MarkShapeChanged();
					NotifyFeatureCommit(
						target.feature, target.entityTag, target.generation,
						feature->GetTopoShape().getShape());
				}
			}
			catch (const Base::Exception& e)
			{
				allOk = false;
				CORE_ERROR("[Geometry] {0}: {1}", feature->GetName(), e.what());
			}
			catch (Standard_Failure& e)
			{
				allOk = false;
				CORE_ERROR("[Geometry] {0}: {1}", feature->GetName(), e.GetMessageString());
			}
			catch (const std::exception& e)
			{
				allOk = false;
				CORE_ERROR("[Geometry] {0}: {1}", feature->GetName(), e.what());
			}
			catch (...)
			{
				allOk = false;
				CORE_ERROR("[Geometry] {0}: rebuild failed", feature->GetName());
			}
			PublishFeatureSnapshot(target.feature);
		}
		CompleteBool(p_result, allOk);
	}

	void GeometryDriver::QueryWorldTopoShape(FeatureHandle p_feature, GeometryResultHandle p_result)
	{
		Feature* const feature = ResolveFeature(p_feature, p_result);
		if (feature == nullptr)
		{
			return;
		}
		try
		{
			CompleteShape(p_result, feature->getWorldTopoShape());
		}
		catch (...)
		{
			Fail(p_result, std::current_exception());
		}
	}

	void GeometryDriver::QueryBaseSolidShape(FeatureHandle p_feature, GeometryResultHandle p_result)
	{
		Feature* const feature = ResolveFeature(p_feature, p_result);
		if (feature == nullptr)
		{
			return;
		}
		try
		{
			Part::TopoShape found;
			for (Feature* base = feature->getBaseFeature(); base != nullptr;
				base = base->getBaseFeature())
			{
				Part::TopoShape shape = base->getWorldTopoShape();
				if (shape.isNull())
				{
					continue;
				}
				if (shape.countSubShapes(TopAbs_SOLID) > 0)
				{
					found = std::move(shape);
					break;
				}
			}
			CompleteShape(p_result, std::move(found));
		}
		catch (...)
		{
			Fail(p_result, std::current_exception());
		}
	}

	void GeometryDriver::QueryBaseSubShapes(
		FeatureHandle p_feature, GeometryResultHandle p_result)
	{
		Feature* const feature = ResolveFeature(p_feature, p_result);
		if (feature == nullptr)
		{
			return;
		}
		RunQuery(m_results, p_result, [feature]() {
			GeometryResult result;
			result.ok = true;
			result.shapes = feature->getBaseTopoFaceShapes();
			return result;
		});
	}

	void GeometryDriver::QueryProfileFace(
		FeatureHandle p_feature, GeometryResultHandle p_result)
	{
		Feature* const feature = ResolveFeature(p_feature, p_result);
		if (feature == nullptr)
		{
			return;
		}
		auto* const profile = dynamic_cast<FeatureBaseProfile*>(feature);
		if (profile == nullptr)
		{
			Fail(p_result, std::make_exception_ptr(
				std::runtime_error("geometry command used a non-profile feature")));
			return;
		}
		RunQuery(m_results, p_result, [profile]() {
			GeometryResult result;
			result.ok = true;
			result.shape = profile->getProfileFace();
			result.hasShape = !result.shape.isNull();
			return result;
		});
	}

	void GeometryDriver::QuerySubShape(
		TopoDS_Shape p_shape, int32_t p_type, int32_t p_index,
		GeometryResultHandle p_result)
	{
		RunQuery(m_results, p_result, [&]() {
			return QuerySubShapeInline(p_shape, p_type, p_index);
		});
	}

	void GeometryDriver::MeasureShape(
		TopoDS_Shape p_shape, int32_t p_kind, GeometryResultHandle p_result)
	{
		RunQuery(m_results, p_result, [&]() {
			return MeasureShapeInline(
				p_shape, static_cast<ShapeMeasureKind>(p_kind));
		});
	}

	void GeometryDriver::QueryFacePlane(
		TopoDS_Shape p_shape, GeometryResultHandle p_result)
	{
		RunQuery(m_results, p_result, [&]() {
			return QueryFacePlaneInline(p_shape);
		});
	}

	void GeometryDriver::QueryFaceNormal(
		TopoDS_Shape p_shape, GeometryResultHandle p_result)
	{
		RunQuery(m_results, p_result, [&]() {
			return QueryFaceNormalInline(p_shape);
		});
	}

	void GeometryDriver::QueryCurveAxis(
		TopoDS_Shape p_shape, GeometryResultHandle p_result)
	{
		RunQuery(m_results, p_result, [&]() {
			return QueryCurveAxisInline(p_shape);
		});
	}

	void GeometryDriver::QueryDistance(
		TopoDS_Shape p_shapeA, TopoDS_Shape p_shapeB, GeometryResultHandle p_result)
	{
		RunQuery(m_results, p_result, [&]() {
			return QueryDistanceInline(p_shapeA, p_shapeB);
		});
	}

	void GeometryDriver::ComputeUpToFace(
		TopoDS_Shape p_upToFace, TopoDS_Shape p_support, TopoDS_Shape p_sketch,
		std::string p_method, Maths::FVector3 p_dir, GeometryResultHandle p_result)
	{
		RunQuery(m_results, p_result, [&]() {
			return ComputeUpToFaceInline(
				p_upToFace, p_support, p_sketch, p_method, p_dir);
		});
	}

	void GeometryDriver::QueryContinuousEdges(
		TopoDS_Shape p_shape, TopoDS_Shape p_face, GeometryResultHandle p_result)
	{
		RunQuery(m_results, p_result, [&]() {
			return QueryContinuousEdgesInline(p_shape, p_face);
		});
	}

	void GeometryDriver::QueryAdjacentFacesFromEdge(
		TopoDS_Shape p_edge, TopoDS_Shape p_base, GeometryResultHandle p_result)
	{
		RunQuery(m_results, p_result, [&]() {
			return QueryAdjacentFacesFromEdgeInline(p_edge, p_base);
		});
	}

	void GeometryDriver::QueryDraggerPlacement(
		TopoDS_Shape p_edge, TopoDS_Shape p_face, GeometryResultHandle p_result)
	{
		RunQuery(m_results, p_result, [&]() {
			return QueryDraggerPlacementInline(p_edge, p_face);
		});
	}

	void GeometryDriver::QueryProfileCenter(
		TopoDS_Shape p_profile, GeometryResultHandle p_result)
	{
		RunQuery(m_results, p_result, [&]() {
			return QueryProfileCenterInline(p_profile);
		});
	}

	void GeometryDriver::QueryEdgeDressupPlacement(
		FeatureHandle p_feature, GeometryResultHandle p_result)
	{
		Feature* const feature = ResolveFeature(p_feature, p_result);
		if (feature == nullptr)
		{
			return;
		}
		RunQuery(m_results, p_result, [feature]() {
			GeometryResult result;
			Feature* const base = feature->getBaseFeature();
			if (base == nullptr)
			{
				return result;
			}
			const Part::TopoShape baseShape = base->getWorldTopoShape();
			if (baseShape.isNull())
			{
				return result;
			}
			result.ok = true;
			const GeometryResult diagonal = MeasureShapeInline(
				baseShape.getShape(), ShapeMeasureKind::BoxDiagonal);
			result.values.push_back(diagonal.ok ? diagonal.value : 0.0);
			double minEdgeLength = 0.0;
			const std::vector<Part::TopoShape> edges = feature->getBaseTopoEdgeShapes();
			for (const Part::TopoShape& edge : edges)
			{
				if (edge.isNull())
				{
					continue;
				}
				const GeometryResult length = MeasureShapeInline(
					edge.getShape(), ShapeMeasureKind::Linear);
				if (length.ok && length.value > 1.0e-7
					&& (minEdgeLength == 0.0 || length.value < minEdgeLength))
				{
					minEdgeLength = length.value;
				}
			}
			result.values.push_back(minEdgeLength);
			if (!edges.empty() && !edges[0].isNull())
			{
				const GeometryResult adjacent = QueryAdjacentFacesFromEdgeInline(
					edges[0].getShape(), baseShape.getShape());
				if (adjacent.ok && adjacent.shapes.size() == 2)
				{
					const GeometryResult props1 = QueryDraggerPlacementInline(
						edges[0].getShape(), adjacent.shapes[0].getShape());
					const GeometryResult props2 = QueryDraggerPlacementInline(
						edges[0].getShape(), adjacent.shapes[1].getShape());
					if (props1.ok && props2.ok)
					{
						result.points = { props1.point, props2.point };
						result.directions = { props1.direction, props2.direction };
					}
				}
			}
			return result;
		});
	}

	void GeometryDriver::MakeBox(
		double p_width, double p_depth, double p_height, GeometryResultHandle p_result)
	{
		RunQuery(m_results, p_result, [&]() {
			return MakeBoxInline(p_width, p_depth, p_height);
		});
	}

	void GeometryDriver::MakeCylinder(
		double p_radius, double p_height, GeometryResultHandle p_result)
	{
		RunQuery(m_results, p_result, [&]() {
			return MakeCylinderInline(p_radius, p_height);
		});
	}

	void GeometryDriver::MakeSphere(double p_radius, GeometryResultHandle p_result)
	{
		RunQuery(m_results, p_result, [&]() {
			return MakeSphereInline(p_radius);
		});
	}

	void GeometryDriver::MakeCone(
		double p_radiusBottom, double p_radiusTop, double p_height,
		GeometryResultHandle p_result)
	{
		RunQuery(m_results, p_result, [&]() {
			return MakeConeInline(p_radiusBottom, p_radiusTop, p_height);
		});
	}

	void GeometryDriver::TransformShape(
		GeometryResultHandle p_shape, Base::Matrix4D p_matrix, GeometryResultHandle p_result)
	{
		InputResultLease const lease{ m_results, p_shape };
		RunQuery(m_results, p_result, [&]() {
			GeometryResult input;
			if (!m_results.TryRead(p_shape, input) || !input.hasShape
				|| input.shape.isNull())
			{
				throw std::runtime_error(
					"geometry TransformShape used an invalid or failed shape result");
			}
			return TransformShapeInline(input.shape.getShape(), p_matrix);
		});
	}

	void GeometryDriver::ExportShape(
		TopoDS_Shape p_shape, std::string p_path, int32_t p_format)
	{
		try
		{
			ExportShapeInline(p_shape, p_path, static_cast<ShapeExportFormat>(p_format));
		}
		catch (const std::exception& e)
		{
			CORE_ERROR("[Geometry] export failed: {0}", e.what());
		}
		catch (...)
		{
			CORE_ERROR("[Geometry] export failed");
		}
	}

	void GeometryDriver::BuildTessellation(
		TopoDS_Shape p_shape, uint64_t p_entityTag, uint64_t p_generation)
	{
		BuildTessellationShape(
			Part::TopoShape(std::move(p_shape)),
			p_entityTag,
			p_generation,
			false);
	}

	void GeometryDriver::BuildTessellationShape(
		Part::TopoShape p_shape,
		uint64_t p_entityTag,
		uint64_t p_generation,
		bool p_keepSourceShape)
	{
		if (m_stopping.load(std::memory_order_acquire))
		{
			return;
		}

		auto result = std::make_shared<DiscretizationResult>();
		try
		{
			Part::TopoShape workShape = std::move(p_shape);
			*result = BuildDiscretization(workShape, workShape.getAccuracy());
			if (p_keepSourceShape && !workShape.isNull())
			{
				result->sourceShape = workShape;
				result->hasSourceShape = true;
			}
		}
		catch (const std::exception& e)
		{
			CORE_ERROR("[Geometry] tessellation failed: {0}", e.what());
			return;
		}
		catch (...)
		{
			CORE_ERROR("[Geometry] tessellation failed");
			return;
		}

		if (m_stopping.load(std::memory_order_acquire))
		{
			return;
		}

		TessellationHandler handler = nullptr;
		void* context = nullptr;
		{
			std::lock_guard lock(m_handlerMutex);
			handler = m_tessellationHandler;
			context = m_tessellationContext;
		}
		if (handler != nullptr)
		{
			handler(context, p_entityTag, p_generation, std::move(result));
		}
	}

	void GeometryDriver::BuildTessellationFromResult(
		GeometryResultHandle p_shape, uint64_t p_entityTag, uint64_t p_generation)
	{
		InputResultLease const lease{ m_results, p_shape };
		GeometryResult input;
		if (!m_results.TryRead(p_shape, input) || !input.hasShape
			|| input.shape.isNull())
		{
			CORE_ERROR("[Geometry] tessellation command used an invalid or failed shape result");
			return;
		}
		BuildTessellationShape(
			input.shape, p_entityTag, p_generation, true);
	}

	void GeometryDriver::BuildFeatureTessellation(
		FeatureHandle p_feature, uint64_t p_entityTag, uint64_t p_generation)
	{
		if (m_stopping.load(std::memory_order_acquire))
		{
			return;
		}
		Feature* const feature = m_features.Find(p_feature);
		if (feature == nullptr)
		{
			return;
		}
		const Part::TopoShape& shape = feature->GetTopoShape();
		if (shape.isNull())
		{
			return;
		}
		BuildTessellationShape(shape, p_entityTag, p_generation, false);
	}
}
