#pragma once
#include "feature/FeatureRef.h"
#include "editor/UI/TaskPanel/ParamTaskDialog.h"
#include "editor/UI/TaskPanel/ShapeHelper.h"
#include "editor/UI/TaskPanel/GeometryResultCallbacks.h"
namespace MOON {
	enum RevolutionType
	{
		ReAdditive,
		ReSubtractive
	};
	class RevolutionTask : public ParamTaskDialog, public ShapeHelper
	{
	public:
		explicit RevolutionTask(RevolutionType type ,QWidget* parent = nullptr, FeatureRef feature = nullptr);
		~RevolutionTask();
		virtual QVariant getParamValue(const QString& propertyName);
		virtual void setParamValue(const QString& propertyName, const QVariant& value);
		virtual void clickOk() override;
		virtual void clickApply() override;
		virtual void clickCancel() override;
	protected:
		virtual void onSelectEdge(const PickReference& p_edge) override;
	private:
		void onAngleChange();
		bool initilized = false;
		class Internal;
		Internal* mInternal = nullptr;
		GeometryQuerySubscription m_pickQuery;
	};
}
