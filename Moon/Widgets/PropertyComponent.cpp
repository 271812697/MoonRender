#pragma once
#include "Widgets/PropertyComponent.h"
#include "Widgets/Property.h"
namespace MOON {
	PropertyComponent::PropertyComponent()
	{
	}
	PropertyComponent::~PropertyComponent()
	{	
		for (auto prop : mProperties) {
			delete prop;
		}
	}
	void PropertyComponent::addProperty(WidgetProperty* prop)
	{
		if (prop) {
			mProperties.push_back(prop);
		}
	}
	std::vector<WidgetProperty*>& PropertyComponent::getProperties()
	{
		return mProperties;
	}

	QVariant PropertyComponent::getPropertyValue(const QString& propertyName) {
		return QVariant();
	}
	void PropertyComponent::setPropertyValue(const QString& propertyName, const QVariant& value) {

	}
	void PropertyComponent::updateWidgetValue()
	{
		for (auto prop : mProperties) {
			prop->updateWidgetValue(getPropertyValue(prop->getPropertyName()));
		}
	}
	QString PropertyComponent::getComponentName()
	{
		return QString::fromStdString("Empty");
	}
	EntityPropertyComponent::EntityPropertyComponent(::Ecs::Entity p_entity, const QString& p_name)
		: m_entity(p_entity), m_rowName(p_name)
	{
	}
	EntityPropertyComponent::~EntityPropertyComponent()
	{
	}
	QString EntityPropertyComponent::getComponentName()
	{
		// A section names itself: there is no component object to ask (stage S6).
		return m_rowName;
	}
}