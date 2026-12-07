#pragma once
#include<vector>
#include <QString>
#include <QVariant>

#include <Ecs/Entity.h>

class QWidget;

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

		/** A section for a fact kept in a manager row (or an actor handle), keyed by an entity
		 * (stage S6 of docs/FeatureRebuild.md). There is no component object to ask for a name,
		 * so the section names itself. */
		ActorPropertyComponent(::Ecs::Entity p_entity, const QString& p_name);
		virtual ~ActorPropertyComponent() ;
		virtual QString getComponentName()override;
	protected:
		::Ecs::Entity m_entity;
		QString m_rowName;
	};
}