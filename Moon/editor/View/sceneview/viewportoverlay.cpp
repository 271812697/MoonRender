#include "viewportoverlay.h"
#include "editor/View/sceneview/immediateoverlayregistry.h"

#include "renderer/SceneView.h"
#include "renderer/GizmoRenderPass.h"

#include <Core/SceneSystem/BvhService.h>
#include <Core/Rendering/GbufferPass.h>
#include <Core/Rendering/HzbBuildPass.h>
#include <Core/Rendering/EngineBufferRenderFeature.h>
#include <Rendering/Features/FrameInfoRenderFeature.h>
#include <Rendering/Overlay/Im2DRender.h>
#include <Rendering/Overlay/Im2D.h>

#include "Interactive/Im3DRenderer.h"

#include <Rendering/Overlay/FrameInfo.h>
#include "Settings/DebugSetting.h"
#include "core/log.h"


#include <cstdlib>

namespace MOON
{
	bool ViewportOverlay::s_clipDemoApplied = false;

	ViewportOverlay::ViewportOverlay() = default;

	void ViewportOverlay::BeginFrame(Editor::Panels::SceneView& p_view)
	{
		// Raw per-frame FPS / frame time, measured between consecutive frames and shown
		// without any smoothing.
		const auto now = std::chrono::steady_clock::now();
		if (m_hasLastFrame)
		{
			const double frameMs = std::chrono::duration<double, std::milli>(now - m_lastFrame).count();
			if (frameMs > 0.0)
			{
				m_fps = 1000.0 / frameMs;
				m_frameMs = frameMs;
			}
		}
		m_lastFrame = now;
		m_hasLastFrame = true;

		// The 2D draw list's frame is opened here: its objects (program, array, buffers) are
		// created through the command stream on first use, and the list is what the widgets
		// append to while the frame is recorded.
		Rendering::Overlay::Im2DRender::Instance().NewFrame();
		// The 3D overlay (the view cube, the rotation centre) is drawn in the same frame
		// when its pass is on; the pass is what decides.
		BeginGizmoFrame(p_view);
	}

	void ViewportOverlay::BeginGizmoFrame(Editor::Panels::SceneView& p_view)
	{
		if (p_view.GetRenderer().GetPass<Editor::Rendering::GizmoRenderPass>("ImRenderer").IsEnabled())
		{
			// The overlay gets the frame's facts, not the view: the camera, the viewport and the
			// input it needs to draw against, plus the framing it may ask for.
			Rendering::Overlay::FrameInfo frameInfo;
			if (auto* camera = p_view.GetCamera())
			{
				frameInfo.viewMatrix = camera->GetViewMatrix();
				frameInfo.projectionMatrix = camera->GetProjectionMatrix();
				frameInfo.projectionMode = camera->GetProjectionMode();
				const auto& cameraTransform = camera->GetTransform();
				frameInfo.cameraForward = cameraTransform.GetWorldForward();
				frameInfo.cameraUp = cameraTransform.GetWorldUp();
				frameInfo.cameraPosition = cameraTransform.GetWorldPosition();
			}
			frameInfo.input = &p_view.getInutState();
			const auto [frameWidth, frameHeight] = p_view.GetSafeSize();
			frameInfo.width = frameWidth;
			frameInfo.height = frameHeight;
			frameInfo.fitToFocus = [&p_view](const Maths::FVector3& p_direction)
			{
				p_view.FitToFocus(p_direction);
			};
			ImRenderer::instance().newFrame(frameInfo);
			ImmediateOverlayRegistry::Instance().DrawAll();
		}
	}

	void ViewportOverlay::EndOverlay2D(Editor::Panels::SceneView& p_view, ::Rendering::Context::Driver& p_driver)
	{
		// The stats are text in the same draw list the widgets use, so they belong to this half:
		// with a render thread this is the only exit the overlay has (see BeginFrame).
		DrawFrameStats(p_view);

		const auto [overlayWidth, overlayHeight] = p_view.GetSafeSize();
		Rendering::Overlay::Im2DRender::Instance().EndFrame(p_driver, overlayWidth, overlayHeight);
	}

	void ViewportOverlay::DrawFrameStats(Editor::Panels::SceneView& p_view)
	{
		if (!DebugSettings::instance().getOrDefault<bool>("showFPS", false))
		{
			return;
		}

		const auto& frameInfo =
			p_view.GetRenderer().GetFeature<Rendering::Features::FrameInfoRenderFeature>().GetFrameInfo();
		//const auto& hzb = p_view.GetRenderer().GetHzbStats();
		//const auto& hzbPass = p_view.GetRenderer().GetPass<Core::Rendering::HzbBuildPass>("HZB");
		char text[1536];
		sprintf_s(text, sizeof(text),
			"FPS %.1f\n"
			"Frame %.2f ms\n"
			"Total vertex Count %llu\n"
			"Batch Triangle Count %llu\n"
			"Triangle Count %llu\n"
			"Triangle Vertex Count %llu\n"
			"Triangle instance Count %llu\n"
			"Batch line Count %llu\n"
			"line Count %llu\n"
			"line Vertex Count %llu\n"
			"line instance Count %llu\n",
			m_fps, m_frameMs,
			(unsigned long long)frameInfo.vertexCount,
			(unsigned long long)frameInfo.batchPolyCount,
			(unsigned long long)frameInfo.polyCount,
			(unsigned long long)frameInfo.vertexPolyCount,
			(unsigned long long)frameInfo.instancePolyCount,
			(unsigned long long)frameInfo.batchLineCount,
			(unsigned long long)frameInfo.lineCount,
			(unsigned long long)frameInfo.vertexLineCount,
			(unsigned long long)frameInfo.instancelineCount
		);
		// The stats are drawn by the 2D overlay (the same draw list the widgets use), not by ImGui:
		// the module's frame has no ImGui in it, and this way the text travels the same command
		// stream as the rest of the overlay.
		auto& render2d = Rendering::Overlay::Im2DRender::Instance();
		render2d.GetDrawList().AddText(render2d.GetFont(), 18.0f,
			Rendering::Overlay::Im2D::Vec2(20.0f, 20.0f),
			Rendering::Overlay::Im2D::ColorU32(255, 255, 100, 255), text);
	}

	void ViewportOverlay::ApplyClipDemo(Editor::Panels::SceneView& p_view)
	{
		if (s_clipDemoApplied)
		{
			return;
		}
		const char* p_ratio = std::getenv("MOON_CLIP_DEMO");
		if (p_ratio == nullptr || *p_ratio == '\0')
		{
			return;
		}
		auto* bvhService = p_view.GetBvhService();
		if (bvhService == nullptr)
		{
			return;
		}
		const auto box = bvhService->GetSceneBoundingBox();
		if (!box.isValid())
		{
			return;
		}

		const float ratio = static_cast<float>(std::atof(p_ratio));
		const Maths::FVector3 center = box.center();
		const float height = box.lengthZ();
		const Maths::FVector3 normal{ 0.0f, 0.0f, 1.0f };
		const float d = center.z + ratio * height * 0.5f;

		auto& feature = p_view.GetRenderer().GetFeature<::Core::Rendering::EngineBufferRenderFeature>();
		feature.SetClipPlane(normal.x, normal.y, normal.z, -d);
		feature.EnableClip(true);
		s_clipDemoApplied = true;
		CORE_INFO("[Section] clip demo plane z = {0} (ratio {1}, bbox height {2})", d, ratio, height);
	}
}
