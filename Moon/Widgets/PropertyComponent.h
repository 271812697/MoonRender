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
	/** One section of the inspector: a fact kept in a manager row, keyed by an entity
	 * (stage C of docs/FeatureRebuild.md - there is no object to ask for a name, so the
	 * section names itself). */
	class EntityPropertyComponent :public PropertyComponent
	{
	public:

		EntityPropertyComponent(::Ecs::Entity p_entity, const QString& p_name);
		virtual ~EntityPropertyComponent() ;
		virtual QString getComponentName()override;
	protected:
		::Ecs::Entity m_entity;
		QString m_rowName;
	};
}