#include "feature/Feature.h"

#include "core/FeatureEntity.h"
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
#include <cmath>

namespace MOON
{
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

	void Feature::SetPendingShape(Part::TopoShape shape)
	{
		m_pendingShape = std::move(shape);
		m_hasPendingShape = true;
	}

	void Feature::ClearPendingShape()
	{
		m_pendingShape = Part::TopoShape();
		m_hasPendingShape = false;
	}

	Part::TopoShape Feature::getWorldTopoShape()
	{
		// The committed shape of an attached feature lives in its entity's CTopoShape row,
		// never in the feature. Only a feature with no entity to own a row falls back to its
		// pending scratch (useful for detached/headless construction).
		Part::TopoShape shape;
		if (Part::TopoShape const* committed = FeatureEntity::FindShape(*this))
		{
			shape = *committed;
		}
		else
		{
			shape = m_pendingShape;
		}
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
		m_pendingShape = std::move(p_shape);
		m_hasPendingShape = true;
	}

	void Feature::refineResultShape()
	{
		if (!m_hasPendingShape)
		{
			return;
		}
		Part::TopoShape& shape = m_pendingShape;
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
		return resolveBaseSubShape(0);
	}

	std::vector<Part::TopoShape> Feature::getBaseTopoFaceShapes()
	{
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
		return resolveBaseSubShape(0);
	}

	std::vector<Part::TopoShape> Feature::getBaseTopoEdgeShapes()
	{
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
		// The commit point of a feature's result: the pending scratch is refined and handed to
		// the entity's CTopoShape row in TopoShapeManager, then the features built on top of it
		// are rebuilt. Tessellation and picking belong to the presentation layer, which only
		// watches the CTopoShape revision.
		refineResultShape();
		if (m_hasPendingShape)
		{
			FeatureEntity::CommitPendingShape(*this);
		}
		if (m_body != nullptr)
		{
			m_body->populateFeature(this);
		}
	}

	Part::TopoShape Feature3D::getToolShape()
	{
		// The finished result of a standalone/imported feature is its committed CTopoShape.
		// Only while detached (or before its first commit) is the pending scratch the answer.
		// Do not use the non-const GetPendingShape() here: reading this as a tool must not mark
		// an empty scratch as a new result to commit.
		if (Part::TopoShape const* committed = FeatureEntity::FindShape(*this))
		{
			return *committed;
		}
		return static_cast<Feature const&>(*this).GetPendingShape();
	}

	bool Feature3D::execute()
	{
		Part::TopoShape const* const committed = FeatureEntity::FindShape(*this);
		if (m_sourcePath.empty() || HasPendingShape()
			|| (committed != nullptr && !committed->isNull()))
		{
			return true;
		}
		try
		{
			GetPendingShape().importStep(m_sourcePath.c_str());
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
