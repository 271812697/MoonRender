#include "core/component/TopoRenderAnchor.h"

#include <Core/Engine.h>
#include "core/component/TopoShapeView.h"

#include <Ecs/MaterialOps.h>
#include <Ecs/RenderableOps.h>
#include <Core/Global/ServiceLocator.h>
#include <Core/ResourceManagement/MaterialManager.h>
#include <Core/ResourceManagement/ModelManager.h>
#include <Ecs/Scene.h>
#include <Ecs/EntityInfoManager.h>
#include <Ecs/EntityInfoOps.h>

#include <Rendering/Data/Material.h>

#include "core/log.h"

namespace
{
	/** The CAD materials are assets under :Materials/; the manager owns them and loads one copy
	 * per file, so a shape looks them up instead of building its own. */
	::Core::Resources::MaterialAsset* LoadCadMaterial(const std::string& p_key)
	{
		auto* material =
			Core::Global::ServiceLocator::Get<Core::ResourceManagement::MaterialManager>()
				.GetResource(p_key, true);
		if (material == nullptr)
		{
			CORE_WARN("[Material] the CAD material asset {} is missing", p_key);
		}
		return material;
	}

	/// The model a layer draws through, registered under a name that carries the owner's id.
	::Rendering::Resources::Model* MakeModel(
		const std::string& p_ownerName,
		const char* p_layer,
		const std::string& p_modelName,
		Ecs::Scene& p_scene,
		::Ecs::Entity p_anchor)
	{
		auto* model = new ::Rendering::Resources::Model(p_modelName);
		// The model goes on the entity's renderable row (stage S6 of docs/FeatureRebuild.md):
		// the row is made on demand, and there is no component object to ask.
		Ecs::SetModel(p_scene, p_anchor, model);
		Core::Global::ServiceLocator::Get<Core::ResourceManagement::ModelManager>()
			.RegisterResource(p_modelName, model);
		(void)p_ownerName;
		(void)p_layer;
		return model;
	}
}

namespace MOON
{
	namespace TopoRenderAnchor
	{
		/** Builds the three children for an owner entity and gives them their meshes and
		 * materials. File-local: what the callers ask for is EnsureForEntity, which is
		 * idempotent; this is the "make them" half of it. */
		Anchor MakeAnchor(
			Core::Engine& p_engine,
			Ecs::Scene& p_scene,
			::Ecs::Entity p_owner,
			const std::string& p_name)
		{
			const auto createChild = [&p_engine, &p_scene](const char* p_childName)
			{
				::Ecs::Entity const child = p_engine.CreateEntity(p_childName);
				p_scene.AddEntity(child);
				return child;
			};
			Anchor anchor;
			anchor.faces = createChild(kFacesName);
			anchor.edges = createChild(kEdgesName);
			anchor.vertices = createChild(kVerticesName);

			// The Face/Edge/Vertex children are render anchors holding the batched meshes. They
			// stay visible in the TreeView so the user can select them to hide or show the whole
			// face/edge/vertex layer at once, or fit the camera to them. The topology actors
			// created by TopoShapeView form the per-solid tree. Which layer each one draws is its
			// name (see LayerOf) - no component is made for it.
			// The children are rows now: the tag is the info manager, the parent the transform
			// manager (stage C of docs/FeatureRebuild.md).
			::Ecs::EntityInfoManager& infos = p_scene.GetManagers().GetEntityInfoManager();
			for (const ::Ecs::Entity child : { anchor.faces, anchor.edges, anchor.vertices })
			{
				infos.SetTag(child, "TopoRender");
				::Ecs::SetParent(p_scene, child, p_owner);
			}

			// The model names carry the owner's entity: a shape's face mesh and its edge mesh
			// must not collide with another shape's (stage C: the entity is what is unique, the
			// editor object behind it is being deleted).
			const std::string suffix = std::to_string(p_owner.getId());
			MakeModel(p_name, "faces", p_name + "_faceModel" + suffix, p_scene, anchor.faces);
			MakeModel(p_name, "edges", p_name + "_edgeModel" + suffix, p_scene, anchor.edges);
			MakeModel(p_name, "vertices", p_name + "_vertexModel" + suffix, p_scene, anchor.vertices);

			// The four CAD materials are assets (CADFace / CADFaceTransparent / CADLine /
			// CADPoint under :Materials/), so the resource manager already holds the one instance
			// of each that the document shares: every shape just draws with its own instance.
			if (auto* faceMaterial = LoadCadMaterial(":Materials/CADFace.mat"))
			{
				Ecs::SetMaterialInstanceAtIndex(p_scene, anchor.faces, 0, faceMaterial->CreateInstance());
			}
			if (auto* transparentMaterial = LoadCadMaterial(":Materials/CADFaceTransparent.mat"))
			{
				Ecs::SetMaterialInstanceAtIndex(p_scene, anchor.faces, 1, transparentMaterial->CreateInstance());
			}
			if (auto* lineMaterial = LoadCadMaterial(":Materials/CADLine.mat"))
			{
				Ecs::SetMaterialInstanceAtIndex(p_scene, anchor.edges, 0, lineMaterial->CreateInstance());
			}
			if (auto* pointMaterial = LoadCadMaterial(":Materials/CADPoint.mat"))
			{
				Ecs::SetMaterialInstanceAtIndex(p_scene, anchor.vertices, 0, pointMaterial->CreateInstance());
			}

			// The colour the shape carries goes on the material now that there is one: the
			// component is made before these render anchors are, so a colour that arrived earlier
			// (a feature read out of a document) had nowhere to go until here.
			// The colour lives on the shape handle, which the Moon-side actor owns for now.
			if (auto* topoShape = MOON::TopoShapeHandleOf(p_scene, p_owner))
			{
				topoShape->ApplyColor();
			}
			return anchor;
		}
		Anchor EnsureForEntity(
			Core::Engine& p_engine,
			Ecs::Scene& p_scene,
			::Ecs::Entity p_entity,
			const std::string& p_name)
		{
			if (!p_scene.HasEntity(p_entity))
			{
				return Anchor();
			}
			// Already there: the same three back (a recompute, a document read twice, a caller
			// that asked before). Only a shape that has none is built from scratch.
			Anchor existing = Of(p_scene, p_entity);
			if (existing.IsValid())
			{
				return existing;
			}
			return MakeAnchor(p_engine, p_scene, p_entity, p_name);
		}

		void ClearModels(Ecs::Scene& p_scene, Anchor const& p_anchor)
		{
			for (const ::Ecs::Entity child : { p_anchor.faces, p_anchor.edges, p_anchor.vertices })
			{
				if (child.isNull())
				{
					continue;
				}
				if (auto* model = Ecs::ModelOf(p_scene, child))
				{
					model->ClearMeshes();
				}
			}
		}

		Anchor Of(Ecs::Scene& p_scene, ::Ecs::Entity p_entity)
		{
			// The children are found by name in the transform hierarchy, and what Anchor carries
			// is their entities (the tree and the picking pass work with those).
			// Stage C of docs/FeatureRebuild.md: the entity is what the caller has.
			Anchor anchor;
			if (p_entity.isNull())
			{
				return anchor;
			}
			::Ecs::EntityInfoManager& infos = p_scene.GetManagers().GetEntityInfoManager();
			for (const ::Ecs::Entity child : ::Ecs::ChildrenOf(p_scene, p_entity))
			{
				const std::string& name = infos.GetName(child);
				if (name == kFacesName)
				{
					anchor.faces = child;
				}
				else if (name == kEdgesName)
				{
					anchor.edges = child;
				}
				else if (name == kVerticesName)
				{
					anchor.vertices = child;
				}
			}
			return anchor;
		}

		bool LayerOf(
			Ecs::Scene& p_scene,
			::Ecs::Entity p_entity,
			ELayer& p_layer)
		{
			// The name of the entity is the layer: the three children are made with these names,
			// Of() finds them by them and the tree shows them. That keeps the layer in a row the
			// engine already keeps per entity, instead of in a component object on an actor
			// (docs/FeatureRebuild.md stage S6).
			const std::string& name = p_scene.GetManagers().GetEntityInfoManager().GetName(p_entity);
			if (name == kFacesName)
			{
				p_layer = ELayer::Faces;
				return true;
			}
			if (name == kEdgesName)
			{
				p_layer = ELayer::Edges;
				return true;
			}
			if (name == kVerticesName)
			{
				p_layer = ELayer::Vertices;
				return true;
			}
			return false;
		}

	}
}
