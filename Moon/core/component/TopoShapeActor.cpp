#include "core/component/TopoShapeActor.h"
#include "core/component/TopoRenderAnchor.h"
#include <iostream>
#include "renderer/SceneView.h"
#include <Core/ResourceManagement/MaterialManager.h>
#include <Core/ECS/Components/CMaterialRenderer.h>
#include <Core/ECS/Components/CModelRenderer.h>
#include "Core/ResourceManagement/ModelManager.h"
#include "editor/UI/TreeViewPanel/treesync.h"
#include "Core/Global/ServiceLocator.h"
#include "renderer/Context.h"
#include "core/component/CTopoShape.h"
#include <Core/Global/ServiceLocator.h>
#include <Core/SceneSystem/Scene.h>
#include "TopoShape.h"
#include <Rendering/Data/Material.h>
#include "core/log.h"

namespace
{
	/** The CAD materials are assets under :Materials/; the manager owns them and loads one copy
		* per file, so a shape looks them up instead of building its own. */
	::Core::Resources::MaterialAsset* LoadCadMaterial(const std::string& p_key)
	{
		auto* material = Core::Global::ServiceLocator::Get<Core::ResourceManagement::MaterialManager>()
			.GetResource(p_key, true);
		if (material == nullptr)
		{
			CORE_WARN("[Material] the CAD material asset {} is missing", p_key);
		}
		return material;
	}
}

namespace MOON {

	TopoActor::TopoActor(const std::string&p_name , const std::string& p_tag, bool p_playing, bool addToTree) :
		Actor(0, p_name, p_tag, p_playing )
	{
		// The three render anchors - and the materials and meshes they carry - are built by
		// TopoRenderAnchor now, parameterised by the actor that owns them: that module is what
		// stage S4 moves to an entity, and it must not depend on the owner being a feature.
		auto scene = GetService(Editor::Core::Context).sceneManager.GetCurrentScene();
		m_scene = scene;
		SetID(scene->GetAvailableID());
		scene->AddActor(this);
		AddComponent<Core::ECS::Components::CTopoShape>();
		// Asked for by entity: the anchor belongs to the entity the scene shows, not to the class
		// that happens to own it (stage S4 of docs/FeatureRebuild.md).
		TopoRenderAnchor::EnsureForEntity(*scene, GetEntity(), p_name);
		if (addToTree) {
			GetTreeViewSync.Add(GetEntity());
		}
	}
	void TopoActor::ClearModel()
	{
		TopoRenderAnchor::ClearModels(TopoRenderAnchor::Of(*this));
	}

	TopoActor::~TopoActor()
	{
		//do we need remove ourself from scene?
	}

	void TopoActor::OnSerialize(tinyxml2::XMLDocument& p_doc, tinyxml2::XMLNode* p_actorsRoot)
	{
		Actor::OnSerialize(p_doc, p_actorsRoot);
	}

	void TopoActor::OnDeserialize(tinyxml2::XMLDocument& p_doc, tinyxml2::XMLNode* p_actorsRoot)
	{
		Actor::OnDeserialize(p_doc, p_actorsRoot);
	}

	void TopoActor::RemoveFromScene()
	{
		// The row the tree shows this actor as goes with it: a row outlives its actor
		// otherwise, and whoever reads the actor off such a row - renaming it, moving it,
		// deleting the chain it belongs to - would be reading freed memory.
		GetTreeViewSync.Remove(GetEntity());
		if (m_scene) {
			m_scene->RemoveActor(this);
		}		
	}
	Part::TopoShape& TopoActor::GetTopoShape()
	{
		// Resolved every time: the data lives in the Moon-side manager's row while the actor is
		// in a scene, and in the component's staging copy while it is not.
		return GetComponent<Core::ECS::Components::CTopoShape>()->GetTopoShape();
	}
	void TopoActor::setTopoShape(Part::TopoShape shape)
	{
		GetComponent<Core::ECS::Components::CTopoShape>()->GetTopoShape().setShape(shape);
		GetComponent<Core::ECS::Components::CTopoShape>()->discretizationShape();
	}
}