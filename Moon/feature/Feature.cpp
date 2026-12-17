#include "feature/Feature.h"

#include "core/geometry/GeometryService.h"
#include "core/log.h"
#include "feature/FeatureBaseProfile.h"
#include "feature/FeatureBody.h"
#include "feature/SketcherFeature.h"
#include "feature/SubShapeRef.h"
#include "Sketcher/SketcherObj.h"
#include "Sketcher/SketcherObjManager.h"
#include "TopoShape.h"

#include <Standard_Failure.hxx>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <exception>

namespace MOON
{
	namespace
	{
		std::atomic<Feature::ShapeCommitCallback> s_shapeCommitCallback{ nullptr };
	}

	void Feature::SetShapeCommitCallback(ShapeCommitCallback p_callback)
	{
		s_shapeCommitCallback.store(p_callback, std::memory_order_release);
	}

	void FeatureTransform::Reset() noexcept
	{
		m_localMatrix = Maths::FMatrix4::Identity;
		m_localPosition = Maths::FVector3{ 0.0f, 0.0f, 0.0f };
		m_worldPosition = Maths::FVector3{ 0.0f, 0.0f, 0.0f };
		m_worldForward = Maths::FVector3{ 0.0f, 0.0f, -1.0f };
		m_worldRight = Maths::FVector3{ 1.0f, 0.0f, 0.0f };
		m_worldUp = Maths::FVector3{ 0.0f, 1.0f, 0.0f };
	}

	Feature::Feature(const std::string& p_name, const std::string& p_tag)
		: m_name(p_name), m_tag(p_tag)
	{
		transform.Reset();
		m_geometryHandle = GeometryService::Get().BindFeature(*this);

		// A feature is made into the body that is active. The entity that carries it in the
		// scene (and the presentation of its shape) is created by the external bridge, not
		// here: the feature object knows nothing about the ECS.
		m_body = FeatureBody::Active();
		if (m_body != nullptr)
		{
			m_body->addFeature(this);
		}
		else
		{
			CORE_WARN(
				"[Feature] {0} was made without a body, so it belongs to no chain", p_name);
		}
	}

	Feature::~Feature()
	{
		GeometryService::Get().UnbindFeature(m_geometryHandle);
		m_geometryHandle = {};
		if (m_body != nullptr)
		{
			m_body->removeFeature(this);
			m_body = nullptr;
		}
	}

	bool Feature::execute()
	{
		return true;
	}

	void Feature::setTopoShape(Part::TopoShape shape)
	{
		m_topoShape = std::move(shape);
	}

	Part::TopoShape Feature::getWorldTopoShape()
	{
		if (GeometryService::Get().IsRunning() && !GeometryService::Get().IsGeometryThread())
		{
			return GeometryService::Get().QueryWorldTopoShape(m_geometryHandle);
		}
		Part::TopoShape shape = GetTopoShape();
		if (shape.isNull())
		{
			return shape;
		}
		applyWorldTransform(*this, shape);
		return shape;
	}

	void Feature::applyWorldTransform(Feature& p_feature, Part::TopoShape& p_shape)
	{
		if (p_shape.isNull())
		{
			return;
		}
		const Maths::FMatrix4& local = p_feature.transform.GetLocalMatrix();
		bool identity = true;
		for (int i = 0; i < 16 && identity; ++i)
		{
			const float expected = (i % 5 == 0) ? 1.0f : 0.0f;
			identity = std::abs(local.data[i] - expected) < 1.0e-6f;
		}
		if (identity)
		{
			return;
		}

		const Base::Matrix4D matrix(
			local.data[0], local.data[1], local.data[2], local.data[3],
			local.data[4], local.data[5], local.data[6], local.data[7],
			local.data[8], local.data[9], local.data[10], local.data[11],
			local.data[12], local.data[13], local.data[14], local.data[15]
		);
		CORE_INFO(
			"[Feature] {0}: handing its shape out with the transform of the actor",
			p_feature.GetName());
		p_shape.transformShape(matrix, /*copy*/false, /*checkScale*/true);
	}

	Part::TopoShape Feature::getBaseTopoShape()
	{
		if (m_baseFeature == nullptr)
		{
			CORE_WARN(
				"[Feature] {0}: has no base feature to take a shape from",
				GetName());
			return Part::TopoShape();
		}
		return m_baseFeature->getWorldTopoShape();
	}

	void Feature::setResultShape(Part::TopoShape p_shape)
	{
		if (!p_shape.isNull() && !p_shape.hasElementMap())
		{
			CORE_WARN(
				"[Feature] {0}: it hands on a shape without mapped names; a feature "
				"built on it can only reference its elements by index, which a "
				"recompute is free to move",
				GetName());
		}
		m_topoShape = std::move(p_shape);
	}

	void Feature::refineResultShape()
	{
		if (GeometryService::Get().IsRunning()
			&& !GeometryService::Get().IsGeometryThread() && m_geometryHandle)
		{
			try
			{
				GeometryService::Get().RefineFeature(m_geometryHandle);
				return;
			}
			catch (const std::exception& err)
			{
				CORE_ERROR(
					"[Feature] {0}: the refine command failed ({1}); the shape is used as it is",
					GetName(), err.what());
				return;
			}
		}
		Part::TopoShape& shape = GetTopoShape();
		if (!isRefineActive() || shape.isNull())
		{
			return;
		}
		try
		{
			shape.setShape(shape.makeElementRefine());
		}
		catch (const Standard_Failure& err)
		{
			CORE_ERROR(
				"[Feature] {0}: the shape could not be refined ({1}); it is used as it is",
				GetName(),
				err.GetMessageString());
		}
	}

	SketcherObj* Feature::findBaseSketch()
	{
		for (Feature* f = getBaseFeature(); f != nullptr; f = f->getBaseFeature())
		{
			auto* profile = dynamic_cast<FeatureBaseProfile*>(f);
			if (profile == nullptr || profile->getProfile() == nullptr)
			{
				continue;
			}
			return profile->getProfile()->getSketcherObj();
		}
		return SketcherObjManager::instance().GetCurrentActiveSketcherObj();
	}

	Part::TopoShape Feature::getToolShape()
	{
		return Part::TopoShape();
	}

	Part::TopoShape Feature::resolveBaseSubShape(int p_index)
	{
		if (m_baseFeature == nullptr || p_index < 0
			|| p_index >= static_cast<int>(subValues.size()))
		{
			return Part::TopoShape();
		}
		Part::TopoShape baseShape = m_baseFeature->getWorldTopoShape();
		if (baseShape.isNull())
		{
			return Part::TopoShape();
		}

		if (m_referenceNames.size() < subValues.size())
		{
			m_referenceNames.resize(subValues.size());
		}
		return ResolveSubShapeRef(
			*m_baseFeature, subValues[p_index], m_referenceNames[p_index], GetName());
	}

	Part::TopoShape Feature::getBaseTopoFaceShape()
	{
		if (GeometryService::Get().IsRunning()
			&& !GeometryService::Get().IsGeometryThread())
		{
			std::vector<Part::TopoShape> shapes
				= GeometryService::Get().QueryBaseSubShapes(GetGeometryHandle());
			return shapes.empty() ? Part::TopoShape() : shapes.front();
		}
		return resolveBaseSubShape(0);
	}

	std::vector<Part::TopoShape> Feature::getBaseTopoFaceShapes()
	{
		if (GeometryService::Get().IsRunning()
			&& !GeometryService::Get().IsGeometryThread())
		{
			return GeometryService::Get().QueryBaseSubShapes(GetGeometryHandle());
		}
		std::vector<Part::TopoShape> ret;
		ret.reserve(subValues.size());
		for (int i = 0; i < static_cast<int>(subValues.size()); i++)
		{
			ret.push_back(resolveBaseSubShape(i));
		}
		return ret;
	}

	Part::TopoShape Feature::getBaseTopoEdgeShape()
	{
		if (GeometryService::Get().IsRunning()
			&& !GeometryService::Get().IsGeometryThread())
		{
			std::vector<Part::TopoShape> shapes
				= GeometryService::Get().QueryBaseSubShapes(GetGeometryHandle());
			return shapes.empty() ? Part::TopoShape() : shapes.front();
		}
		return resolveBaseSubShape(0);
	}

	std::vector<Part::TopoShape> Feature::getBaseTopoEdgeShapes()
	{
		if (GeometryService::Get().IsRunning()
			&& !GeometryService::Get().IsGeometryThread())
		{
			return GeometryService::Get().QueryBaseSubShapes(GetGeometryHandle());
		}
		std::vector<Part::TopoShape> ret;
		ret.reserve(subValues.size());
		for (int i = 0; i < static_cast<int>(subValues.size()); i++)
		{
			ret.push_back(resolveBaseSubShape(i));
		}
		return ret;
	}

	Part::TopoShape& Feature::getPreviewShape()
	{
		return m_previewShape;
	}

	void Feature::forgetBody()
	{
		m_body = nullptr;
	}

	void Feature::makeDone()
	{
		// The commit point of a feature's result: the shape is refined and the features built
		// on top of it are rebuilt. Tessellation, topology entities and picking belong to the
		// external presentation layer, which is notified here through the shape-commit
		// callback and schedules the work asynchronously (see FeatureEntity).
		refineResultShape();
		MarkShapeChanged();
		// Called before the dependents are rebuilt: the callback only bumps the generation and
		// queues a background tessellation command on the geometry backend (on a worker it takes
		// SceneLock briefly), so the feature chain does not wait for tessellation.
		if (ShapeCommitCallback const callback
			= s_shapeCommitCallback.load(std::memory_order_acquire)) {
			callback(*this);
		}
		if (m_body != nullptr)
		{
			m_body->populateFeature(this);
		}
	}

	Part::TopoShape Feature3D::getToolShape()
	{
		return GetTopoShape();
	}

	bool Feature3D::execute()
	{
		if (m_sourcePath.empty() || !GetTopoShape().isNull())
		{
			return true;
		}
		try
		{
			GetTopoShape().importStep(m_sourcePath.c_str());
		}
		catch (Base::Exception& e)
		{
			CORE_ERROR("[Import] {0} could not be read from {1}: {2}", GetName(), m_sourcePath, e.what());
			return false;
		}
		catch (Standard_Failure& e)
		{
			CORE_ERROR("[Import] {0} could not be read from {1}: {2}", GetName(), m_sourcePath, e.GetMessageString());
			return false;
		}
		return true;
	}
}
