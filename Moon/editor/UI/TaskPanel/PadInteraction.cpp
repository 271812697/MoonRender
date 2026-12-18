#include "editor/UI/TaskPanel/PadInteraction.h"
#include "core/FeatureEntity.h"
#include "core/geometry/GeometryService.h"

#include <algorithm>

#include <gp_Ax3.hxx>
#include <gp_Dir.hxx>
#include <gp_Pnt.hxx>
#include <gp_Vec.hxx>

#include "TopoShape.h"
#include "core/ViewTool.h"
#include "core/log.h"
#include "feature/Feature.h"
#include "feature/FeatureOps.h"
#include "feature/FeatureBody.h"
#include "Sketcher/SketcherObjManager.h"
#include "Interactive/Widgets/PadTaskWidget.h"
#include "Interactive/Widgets/PadHandleSet.h"

namespace MOON
{
	namespace
	{
		/** Where a pad opened from the task bar starts: some way out, so its preview shows the
		 * shape it will make. A pad offered on a pick starts at what its handle holds instead. */
		constexpr double kDefaultLength = 10.0;

		/** The smallest length a pad may be built at. It only has to be non-zero: an extrusion of
		 * exactly zero has no direction, and the shape builder has nothing to sweep. */
		constexpr double kSmallestLength = 1.0e-3;
	}

	PadInteraction::PadInteraction(ExtrudeType p_type)
		: ShapeHelper(nullptr)
		, m_type(p_type)
		, m_handles(new PadHandleSet())
	{
		m_lengthObserver = m_handles->Forward()->AddObserver(PadTaskEvent::LengthChange, this,
			&PadInteraction::onHandleChanged);
		m_angleObserver = m_handles->Forward()->AddObserver(PadTaskEvent::AngleChange, this,
			&PadInteraction::onHandleChanged);
		SetVisible(false);
	}

	PadInteraction::PadInteraction(FeatureRef p_feature)
		: ShapeHelper(p_feature)
		, m_feature(p_feature)
		, m_handles(new PadHandleSet())
	{
		if (p_feature)
		{
			m_extrudeType = FeatureOps::ExtrudeTypeOf(p_feature);
			m_dirType = FeatureOps::ExtrudeDirType(p_feature);
		}
		m_type = p_feature && m_extrudeType == 1 ? Subtractive : Additive;
		m_lengthObserver = m_handles->Forward()->AddObserver(PadTaskEvent::LengthChange, this,
			&PadInteraction::onHandleChanged);
		m_angleObserver = m_handles->Forward()->AddObserver(PadTaskEvent::AngleChange, this,
			&PadInteraction::onHandleChanged);
		SetVisible(false);
	}

	PadInteraction::~PadInteraction()
	{
		// The observers go first, while the handle they were put on is still there: removal only
		// takes the entry out of the list, the command behind it is this object's to free.
		if (m_lengthObserver.command != nullptr)
		{
			m_handles->Forward()->RemoveObserver(m_lengthObserver.tag);
			delete m_lengthObserver.command;
			m_lengthObserver = { 0, nullptr };
		}
		if (m_angleObserver.command != nullptr)
		{
			m_handles->Forward()->RemoveObserver(m_angleObserver.tag);
			delete m_angleObserver.command;
			m_angleObserver = { 0, nullptr };
		}
		// The handles belong to the set, which goes with this object. The feature is only deleted
		// through Abort(): once committed it belongs to the body.
	}

	FeatureRef PadInteraction::GetFeature()
	{
		return m_feature;
	}

	bool PadInteraction::HasBegun() const
	{
		return m_feature != nullptr;
	}

	void PadInteraction::SetVisible(bool p_visible)
	{
		m_handles->SetActive(p_visible);
		if (!p_visible)
		{
			return;
		}
		// `SetActive` on the set turns both arrows on, and a pad grows one way unless the user says
		// otherwise: the reverse arrow is there for "double" / "symmetric", not for the single side
		// a pad starts in. It used to be switched off in Attach and switched back on here, which is
		// why two arrows appeared on a single sided pad.
		m_handles->Reverse()->setActive(m_feature != nullptr && m_dirType == 2);
	}

	void PadInteraction::SetBeginCallback(std::function<void()> p_callback)
	{
		m_onBegin = std::move(p_callback);
	}

	void PadInteraction::SetParamChangedCallback(std::function<void(Param)> p_callback)
	{
		m_onParamChanged = std::move(p_callback);
	}

	void PadInteraction::Attach(const PickReference& p_pick)
	{
		// The plane comes from the face that was picked: at this point nothing has been built, so
		// there is no feature to ask for a profile yet. The pick is a reference; the backend
		// resolves it and returns the plane without sending a shape to the UI thread.
		if (p_pick.kind != PickKind::Face || !p_pick.owner)
		{
			return;
		}
		const Geometry::GeometryResultHandle query
			= GeometryService::Get().QueryFeatureReference(
				p_pick.owner.GetGeometryHandle(),
				p_pick.reference,
				Geometry::SubShapeQueryKind::FacePlane);
		m_attachQuery.WhenReady(query, [this](AsyncGeometryResult p_async)
		{
			if (!p_async.ok || !p_async.result.ok)
			{
				return;
			}
			const Geometry::GeometryResult& result = p_async.result;
			m_offeredFromPick = true;
			m_plane = gp_Pln(gp_Ax3(
				gp_Pnt(result.point.x, result.point.y, result.point.z),
				gp_Dir(result.direction.x, result.direction.y, result.direction.z),
				gp_Dir(result.xAxis.x, result.xAxis.y, result.xAxis.z)));
			m_hasPlane = true;
			m_handles->Attach(m_plane, m_type == ExtrudeType::Additive);
			// The identity value: a pad of no length is the shape that was picked, so nothing is built
			// while only the handles are showing. The arrows are fixed-size gizmos drawn at that spot,
			// so they stay visible and grabbable all the same.
			m_handles->Forward()->setLength(0.0f);
			m_handles->Forward()->setAngle(0.0f);
			m_handles->Reverse()->setLength(static_cast<float>(kSmallestLength));
			m_handles->Reverse()->setActive(false);
			SetVisible(true);
		});
	}

	void PadInteraction::Begin()
	{
		if (m_started)
		{
			return;
		}
		if (m_feature != nullptr)
		{
			// A pad that already exists (it is being edited): nothing to build, only to show.
			startOnExisting();
			return;
		}
		FeatureRef feature = FeatureOps::Create("ExtrudeFeature", "extrude", "Pad",
			m_type == ExtrudeType::Additive ? 0 : 1);
		m_createdFeature = true;
		m_feature = feature;
		setFeature(feature);
		setGenerateShapeName("PadShape");

		// Where it grows from: the profile face, resolved the same way the panel always did it -
		// either the pad sits on the feature the picked face belongs to, or on the last sketch.
		Part::TopoShape faceShape;
		bool haveProfile = false;
		FeatureRef baseFeature;
		std::vector<std::string> subValues;
		if (ViewTool::getSelectedBasedFeature(baseFeature, subValues) && baseFeature != nullptr)
		{
			FeatureOps::SetBaseFeature(feature, baseFeature);
			FeatureOps::SetSubValues(feature, subValues);
			haveProfile = true;
			// An offered pad already has its plane from the picked face (Attach's async query);
			// do not resolve the profile shape again on the UI thread just to check it exists.
			if (!m_hasPlane)
			{
				faceShape = FeatureOps::ProfileFace(feature);
			}
		}
		else
		{
			FeatureRef sketchFeature = SketcherObjManager::instance().GetLastSketcherFeature();
			if (sketchFeature && FeatureBody::Active() != nullptr)
			{
				FeatureBody::Active()->setBaseFeatureFor(feature);
				FeatureOps::SetProfile(feature, sketchFeature);
				haveProfile = true;
				if (!m_hasPlane)
				{
					faceShape = FeatureOps::ProfileFace(feature);
				}
			}
		}
		if (!haveProfile || (!m_hasPlane && faceShape.isNull()))
		{
			CORE_WARN("[PadInteraction] there is no profile to build on");
			return;
		}

		// The plane the handles stand on: an offer has already placed them on the picked face.
		if (!m_hasPlane)
		{
			const Geometry::GeometryResult result
				= GeometryService::Get().TakeResult(
					GeometryService::Get().QueryFacePlane(faceShape.getShape()));
			if (result.ok)
			{
				m_plane = gp_Pln(gp_Ax3(
					gp_Pnt(result.point.x, result.point.y, result.point.z),
					gp_Dir(result.direction.x, result.direction.y, result.direction.z),
					gp_Dir(result.xAxis.x, result.xAxis.y, result.xAxis.z)));
				m_hasPlane = true;
			}
			else
			{
				// A face that is not a plane still says which way it faces: the normal at its
				// middle is enough to stand the handles on.
				const Geometry::GeometryResult normal
					= GeometryService::Get().TakeResult(
						GeometryService::Get().QueryFaceNormal(faceShape.getShape()));
				if (normal.ok)
				{
					m_plane = gp_Pln(
						gp_Pnt(normal.point.x, normal.point.y, normal.point.z),
						gp_Dir(normal.direction.x, normal.direction.y, normal.direction.z));
					m_hasPlane = true;
				}
			}
			if (m_hasPlane && !m_offeredFromPick)
			{
				m_handles->Attach(m_plane, m_type == ExtrudeType::Additive);
			}
		}

		if (!m_hasPlane)
		{
			CORE_WARN("[PadInteraction] the profile has no plane to build on");
			return;
		}
		m_handles->Attach(m_plane, m_type == ExtrudeType::Additive);
		if (m_offeredFromPick)
		{
			// The length the drag has already reached: the pad is built at that size, so the shape
			// grows out of the one that was picked instead of appearing at a default.
			const float forwardLength = static_cast<float>(
				std::max(static_cast<double>(m_handles->Forward()->getLength()),
					kSmallestLength));
			const float reverseLength = static_cast<float>(
				std::max(static_cast<double>(m_handles->Reverse()->getLength()),
					kSmallestLength));
			FeatureOps::SetExtrudeLengthForward(feature, forwardLength);
			FeatureOps::SetExtrudeLengthRev(feature, reverseLength);
			FeatureOps::SetExtrudeAngleForward(feature, m_handles->Forward()->getAngle());
			FeatureOps::SetExtrudeAngleRev(feature, m_handles->Reverse()->getAngle());
			m_handles->Forward()->setLength(forwardLength);
			m_handles->Reverse()->setLength(reverseLength);
		}
		else
		{
			// Started from the task bar: at its default size, so the preview shows what it makes
			// while the panel is open.
			FeatureOps::SetExtrudeLengthForward(feature, static_cast<float>(kDefaultLength));
			FeatureOps::SetExtrudeLengthRev(feature, kDefaultLength);
			FeatureOps::SetExtrudeAngleForward(feature, 0.0);
			FeatureOps::SetExtrudeAngleRev(feature, 0.0);
			m_handles->Forward()->setLength(static_cast<float>(kDefaultLength));
			m_handles->Reverse()->setLength(static_cast<float>(kDefaultLength));
		}

		syncHandleDirection();
		SetVisible(true);
		m_started = true;
		previewShape();
		if (m_onBegin)
		{
			m_onBegin();
		}
	}

	/** A pad that is already in the chain, being edited: build nothing, show its handles where its
	 * profile is and let the preview follow the panel. */
	void PadInteraction::startOnExisting()
	{
		if (m_hasPlane == false)
		{
			const Part::TopoShape faceShape = FeatureOps::ProfileFace(m_feature);
			if (!faceShape.isNull())
			{
				const Geometry::GeometryResult result
					= GeometryService::Get().TakeResult(
						GeometryService::Get().QueryFacePlane(faceShape.getShape()));
				if (result.ok)
				{
					m_plane = gp_Pln(gp_Ax3(
						gp_Pnt(result.point.x, result.point.y, result.point.z),
						gp_Dir(result.direction.x, result.direction.y, result.direction.z),
						gp_Dir(result.xAxis.x, result.xAxis.y, result.xAxis.z)));
					m_hasPlane = true;
				}
			}
		}
		if (!m_hasPlane)
		{
			return;
		}
		m_handles->Attach(m_plane, m_type == ExtrudeType::Additive);
		m_handles->Forward()->setLength(FeatureOps::ExtrudeLengthForward(m_feature));
		m_handles->Forward()->setAngle(static_cast<float>(FeatureOps::ExtrudeAngleForward(m_feature)));
		m_handles->Reverse()->setLength(static_cast<float>(FeatureOps::ExtrudeLengthRev(m_feature)));
		m_handles->Reverse()->setAngle(static_cast<float>(FeatureOps::ExtrudeAngleRev(m_feature)));
		m_handles->Reverse()->setActive(FeatureOps::ExtrudeDirType(m_feature) == 2);
		syncHandleDirection();
		SetVisible(true);
		m_started = true;
		previewShape();
	}

	void PadInteraction::Commit()
	{
		if (m_feature == nullptr)
		{
			return;
		}
		generateFinalShape();
		m_createdFeature = false;
	}

	void PadInteraction::Abort()
	{
		// The handles go whether or not anything was built: most of the time this is called while
		// the operation is only being offered - a pick that the user dropped by clicking empty
		// space - and there is no feature yet, only arrows that have to leave the screen.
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

	void PadInteraction::onHandleChanged()
	{
		// Nothing has been built yet: the drag that reaches here is the one that starts the task.
		if (m_feature == nullptr)
		{
			Begin();
			return;
		}
		FeatureOps::SetExtrudeLengthForward(m_feature, m_handles->Forward()->getLength());
		FeatureOps::SetExtrudeAngleForward(m_feature, m_handles->Forward()->getAngle());
		previewShape();
		if (m_onParamChanged)
		{
			m_onParamChanged(Length1);
		}
	}

	void PadInteraction::syncHandleDirection()
	{
		if (m_feature == nullptr || m_handles == nullptr || !m_hasPlane)
		{
			return;
		}
		const gp_Dir& normal = m_plane.Axis().Direction();
		const double baseSign = m_type == ExtrudeType::Additive ? 1.0 : -1.0;
		// Through the type's accessor: the direction is ExtrudeFeature::finalDir, kept at
		// double precision (gp_Vec), not as a float vector.
		FeatureOps::SetExtrudeDirection(m_feature,
			gp_Vec(baseSign * normal.X(), baseSign * normal.Y(), baseSign * normal.Z()));

		// The operation keeps that direction as the axis and implements "Reverse" by negating
		// the length, so the prism ends up along -finalDir while a handle set up along +finalDir
		// would point the wrong way: dragging it forward would grow the shape backwards. Mirror the
		// handle whenever the direction is reversed, keeping the length and angle the user has.
		const double handleSign = m_dirType == 1 ? -baseSign : baseSign;
		const float length = m_handles->Forward()->getLength();
		const float angle = m_handles->Forward()->getAngle();
		m_handles->Forward()->setUpDir(static_cast<float>(handleSign * normal.X()),
			static_cast<float>(handleSign * normal.Y()), static_cast<float>(handleSign * normal.Z()));
		m_handles->Reverse()->setUpDir(static_cast<float>(-handleSign * normal.X()),
			static_cast<float>(-handleSign * normal.Y()), static_cast<float>(-handleSign * normal.Z()));
		m_handles->Forward()->setLength(length);
		m_handles->Forward()->setAngle(angle);
	}

	double PadInteraction::GetNumber(Param p_param) const
	{
		if (m_feature == nullptr)
		{
			return 0.0;
		}
		switch (p_param)
		{
		case Length1: return m_handles->Forward()->getLength();
		case Angle1: return m_handles->Forward()->getAngle();
		case Length2: return m_handles->Reverse()->getLength();
		case Angle2: return m_handles->Reverse()->getAngle();
		default: return 0.0;
		}
	}

	int PadInteraction::GetChoice(Param p_param) const
	{
		if (m_feature == nullptr)
		{
			return 0;
		}
		switch (p_param)
		{
		case Mode: return m_extrudeType;
		case Direction: return m_dirType;
		default: return 0;
		}
	}

	void PadInteraction::SetNumber(Param p_param, double p_value)
	{
		if (m_feature == nullptr)
		{
			return;
		}
		switch (p_param)
		{
		case Length1:
			FeatureOps::SetExtrudeLengthForward(m_feature, static_cast<float>(p_value));
			m_handles->Forward()->setLength(static_cast<float>(p_value));
			break;
		case Angle1:
			FeatureOps::SetExtrudeAngleForward(m_feature, p_value);
			m_handles->Forward()->setAngle(static_cast<float>(p_value));
			break;
		case Length2:
			FeatureOps::SetExtrudeLengthRev(m_feature, p_value);
			m_handles->Reverse()->setLength(static_cast<float>(p_value));
			break;
		case Angle2:
			FeatureOps::SetExtrudeAngleRev(m_feature, p_value);
			m_handles->Reverse()->setAngle(static_cast<float>(p_value));
			break;
		default:
			return;
		}
		previewShape();
	}

	void PadInteraction::SetChoice(Param p_param, int p_value)
	{
		if (m_feature == nullptr)
		{
			return;
		}
		if (p_param == Mode)
		{
			m_extrudeType = p_value;
			FeatureOps::SetExtrudeTypeOf(m_feature, p_value);
			previewShape();
		}
		else if (p_param == Direction)
		{
			m_dirType = p_value;
			FeatureOps::SetExtrudeDirType(m_feature, p_value);
			// Forward/Reverse swap which side of the profile the material grows towards, so the
			// drag handle has to follow.
			syncHandleDirection();
			m_handles->Reverse()->setActive(p_value == 2);
			previewShape();
		}
	}

}
