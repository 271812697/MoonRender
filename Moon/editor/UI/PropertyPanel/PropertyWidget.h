#pragma once
#include <QWidget>

#include <Ecs/Entity.h>

namespace MOON {

	/** The inspector of whatever is selected. It is keyed by entity: the components it shows
	 * are the rows of the scene's component stores for that entity, so nothing here has to
	 * hold on to an editor object (stage C of docs/FeatureRebuild.md: there is none). */
	class PropertyWidget : public QWidget
	{
	public:
		PropertyWidget(QWidget* parent);
		~PropertyWidget();
		void setSelectedEntity(::Ecs::Entity entity);
	private:
		class PropertyWidgetInternal;
		PropertyWidgetInternal* mInternal=nullptr;
	};
}
