#pragma once

// The feature class hierarchy.
//
// A feature is the model of one modelling step: its parameters, the links to the features it
// is built from, the sub-shape references and the Part::TopoShape it produced all live here.
// It knows nothing about entities, scenes, rendering or picking: the ECS relates an entity to
// its feature through FeatureManager (feature/FeatureManager.h), and the presentation layer
// (core/component/TopoShapePresentation.h) discretizes the feature's shape and owns the
// topology entities. That keeps the feature system independent of the way the editor stores
// and draws entities.
//
// The name/tag and the pose cache are plain model values here. They are filled and kept in
// step with the entity's rows by the external bridge (core/FeatureEntity.h), never by reading
// ECS rows from this class.

#include <Maths/FMatrix4.h>
#include <Maths/FQuaternion.h>
#include <Maths/FVector3.h>
#include "core/geometry/GeometryHandles.h"
#include "TopoShape.h"

#include <cstdint>
#include <string>
#include <vector>

namespace MOON
{
	class SketcherObj;
	class FeatureBody;

	/** The pose of a feature, as a value. It is a cache of the entity's transform rows filled
	 * by the external FeatureEntity bridge; the feature classes only read it (DatumPlane and
	 * Helix use it, and Feature::applyWorldTransform applies it to a shape handed on). */
	class FeatureTransform
	{
	public:
		FeatureTransform() noexcept = default;

		void SetLocalMatrix(const Maths::FMatrix4& p_local_matrix) noexcept
		{
			m_localMatrix = p_local_matrix;
		}
		void SetLocalPosition(const Maths::FVector3& p_local_position) noexcept
		{
			m_localPosition = p_local_position;
		}
		void SetWorldPose(
			const Maths::FVector3& p_position,
			const Maths::FVector3& p_forward,
			const Maths::FVector3& p_right,
			const Maths::FVector3& p_up) noexcept
		{
			m_worldPosition = p_position;
			m_worldForward = p_forward;
			m_worldRight = p_right;
			m_worldUp = p_up;
		}
		void Reset() noexcept;

		const Maths::FMatrix4& GetLocalMatrix() const noexcept { return m_localMatrix; }
		const Maths::FVector3& GetLocalPosition() const noexcept { return m_localPosition; }
		const Maths::FVector3& GetWorldPosition() const noexcept { return m_worldPosition; }
		const Maths::FVector3& GetWorldForward() const noexcept { return m_worldForward; }
		const Maths::FVector3& GetWorldRight() const noexcept { return m_worldRight; }
		const Maths::FVector3& GetWorldUp() const noexcept { return m_worldUp; }

	private:
		Maths::FMatrix4 m_localMatrix = Maths::FMatrix4::Identity;
		Maths::FVector3 m_localPosition{ 0.0f, 0.0f, 0.0f };
		Maths::FVector3 m_worldPosition{ 0.0f, 0.0f, 0.0f };
		Maths::FVector3 m_worldForward{ 0.0f, 0.0f, -1.0f };
		Maths::FVector3 m_worldRight{ 1.0f, 0.0f, 0.0f };
		Maths::FVector3 m_worldUp{ 0.0f, 1.0f, 0.0f };
	};

	class Feature
	{
	public:
		Feature(const std::string& p_name, const std::string& p_tag);
		virtual ~Feature();
		virtual bool execute();

		// ---- identity ----------------------------------------------------------------
		// The model's name/tag. The external bridge mirrors them to the entity's info row;
		// the tree and the document read the same values.
		const std::string& GetName() const { return m_name; }
		const std::string& GetTag() const { return m_tag; }
		void SetName(const std::string& p_name) { m_name = p_name; }
		void SetTag(const std::string& p_tag) { m_tag = p_tag; }
		/** The handle the geometry task system knows this feature by. Bound while the feature is
		 * alive; commands carry the handle instead of a Feature pointer. */
		Geometry::FeatureHandle GetGeometryHandle() const noexcept { return m_geometryHandle; }

		// ---- the feature's own state --------------------------------------------------
		void setBaseFeature(Feature* f) { m_baseFeature = f; }
		Feature* getBaseFeature() { return m_baseFeature; }
		Feature* getBaseFeature() const { return m_baseFeature; }
		void setSubValues(const std::vector<std::string>& values) { subValues = values; }
		const std::vector<std::string>& getSubValues() const { return subValues; }
		const std::vector<std::vector<std::string>>& getReferenceNames() const
		{
			return m_referenceNames;
		}
		std::vector<std::vector<std::string>>& referenceNames() { return m_referenceNames; }
		void setReferenceNames(const std::vector<std::vector<std::string>>& p_names)
		{
			m_referenceNames = p_names;
		}
		FeatureBody* getBody() { return m_body; }
		const FeatureBody* getBody() const { return m_body; }
		void forgetBody();

		// ---- the shape ---------------------------------------------------------------
		// The feature owns its Part::TopoShape. execute() may rewrite it as often as a task
		// panel drags its parameters; makeDone() is the commit point and notifies the external
		// presentation through the shape-commit callback below. ShapeRevision() is a monotonic
		// commit counter kept for observers that compare revisions instead of subscribing.
		Part::TopoShape& GetTopoShape() { return m_topoShape; }
		Part::TopoShape const& GetTopoShape() const { return m_topoShape; }
		void setTopoShape(Part::TopoShape shape);
		void MarkShapeChanged() noexcept { ++m_shapeRevision; }
		std::uint64_t ShapeRevision() const noexcept { return m_shapeRevision; }

		Part::TopoShape getWorldTopoShape();
		static void applyWorldTransform(Feature& p_feature, Part::TopoShape& p_shape);
		Part::TopoShape getBaseTopoShape();
		Part::TopoShape getBaseTopoFaceShape();
		std::vector<Part::TopoShape> getBaseTopoFaceShapes();
		Part::TopoShape getBaseTopoEdgeShape();
		std::vector<Part::TopoShape> getBaseTopoEdgeShapes();
		Part::TopoShape& getPreviewShape();
		void setResultShape(Part::TopoShape p_shape);

		virtual bool isRefineActive() const { return true; }
		void refineResultShape();

		SketcherObj* findBaseSketch();
		virtual Part::TopoShape getToolShape();
		virtual bool isToolSubtractive() const { return false; }
		/** Commits a computed result: refines the shape, notifies the external shape-commit
		 * observer (the asynchronous display discretizer), then rebuilds what depends on it.
		 * No mesh/topology-entity work happens here. */
		void makeDone();

		/** Called by makeDone() after refining the result shape. It lets the external
		 * presentation start its asynchronous work without Feature knowing about entities,
		 * scenes or rendering. May be called from a worker thread; the observer is responsible
		 * for taking its scene lock before it touches ECS/scene state. */
		using ShapeCommitCallback = void(*)(Feature&);
		static void SetShapeCommitCallback(ShapeCommitCallback p_callback);

		/** The feature's pose cache, filled by the external bridge. */
		FeatureTransform transform;

	protected:
		Part::TopoShape resolveBaseSubShape(int p_index);

		Feature* m_baseFeature = nullptr;
		FeatureBody* m_body = nullptr;
		std::vector<std::string> subValues;
		std::vector<std::vector<std::string>> m_referenceNames;

	private:
		std::string m_name;
		std::string m_tag;
		Geometry::FeatureHandle m_geometryHandle;
		Part::TopoShape m_topoShape;
		Part::TopoShape m_previewShape;
		std::uint64_t m_shapeRevision = 0;
	};

	class Feature3D : public Feature
	{
	public:
		Feature3D(const std::string& p_name, const std::string& tag)
			: Feature(p_name, tag)
		{
		}
		virtual Part::TopoShape getToolShape() override;
		virtual bool isToolSubtractive() const override { return false; }
		/** The file the shape was read from, empty for a shape made here. */
		void SetSourcePath(const std::string& p_path) { m_sourcePath = p_path; }
		const std::string& GetSourcePath() const { return m_sourcePath; }
		/** Reads the file again when there is no shape; leaves a shape that is already there
		 * alone, so a recompute does not read the file again. */
		virtual bool execute() override;

	private:
		std::string m_sourcePath;
	};

	class DatumFeature : public Feature
	{
	public:
		DatumFeature(const std::string& p_name, const std::string& p_tag)
			: Feature(p_name, p_tag)
		{
		}
	};

	class ProfileFeature : public Feature
	{
	public:
		ProfileFeature(const std::string& p_name, const std::string& p_tag)
			: Feature(p_name, p_tag)
		{
		}
	};
}
