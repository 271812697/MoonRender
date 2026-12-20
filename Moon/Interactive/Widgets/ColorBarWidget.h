#pragma once
#include "Interactive/Screen/ScreenWidget.h"

#include <Maths/FVector4.h>

#include <string>
#include <vector>

namespace MOON
{
	
	/** A viewport overlay colour bar: a scalar range painted through a colour table,
	 * with ticks, value labels and a title.
	 *
	 * Display and interaction only. Where the range, the colours and the title come
	 * from is the caller's business: SetRange / SetColorTable / SetTitle are the whole
	 * data interface, and the bar repaints on the next frame after any of them.
	 *
	 * Interaction follows vtkScalarBarWidget: drag the bar to move it, drag one of its
	 * eight edge/corner handles to resize it, and dragging it close to a viewport edge
	 * flips it between vertical and horizontal (the flip is sticky until the bar is
	 * dragged close to another edge). The frame and handles are drawn only while the
	 * cursor is over the widget or it is being dragged. */
	class ColorBarWidget : public ScreenWidget
	{
	public:
		explicit ColorBarWidget(const std::string& p_name = "ColorBar");
		~ColorBarWidget() override;

		// ---- data set by the business layer -------------------------------------------
		/** One colour of the mapping. */
		struct ColorStop
		{
			/** Position along the range: 0 at the low end, 1 at the high end. */
			float t = 0.0f;
			Maths::FVector4 color;
		};

		/** Scalar range mapped to the low (index 0) and high ends of the colour table.
		 * Rejects a range that is not strictly increasing: the widget keeps the old
		 * range and logs, so a bad caller cannot produce a zero-length gradient. */
		void SetRange(double p_min, double p_max);
		double GetRangeMin() const { return m_min; }
		double GetRangeMax() const { return m_max; }

		/** Colours sampled evenly from the low end to the high end, RGBA in 0..1.
		 * At least two entries are required; fewer are rejected and logged. This is
		 * the simple form, equivalent to SetColorStops with positions i/(N-1). */
		void SetColorTable(const std::vector<Maths::FVector4>& p_colors);

		/** Colours with explicit positions, for a mapping whose control points are not
		 * evenly spaced (a diverging map whose neutral sits at one particular value,
		 * for instance). Positions are clamped to 0..1 and sorted; two stops may share
		 * a position, which produces a hard edge between them.
		 *
		 * The widget keeps this form internally, so the two setters are
		 * interchangeable: SetColorTable is a shortcut for evenly spaced stops. */
		void SetColorStops(std::vector<ColorStop> p_stops);
		const std::vector<ColorStop>& GetColorStops() const { return m_stops; }

		/** Text drawn beside the bar (rotated when the bar is vertical). Empty hides
		 * it. */
		void SetTitle(const std::string& p_title);
		const std::string& GetTitle() const { return m_title; }

		/** Marks p_value on the bar with an indicator line. Values outside the range
		 * are clamped to the nearer end when drawn, so the marker stays visible; the
		 * stored value is the one the caller passed. */
		void SetValue(double p_value);
		void ClearValue();
		bool HasValue() const { return m_hasValue; }
		double GetValue() const { return m_value; }

		// ---- optional presentation ----------------------------------------------------
		/** Number of labelled ticks; 0 (the default) means "as many as fit the bar". */
		void SetTickCount(int p_count);
		/** printf-style value format (for example "%.2f" or "%.1e"); empty means
		 * automatic. A format without a conversion is rejected and logged. */
		void SetLabelFormat(const std::string& p_format);

		/** Vertical (the default) or horizontal. The bar also flips itself while it is
		 * dragged near a viewport edge. */
		void SetOrientation(bool p_vertical);
		bool IsVertical() const { return m_vertical; }

	protected:
		ScreenLayout BuildLayout() const override;
		void BuildShapes(std::vector<HitShape>& p_outShapes) const override;
		void DrawContent(::Rendering::Overlay::Im2D::DrawList& p_drawList, const ScreenRect& p_rect) override;

		bool WantsCapture() const override { return true; }
		void OnDragBegin(const Rendering::Overlay::Im2D::Vec2& p_localCursor) override;
		void OnDrag(const Rendering::Overlay::Im2D::Vec2& p_localCursor) override;
		void OnDragEnd(const Rendering::Overlay::Im2D::Vec2& p_localCursor) override;
		void OnStateChanged(EScreenState p_state) override;

	private:
		/** Shape actions: the body moves, the eight handles resize the edge/corner they
		 * sit on. */
		enum EAction
		{
			Move = 0,
			ResizeNorth,
			ResizeSouth,
			ResizeWest,
			ResizeEast,
			ResizeNorthWest,
			ResizeNorthEast,
			ResizeSouthWest,
			ResizeSouthEast
		};

		struct Tick
		{
			double value = 0.0;
			std::string text;
			/** Position along the bar, 0 at the low end and 1 at the high end. */
			float t = 0.0f;
		};

		std::vector<Tick> BuildTicks(float p_barLength) const;
		std::string FormatValue(double p_value) const;
		::Rendering::Overlay::Im2D::ImU32 SampleColor(float p_t) const;

		void DrawBar(::Rendering::Overlay::Im2D::DrawList& p_drawList, const ScreenRect& p_bar) const;
		void DrawVerticalTicks(::Rendering::Overlay::Im2D::DrawList& p_drawList, const ScreenRect& p_bar,
			const std::vector<Tick>& p_ticks) const;
		void DrawHorizontalTicks(::Rendering::Overlay::Im2D::DrawList& p_drawList, const ScreenRect& p_bar,
			const std::vector<Tick>& p_ticks) const;
		/** The current value's marker, when SetValue has been called. */
		void DrawIndicator(::Rendering::Overlay::Im2D::DrawList& p_drawList, const ScreenRect& p_bar) const;
		void DrawFrame(::Rendering::Overlay::Im2D::DrawList& p_drawList, const ScreenRect& p_rect) const;

		/** Handle centre in widget local space, for handle action p_action (a
		 * Resize* value). */
		Rendering::Overlay::Im2D::Vec2 HandleCenter(int p_action, float p_width, float p_height) const;
		/** Which edge/corner a handle moves. */
		static bool IsWest(int p_action);
		static bool IsEast(int p_action);
		static bool IsNorth(int p_action);
		static bool IsSouth(int p_action);
		/** Flips the bar around its centre when the drag brought it close to an edge. */
		void ApplyAutoOrientation(ScreenRect& p_rect, float p_viewWidth, float p_viewHeight);
		void CommitRect(const ScreenRect& p_rect, float p_viewWidth, float p_viewHeight);

	private:
		double m_min = 0.0;
		double m_max = 1.0;
		/** Canonical mapping: both setters end up here. */
		std::vector<ColorStop> m_stops;
		std::string m_title;
		int m_tickCount = 0;
		std::string m_labelFormat;
		bool m_vertical = true;

		/** Current scalar value, and whether the indicator is on. */
		double m_value = 0.0;
		bool m_hasValue = false;

		/** The bar's placement as a fraction of the viewport, so it keeps its relative
		 * position and size when the view is resized. The defaults sit on the right,
		 * below the navigation cube. */
		float m_x = 0.85f;
		float m_y = 0.26f;
		float m_width = 0.10f;
		float m_height = 0.64f;

		ScreenRect m_dragStartRect;
		Rendering::Overlay::Im2D::Vec2 m_dragStartCursor{ 0.0f, 0.0f };
		int m_dragAction = Move;
	};
}
