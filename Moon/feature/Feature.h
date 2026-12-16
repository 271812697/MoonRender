#pragma once

// The feature class hierarchy. A feature is its own object again: the parameters, the links,
// the sub-shape references and the behaviour live here (in the derived classes), not in ECS
// component rows. The ECS knows a feature only through its entity and the FeatureManager
// (feature/FeatureManager.h): Entity -> Feature*.
//
// The entity still carries the feature's presentation in the scene: its pose is the entity's
// TransformManager row, its name/tag the EntityInfoManager row, and its shape the
// CTopoShape handle EcsContext keeps for the entity. Those are scene facts; the feature system
// reads and writes them through this base class, the same way the old Feature did through
// TopoActor/Actor.

#include <Ecs/Entity.h>

#include <Maths/FMatrix4.h>
#include <Maths/FQuaternion.h>
#include <Maths/FVector3.h>

#include "TopoShape.h"

#include <string>
#include <vector>

namespace Core { class Engine; }
namespace Ecs { class Scene; }

namespace MOON
{
	class SketcherObj;
	class FeatureBody;
	class Feature;

	/** A non-owning view of a feature's entity pose, in the shape the feature classes used to
	 * get from Actor::transform. It resolves the transform row on every access, by entity. */
	class FeatureTransform
	{
	public:
		FeatureTransform() noexcept = default;
		explicit FeatureTransform(Feature* p_owner) noexcept : m_owner(p_owner) {}

		void Bind(Feature* p_owner) noexcept { m_owner = p_owner; }

		Maths::FMatrix4 GetLocalMatrix() const;
		Maths::FVector3 GetLocalPosition() const;
		Maths::FVector3 GetWorldPosition() const;
		Maths::FVector3 GetWorldForward() const;
		Maths::FVector3 GetWorldRight() const;
		Maths::FVector3 GetWorldUp() const;

	private:
		Feature* m_owner = nullptr;
	};

	class Feature
	{
	public:
		Feature(const std::string& p_name, const std::string& p_tag);
		virtual ~Feature();
		virtual bool execute();

		// ---- the entity and what the scene says about it ---------------------------------
		::Ecs::Entity GetEntity() const { return m_entity; }
		Ecs::Scene* GetScene() const { return m_scene; }
		Core::Engine* GetEngine() const { return m_engine; }
		const std::string& GetName() const;
		const std::string& GetTag() const;
		void SetName(const std::string& p_name);
		void SetTag(const std::string& p_tag);
		bool IsSelfActive() const;
		bool IsActive() const;
		void SetActive(bool p_active);
		/** Takes the render object out of the scene (its render anchors and topology entities
		 * go with it). The feature object itself is not deleted here. */
		void RemoveFromScene();

		// ---- the feature's own state -----------------------------------------------------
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

		// ---- the shape --------------------------------------------------------------------
		/** The shape of the feature's entity (the CTopoShape handle / TopoShapeManager row). */
		Part::TopoShape& GetTopoShape();
		Part::TopoShape const& GetTopoShape() const;
		void setTopoShape(Part::TopoShape shape);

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
		void makeDone();

		/** The entity's pose, in the shape the old Actor::transform had. */
		FeatureTransform transform;

	protected:
		Part::TopoShape resolveBaseSubShape(int p_index);

		Feature* m_baseFeature = nullptr;
		FeatureBody* m_body = nullptr;
		std::vector<std::string> subValues;
		std::vector<std::vector<std::string>> m_referenceNames;

	private:
		bool hasInTree = false;
		Part::TopoShape m_previewShape;
		::Ecs::Entity m_entity;
		Core::Engine* m_engine = nullptr;
		Ecs::Scene* m_scene = nullptr;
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
		DatumFeature(const std::string& p_name, const std::string& tag)
			: Feature(p_name, tag)
		{
		}
	};

	class ProfileFeature : public Feature
	{
	public:
		ProfileFeature(const std::string& p_name, const std::string& tag)
			: Feature(p_name, tag)
		{
		}
	};
}
