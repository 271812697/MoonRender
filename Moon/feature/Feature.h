#pragma once

// The feature class hierarchy.
//
// A feature is the model of one modelling step: its parameters, the links to the features it
// is built from, its sub-shape references and the recompute/preview scratch shapes live here.
// The committed Part::TopoShape is NOT a feature member: makeDone() hands the pending result
// to the entity's CTopoShape row in TopoShapeManager (through the external FeatureEntity
// bridge). FeatureManager relates an entity to its Feature; presentation reads only
// TopoShapeManager, so it can draw feature, direct-modelling, cleanup and preview shapes by
// exactly the same path.
//
// The name/tag and the pose cache are plain model values here. They are filled and kept in
// step with the entity's rows by the external bridge (core/FeatureEntity.h), never by reading
// ECS rows from this class.

#include <Maths/FMatrix4.h>
#include <Maths/FQuaternion.h>
#include <Maths/FVector3.h>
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

		// ---- recompute scratch and preview -----------------------------------------
		// execute() writes the candidate result to the pending scratch via setResultShape()
		// (or GetPendingShape()). makeDone() refines it and commits it to TopoShapeManager,
		// after which the scratch is cleared. getPreviewShape() is the optional tool overlay
		// shown by task panels; it is never the entity's committed shape.
		Part::TopoShape& GetPendingShape() noexcept { m_hasPendingShape = true; return m_pendingShape; }
		Part::TopoShape const& GetPendingShape() const noexcept { return m_pendingShape; }
		bool HasPendingShape() const noexcept { return m_hasPendingShape; }
		void SetPendingShape(Part::TopoShape shape);
		void ClearPendingShape();
		void setResultShape(Part::TopoShape p_shape);

		Part::TopoShape getWorldTopoShape();
		static void applyWorldTransform(Feature& p_feature, Part::TopoShape& p_shape);
		Part::TopoShape getBaseTopoShape();
		Part::TopoShape getBaseTopoFaceShape();
		std::vector<Part::TopoShape> getBaseTopoFaceShapes();
		Part::TopoShape getBaseTopoEdgeShape();
		std::vector<Part::TopoShape> getBaseTopoEdgeShapes();
		Part::TopoShape& getPreviewShape();

		virtual bool isRefineActive() const { return true; }
		void refineResultShape();

		SketcherObj* findBaseSketch();
		virtual Part::TopoShape getToolShape();
		virtual bool isToolSubtractive() const { return false; }
		/** Commits a computed result: refines the pending scratch, hands it to the entity's
		 * CTopoShape in TopoShapeManager and rebuilds the dependent features. Display
		 * discretization is not part of it - TopoShapeView picks up the new CTopoShape
		 * revision. */
		void makeDone();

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
		/// Recompute scratch only. Cleared after a successful commit; never displayed directly.
		Part::TopoShape m_pendingShape;
		bool m_hasPendingShape = false;
		/// Optional tool/preview shape shown by task panels, never an entity's committed shape.
		Part::TopoShape m_previewShape;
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
