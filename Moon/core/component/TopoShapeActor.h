#pragma once
#include "core/ECS/Actor.h"
#include "core/component/CTopoShape.h"

#include <memory>
namespace Core::SceneSystem
{
	class Scene;
}
namespace Part {
	class TopoShape;
}
namespace MOON { 
	class TopoActor :public ::Core::ECS::Actor {
	public:
		TopoActor(const std::string& p_name, const std::string& p_tag, bool p_playing,bool addToTree=true);
		void ClearModel();
		virtual ~TopoActor() override;
		virtual void OnSerialize(tinyxml2::XMLDocument& p_doc, tinyxml2::XMLNode* p_actorsRoot) override;
		virtual void OnDeserialize(tinyxml2::XMLDocument& p_doc, tinyxml2::XMLNode* p_actorsRoot) override;
		void RemoveFromScene();
		Part::TopoShape& GetTopoShape();
		void setTopoShape(Part::TopoShape shape);
		/** The shape handle this actor owns. Stage S6 of docs/FeatureRebuild.md: it used to be a
		 * component in a store; now the actor makes it and holds it (see MOON::TopoShapeHandleOf). */
		Core::ECS::Components::CTopoShape* GetShapeHandle() const;
		// The shape no longer rides in ForEachComponent: the actor forwards its own callbacks.
		void OnStart() override;
		void OnUpdate(float p_deltaTime) override;
		void DetachFromScene() override;
	protected:
		// The shape is the component's data now (CTopoShape is a handle into the Moon-side
		// manager), so it is resolved on every use: a cached pointer would dangle whenever
		// the row moves between attach/detach. GetTopoShape() does that resolution.
	private:
		Core::SceneSystem::Scene* m_scene=nullptr;
		std::unique_ptr<Core::ECS::Components::CTopoShape> m_shape;
	};
}
