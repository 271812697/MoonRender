#pragma once
#include<vector>
#include <QString>
#include <QVariant>

#include <Ecs/Entity.h>

class QWidget;
namespace Core::ECS::Components
{
	class AComponent;
}
namespace MOON {
	class WidgetProperty;
	class PropertyComponent
	{
	public:
		PropertyComponent();
		virtual ~PropertyComponent();
		void addProperty(WidgetProperty* prop);
		std::vector<WidgetProperty*>&getProperties();

		/** A component can render itself as one custom widget instead of a flat list of
		 * properties (the material component uses the same grouped form as the material
		 * designer). The panel only calls this once, right after construction. */
		virtual QWidget* createCustomWidget(QWidget* p_parent) { (void)p_parent; return nullptr; }

		virtual QVariant getPropertyValue(const QString& propertyName);
		virtual void setPropertyValue(const QString& propertyName, const QVariant& value);
		void updateWidgetValue();
		virtual QString getComponentName();
	protected:
		std::vector<WidgetProperty*>mProperties;
	};
	class ActorPropertyComponent :public PropertyComponent
	{
	public:
		/** The component form: a section for an object the actor carries. */
		ActorPropertyComponent(Core::ECS::Components::AComponent* comp) ;
		/** The row form (stage S6 of docs/FeatureRebuild.md): a section for a fact kept in a
		 * manager row, keyed by an entity. There is no component object to ask for a name, so
		 * the section names itself. */
		ActorPropertyComponent(::Ecs::Entity p_entity, const QString& p_name);
		virtual ~ActorPropertyComponent() ;
		virtual QString getComponentName()override;
	protected:
		Core::ECS::Components::AComponent * component=nullptr;
		/// Set for a row section; null for a component section.
		::Ecs::Entity m_entity;
		QString m_rowName;
	};
}