#pragma once
#include "Interactive/EventWidget.h"
#include "Interactive/Widgets/OnViewParameters.h"
namespace MOON
{
	enum AxisTranslationEvent{
		LengthChange=1001,
		AxisTranslationEventNone
	};
	class AxisTranslationWidget: public EventWidget
	{
	public:
		AxisTranslationWidget(const std::string& name);
		virtual ~AxisTranslationWidget();
		virtual void onUpdate()override;
		void setUpOrigin(float x,float y,float z );
		void setUpDir(float x, float y, float z);
		void setUpScale(float s);
		float getLength();
		void setLength(float len);
		
		enum IntersectiveState
		{
			Stop,
			Hot,
			AxisT
		};
		virtual void onLeftMousePressed()override;
		virtual void onLeftMouseReleased()override;
		virtual void onMouseMove()override;
		/** Hot or dragging: the cursor belongs to this handle, not to what is behind it. */
		bool IsUsingMouse() const override { return mState != Stop; }
		virtual void onSetActive(bool p_flag) override;
	private:
		class Internal;
		Internal* mInternal = nullptr;
		IntersectiveState mState;

		/** The number box beside the arrow: the length can be typed instead of dragged.
		 * It is shown while the handle is hot or being dragged, and takes the keyboard
		 * when a drag starts. */
		void configureOnViewParameters();
		void updateOnViewParameter();
		/** Leaves the drag state without touching the length (enter, after a typed
		 * value). */
		void endLengthEdit();
		OnViewParameters m_onViewParameters;
	};
}
