#include "core/component/TopoRenderAnchor.h"

#include "core/component/CTopoShape.h"

#include <Core/ECS/Actor.h>
#include <Core/ECS/Components/CMaterialRenderer.h>
#include <Core/ECS/Components/CModelRenderer.h>
#include <Core/Global/ServiceLocator.h>
#include <Core/ResourceManagement/MaterialManager.h>
#include <Core/ResourceManagement/ModelManager.h>
#include <Core/SceneSystem/Scene.h>
#include <Ecs/EntityInfoManager.h>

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
		Core::ECS::Actor& p_anchor)
	{
		auto* model = new ::Rendering::Resources::Model(p_modelName);
		p_anchor.GetComponent<Core::ECS::Components::CModelRenderer>()->SetModel(model);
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
		Anchor Create(Core::ECS::Actor& p_owner, const std::string& p_name)
		{
			Core::SceneSystem::Scene* scene = p_owner.GetScene();
			if (scene == nullptr)
			{
				CORE_WARN(
					"[TopoRenderAnchor] {0} has no scene, so it cannot be drawn", p_name);
				return Anchor();
			}

			Anchor anchor;
			anchor.faces = &scene->CreateActor(kFacesName);
			anchor.edges = &scene->CreateActor(kEdgesName);
			anchor.vertices = &scene->CreateActor(kVerticesName);

			// The Face/Edge/Vertex children are render anchors holding the batched meshes. They
			// stay visible in the TreeView so the user can select them to hide or show the whole
			// face/edge/vertex layer at once, or fit the camera to them. The topology actors
			// created by CTopoShape form the per-solid tree. Which layer each one draws is its
			// name (see LayerOf) - no component is made for it.
			for (Core::ECS::Actor* child : { anchor.faces, anchor.edges, anchor.vertices })
			{
				child->SetTag("TopoRender");
				child->SetParent(p_owner);
				child->AddComponent<Core::ECS::Components::CModelRenderer>();
				child->AddComponent<Core::ECS::Components::CMaterialRenderer>();
			}

			const std::string suffix = std::to_string(p_owner.GetID());
			MakeModel(p_name, "faces", p_name + "_faceModel" + suffix, *anchor.faces);
			MakeModel(p_name, "edges", p_name + "_edgeModel" + suffix, *anchor.edges);
			MakeModel(p_name, "vertices", p_name + "_vertexModel" + suffix, *anchor.vertices);

			// The four CAD materials are assets (CADFace / CADFaceTransparent / CADLine /
			// CADPoint under :Materials/), so the resource manager already holds the one instance
			// of each that the document shares: every shape just draws with its own instance.
			auto& faceRenderer = *anchor.faces
				->GetComponent<Core::ECS::Components::CMaterialRenderer>();
			auto& edgeRenderer = *anchor.edges
				->GetComponent<Core::ECS::Components::CMaterialRenderer>();
			auto& vertexRenderer = *anchor.vertices
				->GetComponent<Core::ECS::Components::CMaterialRenderer>();

			if (auto* faceMaterial = LoadCadMaterial(":Materials/CADFace.mat"))
			{
				faceRenderer.SetMaterialInstanceAtIndex(0, faceMaterial->CreateInstance());
			}
			if (auto* transparentMaterial = LoadCadMaterial(":Materials/CADFaceTransparent.mat"))
			{
				faceRenderer.SetMaterialInstanceAtIndex(1, transparentMaterial->CreateInstance());
			}
			if (auto* lineMaterial = LoadCadMaterial(":Materials/CADLine.mat"))
			{
				edgeRenderer.SetMaterialInstanceAtIndex(0, lineMaterial->CreateInstance());
			}
			if (auto* pointMaterial = LoadCadMaterial(":Materials/CADPoint.mat"))
			{
				vertexRenderer.SetMaterialInstanceAtIndex(0, pointMaterial->CreateInstance());
			}

			faceRenderer.UpdateMaterialList();
			edgeRenderer.UpdateMaterialList();
			vertexRenderer.UpdateMaterialList();

			// The colour the shape carries goes on the material now that there is one: the
			// component is made before these render anchors are, so a colour that arrived earlier
			// (a feature read out of a document) had nowhere to go until here.
			if (auto* topoShape = p_owner.GetComponent<Core::ECS::Components::CTopoShape>())
			{
				topoShape->ApplyColor();
			}
			return anchor;
		}

		Anchor EnsureForEntity(
			Core::SceneSystem::Scene& p_scene,
			::Ecs::Entity p_entity,
			const std::string& p_name)
		{
			Core::ECS::Actor* owner = p_scene.GetActor(p_entity);
			if (owner == nullptr)
			{
				return Anchor();
			}
			// Already there: the same three back (a recompute, a document read twice, a caller
			// that asked before). Only a shape that has none is built from scratch.
			Anchor existing = Of(*owner);
			if (existing.IsValid())
			{
				return existing;
			}
			return Create(*owner, p_name);
		}

		void ClearModels(Anchor const& p_anchor)
		{
			for (Core::ECS::Actor* child
				: { p_anchor.faces, p_anchor.edges, p_anchor.vertices })
			{
				if (child == nullptr)
				{
					continue;
				}
				if (auto* renderer
					= child->GetComponent<Core::ECS::Components::CModelRenderer>())
				{
					if (auto* model = renderer->GetModel())
					{
						model->ClearMeshes();
					}
				}
			}
		}

		Anchor Of(Core::ECS::Actor& p_owner)
		{
			Anchor anchor;
			anchor.faces = p_owner.GetChild(kFacesName);
			anchor.edges = p_owner.GetChild(kEdgesName);
			anchor.vertices = p_owner.GetChild(kVerticesName);
			return anchor;
		}

		bool LayerOf(
			Core::SceneSystem::Scene& p_scene,
			::Ecs::Entity p_entity,
			ELayer& p_layer)
		{
			// The name of the entity is the layer: the three children are made with these names,
			// Of() finds them by them and the tree shows them. That keeps the layer in a row the
			// engine already keeps per entity, instead of in a component object on an actor
			// (docs/FeatureRebuild.md stage S6).
			const std::string& name = p_scene.GetEntityInfoManager().GetName(p_entity);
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

		Core::ECS::Actor* OwnerOf(Core::ECS::Actor& p_anchor)
		{
			return p_anchor.HasParent() ? p_anchor.GetParent() : nullptr;
		}
	}
}
