#pragma once
#include "feature/FeatureRef.h"
#include "editor/UI/TaskPanel/ParamTaskDialog.h"
#include "editor/UI/TaskPanel/ShapeHelper.h"
#include "editor/UI/TaskPanel/GeometryResultCallbacks.h"
#include "feature/TransformMode.h"
#include <Maths/FVector3.h>
#include <vector>
namespace MOON {
	class LinearPatternTask : public ParamTaskDialog,public ShapeHelper
	{
		Q_OBJECT
	public:
		explicit LinearPatternTask(
			QWidget* parent = nullptr,
			TransformMode mode = TransformMode::Feature,
			FeatureRef feature = nullptr
		);
		virtual ~LinearPatternTask()override;

		virtual QVariant getParamValue(const QString& propertyName)override;
		virtual void setParamValue(const QString& propertyName, const QVariant& value)override;
		virtual void clickOk() override;
		virtual void clickApply() override;
		virtual void clickCancel() override;
	protected:
		/** A straight edge picked as the direction of the pattern. */
		virtual void onSelectEdge(const PickReference& p_edge) override;
		/** A planar face picked as the direction: its normal is used. */
		virtual void onSelectFace(const PickReference& p_face) override;
	private:
		/** Draws the preview again, picking the preview material that fits what the
		 * pattern does to the shape below it. */
		void refreshPreview();
		/** Applies a direction returned by the async edge/face reference query. */
		void applyPickedDirection(const Maths::FVector3& p_direction);
		class Internal;
		Internal* mInternal = nullptr;
		/** The async direction lookup of the last picked edge or face. */
		GeometryQuerySubscription m_pickQuery;
	};
}
