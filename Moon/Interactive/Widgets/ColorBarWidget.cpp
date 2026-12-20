#include "Interactive/Widgets/ColorBarWidget.h"

#include "core/log.h"

#include <Rendering/Overlay/Im2D.h>
#include <Rendering/Overlay/Im2DRender.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace Im2D = ::Rendering::Overlay::Im2D;

namespace MOON
{
	namespace
	{
		/** Space between the widget rectangle and the content, in pixels. */
		constexpr float kPadding = 6.0f;
		/** Length of the tick mark and the gap before its label. */
		constexpr float kTickLength = 5.0f;
		constexpr float kLabelGap = 4.0f;
		/** Room reserved for the rotated title on the right of a vertical bar, and for
		 * the horizontal title above a horizontal one. */
		constexpr float kVerticalTitleExtent = 20.0f;
		constexpr float kTitleGap = 4.0f;
		constexpr float kTitleFontSize = 15.0f;
		constexpr float kLabelFontSize = 14.0f;
		/** The bar itself: at most this wide, so the gradient does not read as a
		 * coloured rectangle, and at least wide enough to see. */
		constexpr float kBarMinThickness = 12.0f;
		constexpr float kBarMaxThickness = 28.0f;
		/** One gradient quad every this many pixels would band; 96 steps over the
		 * usual bar height is smooth and still a trivial amount of geometry. */
		constexpr int kGradientSteps = 96;
		/** Minimum distance between two labels; the tick count is derived from it. */
		constexpr float kMinLabelSpacing = 28.0f;
		/** Half size of a resize handle, in pixels. */
		constexpr float kHandleHalfExtent = 4.0f;
		/** The widget cannot be resized below this; the content stops fitting well
		 * before it. Kept per orientation because the two layouts reserve their space
		 * on different axes. */
		constexpr float kMinWidthVertical = 110.0f;
		constexpr float kMinHeightVertical = 160.0f;
		constexpr float kMinWidthHorizontal = 180.0f;
		constexpr float kMinHeightHorizontal = 90.0f;

		const Im2D::ImU32 kFrameColor = Im2D::ColorU32(205, 205, 205, 200);
		const Im2D::ImU32 kHandleFill = Im2D::ColorU32(235, 235, 235, 230);
		const Im2D::ImU32 kHandleHot = Im2D::ColorU32(255, 210, 90, 255);
		const Im2D::ImU32 kHandleBorder = Im2D::ColorU32(20, 20, 20, 190);
		const Im2D::ImU32 kLabelColor = Im2D::ColorU32(232, 232, 232, 240);
		const Im2D::ImU32 kTextShadow = Im2D::ColorU32(0, 0, 0, 150);
		const Im2D::ImU32 kTickColor = Im2D::ColorU32(190, 190, 190, 220);
		const Im2D::ImU32 kBarBorder = Im2D::ColorU32(20, 20, 20, 180);
		const Im2D::ImU32 kIndicator = Im2D::ColorU32(255, 205, 90, 255);
		const Im2D::ImU32 kIndicatorBorder = Im2D::ColorU32(30, 30, 30, 220);
		const Im2D::ImU32 kIndicatorShadow = Im2D::ColorU32(0, 0, 0, 180);
	}

	ColorBarWidget::ColorBarWidget(const std::string& p_name) : ScreenWidget(p_name)
	{
		// An optional overlay: the business layer enables it after it has something to
		// show (SetRange/SetColorTable/SetTitle), so a fresh document does not get a
		// colour bar with meaningless numbers on it.
		setActive(false);
		SetZOrder(20.0f);

		// A neutral cool-warm table, the same shape the reference implementation
		// starts with. Overwritten by SetColorTable / SetColorStops when the caller has
		// a real one.
		m_stops = {
			ColorStop{ 0.0f, Maths::FVector4(0.23f, 0.30f, 0.75f, 1.0f) },
			ColorStop{ 0.5f, Maths::FVector4(0.87f, 0.87f, 0.87f, 1.0f) },
			ColorStop{ 1.0f, Maths::FVector4(0.71f, 0.02f, 0.15f, 1.0f) }
		};
	}

	ColorBarWidget::~ColorBarWidget() = default;

	void ColorBarWidget::SetRange(double p_min, double p_max)
	{
		if (!(p_min < p_max))
		{
			CORE_WARN(
				"[ColorBar] ignoring a range whose low end ({}) is not below its high end ({})",
				p_min,
				p_max);
			return;
		}
		m_min = p_min;
		m_max = p_max;
	}

	void ColorBarWidget::SetColorTable(const std::vector<Maths::FVector4>& p_colors)
	{
		if (p_colors.size() < 2)
		{
			CORE_WARN(
				"[ColorBar] a colour table needs at least two entries; {} given",
				p_colors.size());
			return;
		}
		m_stops.clear();
		m_stops.reserve(p_colors.size());
		const float last = static_cast<float>(p_colors.size() - 1);
		for (size_t i = 0; i < p_colors.size(); ++i)
		{
			m_stops.push_back(ColorStop{ static_cast<float>(i) / last, p_colors[i] });
		}
	}

	void ColorBarWidget::SetColorStops(std::vector<ColorStop> p_stops)
	{
		if (p_stops.size() < 2)
		{
			CORE_WARN(
				"[ColorBar] a colour table needs at least two entries; {} given",
				p_stops.size());
			return;
		}

		bool clamped = false;
		for (ColorStop& stop : p_stops)
		{
			const float t = std::clamp(stop.t, 0.0f, 1.0f);
			clamped = clamped || (t != stop.t);
			stop.t = t;
		}
		if (clamped)
		{
			CORE_WARN("[ColorBar] colour stop positions outside 0..1 were clamped");
		}
		// Stops may share a position on purpose (a hard edge), so the sort has to be
		// stable and must not deduplicate.
		std::stable_sort(
			p_stops.begin(),
			p_stops.end(),
			[](const ColorStop& p_left, const ColorStop& p_right) { return p_left.t < p_right.t; });
		m_stops = std::move(p_stops);
	}

	void ColorBarWidget::SetTitle(const std::string& p_title)
	{
		m_title = p_title;
	}

	void ColorBarWidget::SetValue(double p_value)
	{
		m_value = p_value;
		m_hasValue = true;
	}

	void ColorBarWidget::ClearValue()
	{
		m_hasValue = false;
	}

	void ColorBarWidget::SetTickCount(int p_count)
	{
		m_tickCount = std::max(0, p_count);
	}

	void ColorBarWidget::SetLabelFormat(const std::string& p_format)
	{
		// A format is handed to printf: an entry without a conversion has nothing to
		// substitute, and %s would read the double as a pointer.
		if (!p_format.empty()
			&& (p_format.find('%') == std::string::npos
				|| p_format.find("%s") != std::string::npos))
		{
			CORE_WARN("[ColorBar] ignoring label format '{}': it needs one numeric conversion", p_format);
			return;
		}
		m_labelFormat = p_format;
	}

	void ColorBarWidget::SetOrientation(bool p_vertical)
	{
		if (m_vertical == p_vertical)
		{
			return;
		}
		// Keep the footprint: a bar turned on its side should occupy the rectangle the
		// old one did, only rotated.
		m_vertical = p_vertical;
		std::swap(m_width, m_height);
		m_x = std::clamp(m_x, 0.0f, std::max(0.0f, 1.0f - m_width));
		m_y = std::clamp(m_y, 0.0f, std::max(0.0f, 1.0f - m_height));
		MarkGeometryDirty();
	}

	ScreenLayout ColorBarWidget::BuildLayout() const
	{
		// The placement is kept as a fraction of the viewport, so it follows a resize
		// instead of drifting off the edge. Resolve() runs every frame (see
		// ScreenWidget::EnsureGeometry), which is what keeps the fraction honest.
		const Rendering::Overlay::Im2D::Vec2 viewport = GetViewportSize();
		ScreenLayout layout;
		layout.anchor = EScreenAnchor::TopLeft;
		layout.offset = Rendering::Overlay::Im2D::Vec2(m_x * viewport.x, m_y * viewport.y);
		layout.size = Rendering::Overlay::Im2D::Vec2(m_width * viewport.x, m_height * viewport.y);
		return layout;
	}

	void ColorBarWidget::BuildShapes(std::vector<HitShape>& p_outShapes) const
	{
		const Rendering::Overlay::Im2D::Vec2 viewport = GetViewportSize();
		const float width = std::max(1.0f, m_width * viewport.x);
		const float height = std::max(1.0f, m_height * viewport.y);

		// The body first: the handles are added after it, and ScreenWidget picks the
		// last shape that contains the cursor, so a handle wins over the body it sits
		// on.
		HitShape body;
		body.type = HitShape::EType::Rect;
		body.action = Move;
		body.center = Rendering::Overlay::Im2D::Vec2(width * 0.5f, height * 0.5f);
		body.halfExtent = Rendering::Overlay::Im2D::Vec2(width * 0.5f, height * 0.5f);
		body.pickMode = HitShape::EPickMode::Fill;
		p_outShapes.push_back(body);

		for (int action = ResizeNorth; action <= ResizeSouthEast; ++action)
		{
			HitShape handle;
			handle.type = HitShape::EType::Rect;
			handle.action = action;
			handle.center = HandleCenter(action, width, height);
			handle.halfExtent = Rendering::Overlay::Im2D::Vec2(kHandleHalfExtent, kHandleHalfExtent);
			handle.pad = 2.0f;
			handle.pickMode = HitShape::EPickMode::Fill;
			p_outShapes.push_back(handle);
		}
	}

	Rendering::Overlay::Im2D::Vec2 ColorBarWidget::HandleCenter(int p_action, float p_width, float p_height) const
	{
		switch (p_action)
		{
		case ResizeNorth:     return Rendering::Overlay::Im2D::Vec2(p_width * 0.5f, 0.0f);
		case ResizeSouth:     return Rendering::Overlay::Im2D::Vec2(p_width * 0.5f, p_height);
		case ResizeWest:      return Rendering::Overlay::Im2D::Vec2(0.0f, p_height * 0.5f);
		case ResizeEast:      return Rendering::Overlay::Im2D::Vec2(p_width, p_height * 0.5f);
		case ResizeNorthWest: return Rendering::Overlay::Im2D::Vec2(0.0f, 0.0f);
		case ResizeNorthEast: return Rendering::Overlay::Im2D::Vec2(p_width, 0.0f);
		case ResizeSouthWest: return Rendering::Overlay::Im2D::Vec2(0.0f, p_height);
		case ResizeSouthEast: return Rendering::Overlay::Im2D::Vec2(p_width, p_height);
		default:              return Rendering::Overlay::Im2D::Vec2(p_width * 0.5f, p_height * 0.5f);
		}
	}

	bool ColorBarWidget::IsWest(int p_action)
	{
		return p_action == ResizeWest
			|| p_action == ResizeNorthWest
			|| p_action == ResizeSouthWest;
	}

	bool ColorBarWidget::IsEast(int p_action)
	{
		return p_action == ResizeEast
			|| p_action == ResizeNorthEast
			|| p_action == ResizeSouthEast;
	}

	bool ColorBarWidget::IsNorth(int p_action)
	{
		return p_action == ResizeNorth
			|| p_action == ResizeNorthWest
			|| p_action == ResizeNorthEast;
	}

	bool ColorBarWidget::IsSouth(int p_action)
	{
		return p_action == ResizeSouth
			|| p_action == ResizeSouthWest
			|| p_action == ResizeSouthEast;
	}

	void ColorBarWidget::OnDragBegin(const Rendering::Overlay::Im2D::Vec2& p_localCursor)
	{
		(void)p_localCursor;
		m_dragStartRect = GetScreenRect();
		m_dragStartCursor = GetCursor();
		const HitShape* shape = GetHotShapePtr();
		m_dragAction = shape != nullptr ? shape->action : Move;
	}

	void ColorBarWidget::OnDrag(const Rendering::Overlay::Im2D::Vec2& p_localCursor)
	{
		(void)p_localCursor;
		const Rendering::Overlay::Im2D::Vec2 viewport = GetViewportSize();
		if (viewport.x < 2.0f || viewport.y < 2.0f)
		{
			return;
		}
		const Rendering::Overlay::Im2D::Vec2 cursor = GetCursor();
		const Rendering::Overlay::Im2D::Vec2 delta(cursor.x - m_dragStartCursor.x, cursor.y - m_dragStartCursor.y);

		if (m_dragAction == Move)
		{
			ScreenRect moved = m_dragStartRect;
			moved.x += delta.x;
			moved.y += delta.y;
			ApplyAutoOrientation(moved, viewport.x, viewport.y);
			CommitRect(moved, viewport.x, viewport.y);
			return;
		}

		ScreenRect resized = m_dragStartRect;
		float left = resized.x;
		float top = resized.y;
		float right = resized.x + resized.w;
		float bottom = resized.y + resized.h;
		if (IsWest(m_dragAction))
		{
			left += delta.x;
		}
		if (IsEast(m_dragAction))
		{
			right += delta.x;
		}
		if (IsNorth(m_dragAction))
		{
			top += delta.y;
		}
		if (IsSouth(m_dragAction))
		{
			bottom += delta.y;
		}

		const float minWidth = m_vertical ? kMinWidthVertical : kMinWidthHorizontal;
		const float minHeight = m_vertical ? kMinHeightVertical : kMinHeightHorizontal;
		if (right - left < minWidth)
		{
			if (IsWest(m_dragAction))
			{
				left = right - minWidth;
			}
			else
			{
				right = left + minWidth;
			}
		}
		if (bottom - top < minHeight)
		{
			if (IsNorth(m_dragAction))
			{
				top = bottom - minHeight;
			}
			else
			{
				bottom = top + minHeight;
			}
		}

		resized = ScreenRect{ left, top, right - left, bottom - top };
		CommitRect(resized, viewport.x, viewport.y);
	}

	void ColorBarWidget::OnDragEnd(const Rendering::Overlay::Im2D::Vec2& p_localCursor)
	{
		(void)p_localCursor;
		MarkGeometryDirty();
	}

	void ColorBarWidget::ApplyAutoOrientation(ScreenRect& p_rect, float p_viewWidth, float p_viewHeight)
	{
		// vtkScalarBarRepresentation's rule: a bar whose centre is clearly closer to a
		// side than to the other axis takes that side's orientation. The 0.2 and the
		// extra term on the other axis keep it from flickering around the diagonal.
		const float cx = (p_rect.x + p_rect.w * 0.5f) / p_viewWidth;
		const float cy = (p_rect.y + p_rect.h * 0.5f) / p_viewHeight;
		const float horizontalDistance = std::fabs(cx - 0.5f);
		const float verticalDistance = std::fabs(cy - 0.5f);

		bool vertical = m_vertical;
		if (horizontalDistance > 0.2f + verticalDistance)
		{
			vertical = true;
		}
		else if (verticalDistance > 0.2f + horizontalDistance)
		{
			vertical = false;
		}
		if (vertical == m_vertical)
		{
			return;
		}

		// Turn the footprint around its centre, so the bar does not jump away from
		// the cursor while it is being dragged.
		const float centerX = p_rect.x + p_rect.w * 0.5f;
		const float centerY = p_rect.y + p_rect.h * 0.5f;
		std::swap(p_rect.w, p_rect.h);
		p_rect.x = centerX - p_rect.w * 0.5f;
		p_rect.y = centerY - p_rect.h * 0.5f;
		m_vertical = vertical;
	}

	void ColorBarWidget::CommitRect(const ScreenRect& p_rect, float p_viewWidth, float p_viewHeight)
	{
		const float minWidth = std::min(
			m_vertical ? kMinWidthVertical : kMinWidthHorizontal, p_viewWidth);
		const float minHeight = std::min(
			m_vertical ? kMinHeightVertical : kMinHeightHorizontal, p_viewHeight);

		ScreenRect rect = p_rect;
		rect.w = std::clamp(rect.w, minWidth, std::max(minWidth, p_viewWidth));
		rect.h = std::clamp(rect.h, minHeight, std::max(minHeight, p_viewHeight));
		rect.x = std::clamp(rect.x, 0.0f, std::max(0.0f, p_viewWidth - rect.w));
		rect.y = std::clamp(rect.y, 0.0f, std::max(0.0f, p_viewHeight - rect.h));

		m_x = rect.x / p_viewWidth;
		m_y = rect.y / p_viewHeight;
		m_width = rect.w / p_viewWidth;
		m_height = rect.h / p_viewHeight;
		MarkGeometryDirty();
	}

	void ColorBarWidget::OnStateChanged(EScreenState p_state)
	{
		if (p_state != EScreenState::Hot)
		{
			//SetHoverCursor(ImGuiMouseCursor_Arrow);
			return;
		}
		const HitShape* shape = GetHotShapePtr();
		if (shape == nullptr)
		{
			//SetHoverCursor(ImGuiMouseCursor_Arrow);
			return;
		}

		switch (shape->action)
		{
		case ResizeNorth:
		case ResizeSouth:
			//SetHoverCursor(ImGuiMouseCursor_ResizeNS);
			break;
		case ResizeWest:
		case ResizeEast:
			//SetHoverCursor(ImGuiMouseCursor_ResizeEW);
			break;
		case ResizeNorthEast:
		case ResizeSouthWest:
			//SetHoverCursor(ImGuiMouseCursor_ResizeNESW);
			break;
		case ResizeNorthWest:
		case ResizeSouthEast:
			//SetHoverCursor(ImGuiMouseCursor_ResizeNWSE);
			break;
		case Move:
		default:
			//SetHoverCursor(ImGuiMouseCursor_ResizeAll);
			break;
		}
	}

	std::string ColorBarWidget::FormatValue(double p_value) const
	{
		char buffer[64] = {};
		if (m_labelFormat.empty())
		{
			std::snprintf(buffer, sizeof(buffer), "%.3g", p_value);
		}
		else
		{
			std::snprintf(buffer, sizeof(buffer), m_labelFormat.c_str(), p_value);
		}
		return buffer;
	}

	std::vector<ColorBarWidget::Tick> ColorBarWidget::BuildTicks(float p_barLength) const
	{
		std::vector<Tick> ticks;
		const double range = m_max - m_min;
		if (!(range > 0.0) || !(p_barLength > 0.0f))
		{
			return ticks;
		}

		int targetCount = m_tickCount;
		if (targetCount <= 0)
		{
			targetCount = static_cast<int>(std::ceil(p_barLength / kMinLabelSpacing));
		}
		targetCount = std::clamp(targetCount, 2, 16);

		// A "nice" step (1, 2 or 5 times a power of ten), so labels land on values a
		// reader expects instead of on raw range/count fractions.
		const double rawStep = range / static_cast<double>(std::max(1, targetCount - 1));
		const double magnitude = std::pow(10.0, std::floor(std::log10(rawStep)));
		const double residual = rawStep / magnitude;
		const double step = magnitude
			* (residual <= 1.0 ? 1.0 : residual <= 2.0 ? 2.0 : residual <= 5.0 ? 5.0 : 10.0);

		const double epsilon = step * 1e-9;
		const double first = std::ceil((m_min - epsilon) / step) * step;
		for (double value = first; value <= m_max + epsilon; value += step)
		{
			// Avoid "-0" on the label of a value that is zero up to rounding.
			const double shown = std::fabs(value) < step * 1e-6 ? 0.0 : value;
			Tick tick;
			tick.value = shown;
			tick.text = FormatValue(shown);
			tick.t = static_cast<float>((shown - m_min) / range);
			ticks.push_back(std::move(tick));
		}
		return ticks;
	}

	Im2D::ImU32 ColorBarWidget::SampleColor(float p_t) const
	{
		if (m_stops.empty())
		{
			return Im2D::ColorU32(1.0f, 1.0f, 1.0f, 1.0f);
		}
		if (m_stops.size() == 1)
		{
			const Maths::FVector4& color = m_stops.front().color;
			return Im2D::ColorU32(color.x, color.y, color.z, color.w);
		}

		const float t = std::clamp(p_t, 0.0f, 1.0f);
		// First stop strictly above t; at or below the first stop the low colour is
		// constant, and past the last one the high colour is.
		const auto high = std::upper_bound(
			m_stops.begin(),
			m_stops.end(),
			t,
			[](float p_value, const ColorStop& p_stop) { return p_value < p_stop.t; });
		if (high == m_stops.begin())
		{
			const Maths::FVector4& color = m_stops.front().color;
			return Im2D::ColorU32(color.x, color.y, color.z, color.w);
		}
		if (high == m_stops.end())
		{
			const Maths::FVector4& color = m_stops.back().color;
			return Im2D::ColorU32(color.x, color.y, color.z, color.w);
		}

		const ColorStop& lowStop = *(high - 1);
		const ColorStop& highStop = *high;
		if (!(highStop.t > lowStop.t))
		{
			// Two stops at the same position: the later one wins, which is what makes
			// a hard edge possible.
			const Maths::FVector4& color = highStop.color;
			return Im2D::ColorU32(color.x, color.y, color.z, color.w);
		}

		const float fraction = (t - lowStop.t) / (highStop.t - lowStop.t);
		const auto mix = [fraction](float p_low, float p_high) {
			return std::clamp(p_low + (p_high - p_low) * fraction, 0.0f, 1.0f);
		};
		return Im2D::ColorU32(
			mix(lowStop.color.x, highStop.color.x),
			mix(lowStop.color.y, highStop.color.y),
			mix(lowStop.color.z, highStop.color.z),
			mix(lowStop.color.w, highStop.color.w));
	}

	void ColorBarWidget::DrawContent(Im2D::DrawList& p_drawList, const ScreenRect& p_rect)
	{
		if (p_rect.w <= 1.0f || p_rect.h <= 1.0f)
		{
			return;
		}
		Im2D::Font& font = ::Rendering::Overlay::Im2DRender::Instance().GetFont();

		const bool vertical = m_vertical;
		const float barLength = vertical
			? p_rect.h - 2.0f * kPadding
			: p_rect.w - 2.0f * kPadding;
		const std::vector<Tick> ticks = BuildTicks(barLength);

		float widestLabel = 0.0f;
		for (const Tick& tick : ticks)
		{
			widestLabel = std::max(
				widestLabel,
				Im2D::DrawList::CalcTextSize(font, kLabelFontSize, tick.text.c_str()).x);
		}

		ScreenRect bar;
		const float labelHalf = kLabelFontSize * 0.5f;
		if (vertical)
		{
			const float titleExtent = m_title.empty() ? 0.0f : kVerticalTitleExtent + kTitleGap;
			const float labelExtent = widestLabel + kTickLength + kLabelGap;
			const float available = p_rect.w - 2.0f * kPadding - labelExtent - titleExtent;
			// Keep the end labels clear of the resize handles: the topmost label is
			// centred on the bar's top, so the bar has to start below the handle.
			const float topInset = kPadding + kHandleHalfExtent + labelHalf + 1.0f;
			bar = ScreenRect{
				p_rect.x + kPadding,
				p_rect.y + topInset,
				std::clamp(available, kBarMinThickness, kBarMaxThickness),
				std::max(1.0f, p_rect.h - 2.0f * topInset) };
		}
		else
		{
			const float titleExtent = m_title.empty() ? 0.0f : kTitleFontSize + kTitleGap;
			const float labelExtent = kTickLength + kLabelGap + kLabelFontSize
				+ kHandleHalfExtent + 2.0f;
			const float sideInset = kPadding + widestLabel * 0.5f + 2.0f;
			bar = ScreenRect{
				p_rect.x + sideInset,
				p_rect.y + kPadding + titleExtent,
				std::max(1.0f, p_rect.w - 2.0f * sideInset),
				std::clamp(
					p_rect.h - 2.0f * kPadding - titleExtent - labelExtent,
					kBarMinThickness,
					kBarMaxThickness) };
		}

		DrawBar(p_drawList, bar);
		if (vertical)
		{
			DrawVerticalTicks(p_drawList, bar, ticks);
		}
		else
		{
			DrawHorizontalTicks(p_drawList, bar, ticks);
		}
		DrawIndicator(p_drawList, bar);

		if (!m_title.empty())
		{
			if (vertical)
			{
				// The title reads bottom to top beside the bar: rotate the baseline by
				// -90 degrees and centre its length on the bar.
				const float textLength = Im2D::DrawList::CalcTextSize(
					font, kTitleFontSize, m_title.c_str()).x;
				const Rendering::Overlay::Im2D::Vec2 origin(
					p_rect.x + p_rect.w - 4.0f,
					p_rect.y + p_rect.h * 0.5f + textLength * 0.5f);
				Im2D::AddTextRotated(
					p_drawList,
					font,
					kTitleFontSize,
					Im2D::Transform(Rendering::Overlay::Im2D::Vec2(origin.x + 1.0f, origin.y + 1.0f), -90.0f),
					kTextShadow,
					m_title.c_str());
				Im2D::AddTextRotated(
					p_drawList,
					font,
					kTitleFontSize,
					Im2D::Transform(origin, -90.0f),
					kLabelColor,
					m_title.c_str());
			}
			else
			{
				const Im2D::Vec2 origin(p_rect.x + kPadding, p_rect.y + kPadding);
				p_drawList.AddText(
					font,
					kTitleFontSize,
					Im2D::Vec2(origin.x + 1.0f, origin.y + 1.0f),
					kTextShadow,
					m_title.c_str());
				p_drawList.AddText(
					font,
					kTitleFontSize,
					origin,
					kLabelColor,
					m_title.c_str());
			}
		}

		DrawFrame(p_drawList, p_rect);
	}

	void ColorBarWidget::DrawBar(Im2D::DrawList& p_drawList, const ScreenRect& p_bar) const
	{
		if (m_vertical)
		{
			for (int step = 0; step < kGradientSteps; ++step)
			{
				const float t0 = static_cast<float>(step) / kGradientSteps;
				const float t1 = static_cast<float>(step + 1) / kGradientSteps;
				const float y0 = p_bar.y + p_bar.h * (1.0f - t1);
				const float y1 = p_bar.y + p_bar.h * (1.0f - t0);
				const Im2D::ImU32 top = SampleColor(t1);
				const Im2D::ImU32 bottom = SampleColor(t0);
				p_drawList.AddRectFilledMultiColor(
					Im2D::Vec2(p_bar.x, y0),
					Im2D::Vec2(p_bar.x + p_bar.w, y1),
					top, top, bottom, bottom);
			}
		}
		else
		{
			for (int step = 0; step < kGradientSteps; ++step)
			{
				const float t0 = static_cast<float>(step) / kGradientSteps;
				const float t1 = static_cast<float>(step + 1) / kGradientSteps;
				const float x0 = p_bar.x + p_bar.w * t0;
				const float x1 = p_bar.x + p_bar.w * t1;
				const Im2D::ImU32 left = SampleColor(t0);
				const Im2D::ImU32 right = SampleColor(t1);
				p_drawList.AddRectFilledMultiColor(
					Im2D::Vec2(x0, p_bar.y),
					Im2D::Vec2(x1, p_bar.y + p_bar.h),
					left, right, right, left);
			}
		}

		p_drawList.AddRect(
			Im2D::Vec2(p_bar.x, p_bar.y),
			Im2D::Vec2(p_bar.x + p_bar.w, p_bar.y + p_bar.h),
			kBarBorder,
			0.0f,
			1.0f);
	}

	void ColorBarWidget::DrawVerticalTicks(Im2D::DrawList& p_drawList, const ScreenRect& p_bar,
		const std::vector<Tick>& p_ticks) const
	{
		Im2D::Font& font = ::Rendering::Overlay::Im2DRender::Instance().GetFont();
		for (const Tick& tick : p_ticks)
		{
			const float y = p_bar.y + p_bar.h * (1.0f - tick.t);
			p_drawList.AddLineH(
				p_bar.x + p_bar.w,
				p_bar.x + p_bar.w + kTickLength,
				y,
				kTickColor);
			const float labelX = p_bar.x + p_bar.w + kTickLength + kLabelGap;
			const float labelY = y - kLabelFontSize * 0.5f;
			p_drawList.AddText(
				font,
				kLabelFontSize,
				Im2D::Vec2(labelX + 1.0f, labelY + 1.0f),
				kTextShadow,
				tick.text.c_str());
			p_drawList.AddText(
				font,
				kLabelFontSize,
				Im2D::Vec2(labelX, labelY),
				kLabelColor,
				tick.text.c_str());
		}
	}

	void ColorBarWidget::DrawHorizontalTicks(Im2D::DrawList& p_drawList, const ScreenRect& p_bar,
		const std::vector<Tick>& p_ticks) const
	{
		Im2D::Font& font = ::Rendering::Overlay::Im2DRender::Instance().GetFont();
		for (const Tick& tick : p_ticks)
		{
			const float x = p_bar.x + p_bar.w * tick.t;
			p_drawList.AddLineV(
				x,
				p_bar.y + p_bar.h,
				p_bar.y + p_bar.h + kTickLength,
				kTickColor);
			const float textWidth = Im2D::DrawList::CalcTextSize(
				font, kLabelFontSize, tick.text.c_str()).x;
			const float labelX = x - textWidth * 0.5f;
			const float labelY = p_bar.y + p_bar.h + kTickLength + 2.0f;
			p_drawList.AddText(
				font,
				kLabelFontSize,
				Im2D::Vec2(labelX + 1.0f, labelY + 1.0f),
				kTextShadow,
				tick.text.c_str());
			p_drawList.AddText(
				font,
				kLabelFontSize,
				Im2D::Vec2(labelX, labelY),
				kLabelColor,
				tick.text.c_str());
		}
	}

	void ColorBarWidget::DrawIndicator(Im2D::DrawList& p_drawList, const ScreenRect& p_bar) const
	{
		if (!m_hasValue)
		{
			return;
		}
		const double range = m_max - m_min;
		if (!(range > 0.0))
		{
			return;
		}
		// Out-of-range values are pinned to the end of the bar rather than hidden: a
		// value that left the range is still worth showing at the side it left by.
		const float t = std::clamp(
			static_cast<float>((m_value - m_min) / range), 0.0f, 1.0f);

		if (m_vertical)
		{
			const float y = p_bar.y + p_bar.h * (1.0f - t);
			const Im2D::Vec2 left(p_bar.x - 3.0f, y);
			const Im2D::Vec2 right(p_bar.x + p_bar.w + 3.0f, y);
			p_drawList.AddLine(left, right, kIndicatorShadow, 3.0f);
			p_drawList.AddLine(left, right, kIndicator, 1.5f);

			// The arrow sits on the side the tick labels are not on, so the marker
			// reads even where the bar's own colour is close to the indicator's.
			const Im2D::Vec2 tip(p_bar.x - 1.0f, y);
			const Im2D::Vec2 base(p_bar.x - 12.0f, y);
			p_drawList.AddTriangleFilled(
				Im2D::Vec2(base.x, y - 5.0f),
				tip,
				Im2D::Vec2(base.x, y + 5.0f),
				kIndicator);
			p_drawList.AddTriangle(
				Im2D::Vec2(base.x, y - 5.0f),
				tip,
				Im2D::Vec2(base.x, y + 5.0f),
				kIndicatorBorder,
				1.0f);
			return;
		}

		const float x = p_bar.x + p_bar.w * t;
		const Im2D::Vec2 top(x, p_bar.y - 3.0f);
		const Im2D::Vec2 bottom(x, p_bar.y + p_bar.h + 3.0f);
		p_drawList.AddLine(top, bottom, kIndicatorShadow, 3.0f);
		p_drawList.AddLine(top, bottom, kIndicator, 1.5f);

		const Im2D::Vec2 tip(x, p_bar.y + p_bar.h + 1.0f);
		const Im2D::Vec2 base(x, p_bar.y + p_bar.h + 12.0f);
		p_drawList.AddTriangleFilled(
			Im2D::Vec2(base.x - 5.0f, base.y),
			Im2D::Vec2(base.x + 5.0f, base.y),
			tip,
			kIndicator);
		p_drawList.AddTriangle(
			Im2D::Vec2(base.x - 5.0f, base.y),
			Im2D::Vec2(base.x + 5.0f, base.y),
			tip,
			kIndicatorBorder,
			1.0f);
	}

	void ColorBarWidget::DrawFrame(Im2D::DrawList& p_drawList, const ScreenRect& p_rect) const
	{
		if (GetState() == EScreenState::Stop)
		{
			return;
		}

		p_drawList.AddRect(
			Im2D::Vec2(p_rect.x, p_rect.y),
			Im2D::Vec2(p_rect.x + p_rect.w, p_rect.y + p_rect.h),
			kFrameColor,
			0.0f,
			1.0f);

		const float width = std::max(1.0f, p_rect.w);
		const float height = std::max(1.0f, p_rect.h);
		const int hot = HotShapeIndex();
		for (int action = ResizeNorth; action <= ResizeSouthEast; ++action)
		{
			const Rendering::Overlay::Im2D::Vec2 local = HandleCenter(action, width, height);
			const float cx = p_rect.x + local.x;
			const float cy = p_rect.y + local.y;
			const Im2D::ImU32 fill = hot == action ? kHandleHot : kHandleFill;
			p_drawList.AddRectFilled(
				Im2D::Vec2(cx - kHandleHalfExtent, cy - kHandleHalfExtent),
				Im2D::Vec2(cx + kHandleHalfExtent, cy + kHandleHalfExtent),
				fill);
			p_drawList.AddRect(
				Im2D::Vec2(cx - kHandleHalfExtent, cy - kHandleHalfExtent),
				Im2D::Vec2(cx + kHandleHalfExtent, cy + kHandleHalfExtent),
				kHandleBorder,
				0.0f,
				1.0f);
		}
	}
}
