#pragma once
#include <QWidget>

#include <Ecs/Entity.h>

namespace Core::ECS {
	class Actor;
}
namespace MOON {

	/** The inspector of whatever is selected. It is keyed by entity: the components it shows
	 * are the rows of the scene's component stores for that entity, so nothing here has to
	 * hold on to the editor object (which may be deleted while a panel is open). */
	class PropertyWidget : public QWidget
	{
	public:
		PropertyWidget(QWidget* parent);
		~PropertyWidget();
		void setSelectedEntity(::Ecs::Entity entity);
		/** Convenience for the callers that still hold the editor object. */
		void setSelectedActor(Core::ECS::Actor* actor);
	private:
		class PropertyWidgetInternal;
		PropertyWidgetInternal* mInternal=nullptr;
	};
}
