#include "editor/UI/TaskPanel/FilletInteraction.h"
#include "core/FeatureEntity.h"
#include "core/geometry/GeometryService.h"

#include <algorithm>
#include <cmath>
#include <exception>
#include <vector>

#include <Standard_Failure.hxx>
#include <TopoDS_Shape.hxx>

#include "TopoShape.h"
#include "core/ViewTool.h"
#include "core/log.h"
#include "feature/Feature.h"
#include "feature/FeatureOps.h"
#include "Interactive/Interactive/ExecuteCommand.h"
#include "Interactive/Widgets/AxisTranslationWidget.h"

namespace MOON
{
	namespace
	{
		/** The smallest radius a fillet may be built at: it only has to be non-zero, an edge
		 * cannot be rounded by nothing. */
		constexpr double kSmallestRadius = 1.0e-3;

		/** A conservative starting radius: an edge cannot be filleted with a radius larger than a
		 * quarter of its own length, so the shortest selected edge limits the value. */
		float safeInitialFilletRadius(const std::vector<Part::TopoShape>& p_edges,
			double p_baseDiagonal)
		{
			double radius = p_baseDiagonal * 0.03;
			for (const Part::TopoShape& edge : p_edges)
			{
				if (edge.isNull())
				{
					continue;
				}
				// The length is measured on the geometry backend; 1.0e-7 is OCCT's confusion
				// tolerance: a zero-length edge does not limit the radius.
				const Geometry::GeometryResult result
					= GeometryService::Get().TakeResult(
						GeometryService::Get().MeasureShape(
							edge.getShape(), Geometry::ShapeMeasureKind::Linear));
				if (result.ok && result.value > 1.0e-7)
				{
					radius = std::min(radius, result.value * 0.25);
				}
			}
			return static_cast<float>(radius);
		}
	}

	FilletInteraction::FilletInteraction()
		: ShapeHelper(nullptr)
	{
		// The preview of a fillet is a real surface, not a ghost: the panel used to set this and
		// the interaction took the preview over with the rest.
		mPreviewOption.isTransparent = false;
		mPreviewOption.isBlend = true;
		mPreviewOption.useDomainColor = false;
	}

	FilletInteraction::FilletInteraction(FeatureRef p_feature)
		: ShapeHelper(p_feature)
		, m_feature(p_feature)
	{
		m_radius = p_feature ? FeatureOps::FilletRadius(p_feature) : 0.0;
		mPreviewOption.isTransparent = false;
		mPreviewOption.isBlend = true;
		mPreviewOption.useDomainColor = false;
	}

	void FilletInteraction::ensureHandles()
	{
		if (m_handle1 != nullptr)
		{
			return;
		}
		// Made when they are first shown, like the pad's: a widget that spent its construction
		// hidden and is activated later is the one thing that path never does.
		m_handle1 = new AxisTranslationWidget("fillet");
		m_handle2 = new AxisTranslationWidget("fillet");
		// A widget that was only constructed is drawn - the renderer walks its own list -
		// but does not receive mouse events until it is enabled. The pad's handles enable
		// themselves in their constructor, which is the difference between the arrows that
		// could be dragged and these.
		m_handle1->setActive(true);
		m_handle2->setActive(true);
		m_lengthObserver1 = m_handle1->AddObserver(AxisTranslationEvent::LengthChange, this,
			&FilletInteraction::onHandle1Changed);
		m_lengthObserver2 = m_handle2->AddObserver(AxisTranslationEvent::LengthChange, this,
			&FilletInteraction::onHandle2Changed);
	}

	FilletInteraction::~FilletInteraction()
	{
		// The observers go while the handles they were put on are still there: removal only takes
		// the entry out of the list, the command behind it is this object's to free.
		if (m_lengthObserver1.command != nullptr)
		{
			m_handle1->RemoveObserver(m_lengthObserver1.tag);
			delete m_lengthObserver1.command;
			m_lengthObserver1 = { 0, nullptr };
		}
		if (m_lengthObserver2.command != nullptr)
		{
			m_handle2->RemoveObserver(m_lengthObserver2.tag);
			delete m_lengthObserver2.command;
			m_lengthObserver2 = { 0, nullptr };
		}
		delete m_handle1;
		delete m_handle2;
		m_handle1 = nullptr;
		m_handle2 = nullptr;
	}

	FeatureRef FilletInteraction::GetFeature()
	{
		return m_feature;
	}

	bool FilletInteraction::HasBegun() const
	{
		return m_started;
	}

	void FilletInteraction::SetVisible(bool p_visible)
	{
		if (p_visible)
		{
			ensureHandles();
		}
		for (AxisTranslationWidget* handle : { m_handle1, m_handle2 })
		{
			if (handle != nullptr)
			{
				handle->setVisible(p_visible);
				handle->setActive(p_visible);
			}
		}
	}

	void FilletInteraction::SetBeginCallback(std::function<void()> p_callback)
	{
		m_onBegin = std::move(p_callback);
	}

	void FilletInteraction::SetParamChangedCallback(std::function<void()> p_callback)
	{
		m_onParamChanged = std::move(p_callback);
	}

	void FilletInteraction::SetEdgesChangedCallback(std::function<void()> p_callback)
	{
		m_onEdgesChanged = std::move(p_callback);
	}

	void FilletInteraction::onSelectEdge(const PickReference& p_edge)
	{
		(void)p_edge;
		// The picked edge is added to the fillet, which is the same thing the panel's "Add from
		// Selection" button does with the selection - without the extra click, since a pick is
		// exactly what the user means by it. While the operation is only offered there is no
		// panel and no list, and a pick there is the launcher's (it replaces the offer).
		if (!m_started || m_feature == nullptr)
		{
			return;
		}
		FeatureRef base;
		std::vector<std::string> picked;
		if (!ViewTool::getSelectedBasedFeature(base, picked) || base == nullptr)
		{
			return;
		}
		if (FeatureRef(base) != FeatureOps::BaseFeature(m_feature))
		{
			// A fillet runs along edges of the one shape it is built on: an edge of another
			// feature is not something it could carry.
			return;
		}
		std::vector<std::string> references = FeatureOps::SubValues(m_feature);
		for (const std::string& reference : picked)
		{
			if (reference.rfind("Edge_", 0) != 0)
			{
				continue;  // a fillet runs along edges; a face or a whole object is not one
			}
			if (std::find(references.begin(), references.end(), reference) == references.end())
			{
				references.push_back(reference);
			}
		}
		if (references.size() == FeatureOps::SubValues(m_feature).size())
		{
			return;  // nothing new was selected
		}
		// The mapped names stay with their reference: the ones already there are kept, the new
		// edges start without any and are resolved - and named - on the next build.
		std::vector<std::vector<std::string>> names = FeatureOps::ReferenceNames(m_feature);
		names.resize(references.size());
		FeatureOps::SetSubValues(m_feature, references);
		FeatureOps::SetReferenceNames(m_feature, names);
		// The list first, the preview second: that is the order the panel's own button path has,
		// and it leaves the list right even if the kernel refuses the new edge.
		if (m_onEdgesChanged)
		{
			m_onEdgesChanged();
		}
		UpdatePreview();
	}

	void FilletInteraction::Attach(const PickReference& p_pick)
	{
		if (!p_pick.isValid())
		{
			return;
		}
		ensureHandles();
		// Attached to the shape below, not executed: enough to resolve the edge and where the
		// arrows belong, and nothing is shown of it until the user starts one.
		if (m_feature == nullptr)
		{
			FeatureRef baseFeature;
			std::vector<std::string> subValues;
			if (!ViewTool::getSelectedBasedFeature(baseFeature, subValues) || baseFeature == nullptr)
			{
				CORE_WARN("[FilletInteraction] the picked edge belongs to no feature");
				return;
			}
			try
			{
				m_feature = FeatureOps::Create("FilletFeature", "Fillet", "Fillet", 0);
				m_createdFeature = true;
				FeatureOps::SetBaseFeature(m_feature, baseFeature);
				FeatureOps::SetSubValues(m_feature, subValues);
				FeatureOps::SetFilletUseAllEdges(m_feature, false);
				setFeature(m_feature);
				setGenerateShapeName("FilletShape");
			}
			catch (const Standard_Failure& e)
			{
				CORE_ERROR("[FilletInteraction] {0}", e.GetMessageString());
			}
			catch (const std::exception& e)
			{
				CORE_ERROR("[FilletInteraction] {0}", e.what());
			}
		}
		if (m_feature == nullptr)
		{
			return;
		}
		const FeatureRef feature = m_feature;
		const bool created = m_createdFeature;
		const Geometry::GeometryResultHandle query
			= GeometryService::Get().QueryEdgeDressupPlacement(feature.GetGeometryHandle());
		m_placeQuery.WhenReady(query, [this, feature, created](AsyncGeometryResult p_async) {
			if (!p_async.ok || !p_async.result.ok || m_feature != feature) {
				return;
			}
			if (created) {
				// The identity value, like a pad's zero length: a fillet of no radius is the
				// shape as it already is. Nothing is previewed yet, and the radius the first
				// drag has reached is what it starts from.
				applyMetricDefaults(p_async.result, true);
			}
			if (applyPlacement(p_async.result)) {
				SetVisible(true);
			}
		});
	}

	void FilletInteraction::Begin()
	{
		if (m_started)
		{
			return;
		}
		if (m_feature == nullptr && !buildFeature())
		{
			return;
		}
		// The radius is what the drag has already reached (set by setRadiusFrom before this runs),
		// so the result grows from the edge the user picked. A fillet opened from the task bar
		// brought its own starting radius instead, from buildFeature.
		if (m_radius <= 0.0)
		{
			FeatureOps::SetFilletRadius(m_feature, static_cast<float>(kSmallestRadius));
			m_radius = kSmallestRadius;
		}
		m_started = true;
		roundByCurrentRadius();
		if (m_onBegin)
		{
			m_onBegin();
		}
	}

	void FilletInteraction::Commit()
	{
		if (m_feature == nullptr)
		{
			return;
		}
		generateFinalShape();
		m_createdFeature = false;
	}

	void FilletInteraction::Abort()
	{
		m_placeQuery.Cancel();
		if (m_feature != nullptr)
		{
			clearPreviewShape();
			if (m_createdFeature)
			{
				setFeature(nullptr);
				FeatureEntity::Destroy(m_feature);
				m_createdFeature = false;
			}
			m_feature = nullptr;
		}
		m_started = false;
		SetVisible(false);
	}

	void FilletInteraction::onHandle1Changed()
	{
		setRadiusFrom(m_handle1);
	}

	void FilletInteraction::onHandle2Changed()
	{
		setRadiusFrom(m_handle2);
	}

	void FilletInteraction::setRadiusFrom(AxisTranslationWidget* p_handle)
	{
		if (p_handle == nullptr)
		{
			return;
		}
		// Nothing has been built yet: the drag that reaches here is the one that starts the task,
		// and the radius it has reached is what it starts from.
		if (!m_started)
		{
			if (m_feature != nullptr)
			{
				const float radius = static_cast<float>(
					static_cast<double>(p_handle->getLength()) * m_radiusPerUnit);
				FeatureOps::SetFilletRadius(m_feature, radius);
				m_radius = radius;
			}
			Begin();
			return;
		}
		if (m_feature == nullptr)
		{
			return;
		}
		const float radius = static_cast<float>(
			static_cast<double>(p_handle->getLength()) * m_radiusPerUnit);
		FeatureOps::SetFilletRadius(m_feature, radius);
		m_radius = radius;
		// The other arrow is the same radius on the other side of the edge.
		const float travel = static_cast<float>(radius / m_radiusPerUnit);
		if (p_handle == m_handle1 && m_handle2 != nullptr)
		{
			m_handle2->setLength(travel);
		}
		else if (p_handle == m_handle2 && m_handle1 != nullptr)
		{
			m_handle1->setLength(travel);
		}
		roundByCurrentRadius();
		if (m_onParamChanged)
		{
			m_onParamChanged();
		}
	}

	void FilletInteraction::SetRadius(double p_radius)
	{
		if (m_feature == nullptr)
		{
			return;
		}
		const float radius = static_cast<float>(p_radius);
		FeatureOps::SetFilletRadius(m_feature, radius);
		m_radius = radius;
		const float travel = static_cast<float>(radius / m_radiusPerUnit);
		m_handle1->setLength(travel);
		m_handle2->setLength(travel);
	}

	double FilletInteraction::GetRadius() const
	{
		return m_radius;
	}

	void FilletInteraction::UpdatePreview()
	{
		if (m_started)
		{
			roundByCurrentRadius();
		}
	}

	bool FilletInteraction::roundByCurrentRadius()
	{
		if (m_feature == nullptr)
		{
			return false;
		}
		if (m_radius < m_minBuildRadius)
		{
			// The identity state: nothing is rounded, so the shape the user already sees is the
			// right answer. Asking the kernel for a fillet of nothing only produces errors.
			clearPreviewShape();
			return false;
		}
		previewShape();
		return true;
	}

	void FilletInteraction::applyMetricDefaults(
		const Geometry::GeometryResult& p_result, bool p_zeroRadius)
	{
		if (m_feature == nullptr || p_result.values.size() < 2) {
			return;
		}
		const double diagonal = p_result.values[0];
		const double minEdgeLength = p_result.values[1];
		FeatureOps::SetFilletLen(m_feature, static_cast<float>(diagonal * 0.01));
		m_minBuildRadius = diagonal * 0.01;
		double radius = 0.0;
		if (!p_zeroRadius) {
			radius = diagonal * 0.03;
			if (minEdgeLength > 1.0e-7) {
				radius = std::min(radius, minEdgeLength * 0.25);
			}
		}
		FeatureOps::SetFilletRadius(m_feature, static_cast<float>(radius));
		m_radius = radius;
	}

	void FilletInteraction::requestPlacement(bool p_showWhenReady)
	{
		if (m_feature == nullptr) {
			return;
		}
		ensureHandles();
		const FeatureRef feature = m_feature;
		const Geometry::GeometryResultHandle query
			= GeometryService::Get().QueryEdgeDressupPlacement(feature.GetGeometryHandle());
		m_placeQuery.WhenReady(query, [this, feature, p_showWhenReady](AsyncGeometryResult p_async) {
			if (!p_async.ok || !p_async.result.ok || m_feature != feature) {
				return;
			}
			if (applyPlacement(p_async.result) && p_showWhenReady) {
				SetVisible(true);
			}
		});
	}

	bool FilletInteraction::applyPlacement(const Geometry::GeometryResult& p_result)
	{
		ensureHandles();
		if (m_feature == nullptr
			|| p_result.points.size() < 2 || p_result.directions.size() < 2)
		{
			return false;
		}
		const Maths::FVector3 origin1 = p_result.points[0];
		const Maths::FVector3 dir1 = p_result.directions[0];
		const Maths::FVector3 origin2 = p_result.points[1];
		const Maths::FVector3 dir2 = p_result.directions[1];
		// The arrows stand where the rounded surface meets each of the two faces next to
		// the edge; the feature's row is where that is remembered, so a reopened document
		// puts the same handles back (see FeatureOps::FilletOrigin1).
		FeatureOps::SetFilletOrigin1(m_feature, origin1);
		FeatureOps::SetFilletDir1(m_feature, dir1);
		FeatureOps::SetFilletOrigin2(m_feature, origin2);
		FeatureOps::SetFilletDir2(m_feature, dir2);

		// No extra world scale: the arrows are sized to a fixed number of pixels by the widget
		// itself (see AxisTranslationWidget::onUpdate), and scaling their geometry by a share of
		// the model's size on top of that made them small and different from model to model.
		// How much radius one unit of arrow travel buys, from the angle between the two directions
		// the arrows walk along. The tangency point of the fillet sits at r / tan(theta/2) from the
		// edge, so an angle other than a right one needs cot(theta/2) more travel for the same
		// radius.
		//
		// Exact for two flat faces meeting along a straight edge. On a curved edge (a cylinder
		// meeting a plane, say) these two directions are not the tangents of flat faces and the
		// relation is not linear at all - there the arrow is a scalar control, the way FreeCAD's
		// dress-up dragger is, and the panel's radius is the number that counts.
		const double cosAngle = std::clamp(
			static_cast<double>(dir1.x) * dir2.x
				+ static_cast<double>(dir1.y) * dir2.y
				+ static_cast<double>(dir1.z) * dir2.z,
			-1.0, 1.0);
		m_radiusPerUnit = std::max(std::tan(std::acos(cosAngle) * 0.5), 1.0e-3);

		m_handle1->setUpScale(1.0f);
		m_handle2->setUpScale(1.0f);
		m_handle1->setUpOrigin(origin1.x, origin1.y, origin1.z);
		m_handle1->setUpDir(dir1.x, dir1.y, dir1.z);
		m_handle2->setUpOrigin(origin2.x, origin2.y, origin2.z);
		m_handle2->setUpDir(dir2.x, dir2.y, dir2.z);
		m_handle1->setLength(static_cast<float>(m_radius / m_radiusPerUnit));
		m_handle2->setLength(static_cast<float>(m_radius / m_radiusPerUnit));
		return true;
	}

	bool FilletInteraction::buildFeature()
	{
		// Opened from the task bar: the edges are whatever the viewport has selected.
		FeatureRef baseFeature;
		std::vector<std::string> subValues;
		if (!ViewTool::getSelectedBasedFeature(baseFeature, subValues) || baseFeature == nullptr)
		{
			CORE_WARN("[FilletInteraction] there is no shape to fillet");
			return false;
		}
		try
		{
			m_feature = FeatureOps::Create("FilletFeature", "Fillet", "Fillet", 0);
			m_createdFeature = true;
			FeatureOps::SetBaseFeature(m_feature, baseFeature);
			FeatureOps::SetSubValues(m_feature, subValues);
			setFeature(m_feature);
			setGenerateShapeName("FilletShape");

			Part::TopoShape baseShape = FeatureOps::BaseWorldShape(m_feature);
			const std::vector<Part::TopoShape> edges = FeatureOps::BaseTopoEdgeShapes(m_feature);
			const Geometry::GeometryResult diagonalResult
				= GeometryService::Get().TakeResult(
					GeometryService::Get().MeasureShape(
						baseShape.getShape(), Geometry::ShapeMeasureKind::BoxDiagonal));
			const double diagonal = diagonalResult.ok ? diagonalResult.value : 0.0;
			FeatureOps::SetFilletLen(m_feature, static_cast<float>(diagonal * 0.01));
			m_minBuildRadius = diagonal * 0.01;
			const double initialRadius = safeInitialFilletRadius(edges, diagonal);
			FeatureOps::SetFilletRadius(m_feature, static_cast<float>(initialRadius));
			m_radius = initialRadius;
		}
		catch (const Standard_Failure& e)
		{
			CORE_ERROR("[FilletInteraction] {0}", e.GetMessageString());
			return false;
		}
		catch (const std::exception& e)
		{
			CORE_ERROR("[FilletInteraction] {0}", e.what());
			return false;
		}
		requestPlacement(true);
		return true;
	}
}
