#include "core/component/TopoShapeActor.h"
#include "core/component/TopoRenderAnchor.h"
#include <iostream>
#include "renderer/SceneView.h"
#include <Core/ResourceManagement/MaterialManager.h>
#include <Ecs/MaterialOps.h>
#include <Ecs/RenderableOps.h>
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
		// The shape handle belongs to the actor (stage S6 of docs/FeatureRebuild.md): it is not a
		// component any more, so the actor makes it and takes its row in the Moon-side manager.
		m_shape = std::make_unique<Core::ECS::Components::CTopoShape>(*this);
		m_shape->OnAttachToScene(*scene);
		// The shape used to be a component, and adding it started it. It is a handle of the actor
		// now and nothing else starts it, so a sketch kept the default opaque grey: its start is
		// what gives it the translucent colour it is drawn with (see CTopoShape::OnStart).
		m_shape->OnStart();
		// Asked for by entity: the anchor belongs to the entity the scene shows, not to the class
		// that happens to own it (stage S4 of docs/FeatureRebuild.md).
		TopoRenderAnchor::EnsureForEntity(*scene, GetEntity(), p_name);
		if (addToTree) {
			GetTreeViewSync.Add(GetEntity());
		}
	}
	Core::ECS::Components::CTopoShape* TopoActor::GetShapeHandle() const
	{
		return m_shape.get();
	}

	Core::ECS::Components::CTopoShape* MOON::TopoShapeHandleOf(::Core::ECS::Actor* p_actor)
	{
		// The handle is not in a store any more: it is a member of the TopoActor, so the actor has
		// to be asked (stage S6 of docs/FeatureRebuild.md).
		auto* topoActor = dynamic_cast<TopoActor*>(p_actor);
		return topoActor != nullptr ? topoActor->GetShapeHandle() : nullptr;
	}

	void TopoActor::OnStart()
	{
		if (m_shape) { m_shape->OnStart(); }
		Actor::OnStart();
	}

	void TopoActor::OnUpdate(float p_deltaTime)
	{
		if (m_shape) { m_shape->OnUpdate(p_deltaTime); }
		Actor::OnUpdate(p_deltaTime);
	}

	void TopoActor::DetachFromScene()
	{
		if (m_shape) { m_shape->OnDetachFromScene(); }
		Actor::DetachFromScene();
	}

	void TopoActor::ClearModel()
	{
		if (m_scene != nullptr)
		{
			TopoRenderAnchor::ClearModels(*m_scene, TopoRenderAnchor::Of(*m_scene, GetEntity()));
		}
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
		return GetShapeHandle()->GetTopoShape();
	}
	void TopoActor::setTopoShape(Part::TopoShape shape)
	{
		GetShapeHandle()->GetTopoShape().setShape(shape);
		GetShapeHandle()->discretizationShape();
	}
}