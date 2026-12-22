#include <Ecs/MaterialOps.h>
#include <Ecs/RenderableOps.h>
#include <Core/Engine.h>
#include <Core/SceneSystem/BvhService.h>
#include <Core/SceneSystem/Intersection.h>
#include "DebugSceneRenderer.h"
#include "GridRenderPass.h"
#include "PickingRenderPass.h"
#include "Core/Global/ServiceLocator.h"
#include <Core/SceneSystem/SceneManager.h>
#include <Rendering/Geometry/bvh.h>
#include <Rendering/Resources/Mesh.h>
#include "SceneView.h"
#include "editor/parsescene.h"   // EnsureViewportLights
#include "Settings/DebugSetting.h"
#include "core/FeatureEntity.h"
#include "core/component/TopoShapePresentation.h"
#include "renderer/GizmoRenderPass.h"
#include "Interactive/Widgets/ClipPlane.h"
#include "Interactive/Screen/ScreenOverlayRegistry.h"
#include "core/component/TopoShapeView.h"
#include "Interactive/Im3DRenderer.h"
#include "core/log.h"
#include <iostream>
#include <algorithm>
#include <cmath>
#include <tracy/Tracy.hpp>

static Maths::FVector3 GetSpherePosition(float a, float b, float radius) {
	float elevation = a / 180.0 * 3.14159265;
	float azimuth = b / 180.0 * 3.14159265;
	return Maths::FVector3(cos(elevation) * sin(azimuth), sin(elevation), cos(elevation) * cos(azimuth)) * radius;
}
namespace
{
	/** A sphere that can be framed.
	 *
	 * A mesh gets its bounds from whoever built it, and that is not always the same
	 * frame: the line batch of a topology shape computes them on a job thread, so a
	 * fit that runs right after a document was read can see a sphere that is not
	 * filled in yet. Merging that one into the fit produces a camera move whose
	 * target is not finite - which is dropped, leaving the view where it was - so a
	 * sphere without a usable radius is left out instead. */
	bool IsFrameable(const ::Rendering::Geometry::BoundingSphere& p_sphere)
	{
		return p_sphere.radius > 0.0f
			&& std::isfinite(p_sphere.radius)
			&& std::isfinite(p_sphere.position.x)
			&& std::isfinite(p_sphere.position.y)
			&& std::isfinite(p_sphere.position.z);
	}

	/** Orientation that looks along p_dir with the world up, falling back to +X
	 * when looking straight up or down, where "up" would be degenerate. This is
	 * how a direction based fit (a click on a view cube face) gets its roll. */
	Maths::FQuaternion PoseForDirection(const Maths::FVector3& p_dir)
	{
		const float pi = 3.14159265359f;
		const float angle = Maths::FVector3::AngleBetween(p_dir, { 0, 1, 0 });
		const Maths::FVector3 up =
			(angle < FLT_EPSILON || std::abs(angle - pi) < FLT_EPSILON) ?
			Maths::FVector3(1, 0, 0) : Maths::FVector3(0, 1, 0);
		return Maths::FQuaternion::LookAt(p_dir, up);
	}

}

Editor::Panels::SceneView::SceneView
(
	const std::string& p_title)
	: AViewControllable(p_title, *::Core::Global::ServiceLocator::Get<Editor::Core::Context>().driver),
	m_sceneManager(::Core::Global::ServiceLocator::Get<Editor::Core::Context>().sceneManager)
{
	RegService(Editor::Panels::SceneView, *this);
	// The module's camera stays out of the mouse while an editor overlay is dragging something:
	// the editor owns that state, so it installs the query (see CameraController).
	m_cameraController.SetInputCaptureQuery([] { return MOON::ScreenOverlayRegistry::Instance().IsCapturing(); });
	m_renderer = std::make_unique<Editor::Rendering::DebugSceneRenderer>(*::Core::Global::ServiceLocator::Get<Editor::Core::Context>().driver);
	m_camera.SetFar(5000.0f);
	m_fallbackMaterial.SetMaterial(::Core::Global::ServiceLocator::Get<Editor::Core::Context>().shaderManager[":Shaders\\Unlit.shader"]);
	m_fallbackMaterial.SetProperty("u_Diffuse", Maths::FVector4{ 1.f, 0.f, 1.f, 1.0f });
	m_fallbackMaterial.SetProperty("u_DiffuseMap", static_cast<::Rendering::Resources::Texture*>(nullptr));
}

void Editor::Panels::SceneView::Update(float p_deltaTime)
{
	AViewControllable::Update(p_deltaTime);
	// The hover highlight is an entity id, and the entity behind it can be gone by the time this
	// frame runs (the click that deletes the selection, a document reload). It used to be cleared
	// through a static "actor destroyed" event; the id's generation answers the same question now
	// (stage C of docs/FeatureRebuild.md).
	if (!m_highlightedEntity.isNull() && !::Ecs::IsAlive(m_highlightedEntity))
	{
		m_highlightedEntity = ::Ecs::Entity{};
	}
	// Ahead of the early returns below: a pending fit belongs to the scene, not to the light
	// rig, and a scene that has no rig yet still has to be framed.
	TickRequestedFit();
	// A viewport is updated while no project is open too (the start page, right after a project is
	// closed): there is no scene to tick then, and nothing below has one to work on either.
	::Ecs::Scene* const scene = GetScene();
	if (scene == nullptr) {
		::MOON::TopoShapePresentation::Instance().Update(p_deltaTime);
		return;
	}
	GetService(Editor::Core::Context).engine.Update(p_deltaTime);
	// The engine only owns the rows; drop the members whose id the deferred destroy took.
	scene->Gc();
	// The feature pose cache and the topology presentation are Moon-side, so the engine's
	// update cannot reach them: refresh the poses that modelling reads, then tick the shape
	// handles (mesh rebuilds, domain colours, hover/selection overlays) here.
	::MOON::FeatureEntity::SyncAllPoses();
	::MOON::TopoShapePresentation::Instance().Update(p_deltaTime);
	// The rig is part of what a viewport needs, not of how the scene was loaded: a .moon document
	// is built by MoonDocument::open, which never went through the scene parser that used to be
	// the only place creating it, so those documents were drawn with the directional light alone.
	// Idempotent, so a scene that already has it is left untouched.
	::MOON::EnsureViewportLights(m_sceneManager.GetEngine(), GetScene());
	// The rig is moved through the transform columns: the lights are entities of the scene,
	// and where they stand is a row - the editor object that used to be asked for its
	// transform is not part of moving a light.
	::Ecs::Entity headLight = scene->FindEntityByName("HeadLight");
	if (headLight.isNull()) {
		return;
	}
	::Ecs::TransformManager& transforms = scene->GetManagers().GetTransformManager();
	transforms.SetWorldPosition(transforms.GetInstance(headLight), m_camera.GetPosition());
	if (HasSelectedEntity()) {
		// The light rig is a set of named actors of the scene, and one of them being the
		// selection is what keeps it where the user put it instead of on the rig.
		const std::string& name =
			GetScene()->GetManagers().GetEntityInfoManager().GetName(GetSelectedEntity());
		if (name == "PointLight1" || name == "PointLight2" || name == "PointLight3" || name == "PointLight4") {
			return;
		}
	}

	// The rig turns with the camera, so whatever is on screen keeps a key light and a
	// fill on it whatever direction the camera is on. It is laid out around what the
	// view is looking at - the selection when there is one, the whole scene otherwise
	// - and it is laid out on every frame, not only while something is picked: a rig
	// left where it stood lights one side of the shape and leaves the other in the
	// dark, and turning the camera is exactly what walks into that dark side.
	::Rendering::Geometry::BoundingSphere focus;
	const bool hasFocus = GetFocusSphere(focus);

	auto cp = m_camera.GetPosition();
	auto target = hasFocus
		? focus.position
		: cp + m_camera.GetTransform().GetWorldForward() * 10.0f;

	// The lights carry no attenuation, so only the direction from them counts; the
	// radius is what keeps a light outside the shape it is lighting instead of
	// inside it, where it would only reach the faces that happen to look outward.
	const float radius = std::max(Maths::FVector3::Length(target - cp), hasFocus ? focus.radius : 0.0f);

	Maths::FMatrix4 transMat = Maths::FMatrix4::Translation(target - cp);
	Maths::FVector3 forward = Maths::FVector3::Normalize(cp - target);
	const float pi = 3.14159265359f;
	float angle = Maths::FVector3::AngleBetween(forward, { 0,1,0 });
	Maths::FVector3 worldUp = (angle < FLT_EPSILON || abs(angle - pi) < FLT_EPSILON) ? Maths::FVector3(1, 0, 0) : Maths::FVector3(0, 1, 0);
	Maths::FMatrix4 view = Maths::FMatrix4::CreateCameraView(cp, target, worldUp);
	view = Maths::FMatrix4::Inverse(view);

	Maths::FMatrix4 mat = transMat * view;

	auto p1 = Maths::FMatrix4::MulPoint(mat, GetSpherePosition(50, 10, radius));
	auto p2 = Maths::FMatrix4::MulPoint(mat, GetSpherePosition(-75, 10, radius));
	auto p3 = Maths::FMatrix4::MulPoint(mat, GetSpherePosition(0, 110, radius));
	auto p4 = Maths::FMatrix4::MulPoint(mat, GetSpherePosition(0, -110, radius));
	const std::pair<const char*, Maths::FVector3> kRigPositions[] = {
		{ "PointLight1", p1 },
		{ "PointLight2", p2 },
		{ "PointLight3", p3 },
		{ "PointLight4", p4 },
	};
	for (const auto& [name, position] : kRigPositions)
	{
		const ::Ecs::Entity light = scene->FindEntityByName(name);
		const ::Ecs::TransformManager::Instance instance =
			light.isNull() ? 0 : transforms.GetInstance(light);
		if (instance != 0)
		{
			transforms.SetWorldPosition(instance, position);
		}
	}
}

void Editor::Panels::SceneView::InitFrame()
{
	
	AViewControllable::InitFrame();

	// The grid: an editor feature, added here since the view base class does not know it.
	{
		auto mirrorPlane = m_cameraController.GetMirrorPlane();
		m_renderer->AddDescriptor<Rendering::GridRenderPass::GridDescriptor>({
			GetGridColor(),
			m_camera.GetPosition(),
			mirrorPlane.Normal,
			mirrorPlane.Point
			});
	}

	// The descriptor carries entities; the passes read the rows they draw from themselves.
	::Ecs::Entity const selectedEntity = HasSelectedEntity() ? mTargetEntity : ::Ecs::Entity{};

	m_renderer->AddDescriptor<Rendering::DebugSceneRenderer::DebugSceneDescriptor>({
		m_currentOperation,
		m_highlightedEntity,
		selectedEntity,
		m_highlightedGizmoDirection
		});
	// Enable picking pass only when the scene view is hered, not picking, and not operating the camera
	auto& pickingPass = m_renderer->GetPass<Editor::Rendering::PickingRenderPass>("Picking");
	pickingPass.SetEnabled(
		!m_gizmoOperations.IsPicking() &&
		!m_cameraController.IsOperating()
	);
}

Ecs::Scene* Editor::Panels::SceneView::GetScene()
{
	return m_sceneManager.GetCurrentScene();
}

Core::SceneSystem::BvhService* Editor::Panels::SceneView::GetBvhService()
{
	return m_sceneManager.GetBvhService();
}

void Editor::Panels::SceneView::FitToSelectedEntity(const Maths::FVector3& dir)
{
	::Rendering::Geometry::BoundingSphere sphere;
	if (!GetSelectionSphere(sphere))
	{
		return;
	}

	// Look from the requested direction with the world up, so a direction based
	// fit always comes out level (see PoseForDirection below).
	ApplyFitPose(sphere, dir, PoseForDirection(dir));
}
void Editor::Panels::SceneView::FitToFocus(const Maths::FVector3& dir)
{
	// The selection when there is one, the whole scene otherwise - and the scene again
	// when the selection cannot be framed at all. A view command that does nothing is
	// never what the user meant by clicking it.
	::Rendering::Geometry::BoundingSphere sphere;
	if (!GetFocusSphere(sphere))
	{
		return;
	}
	ApplyFitPose(sphere, dir, PoseForDirection(dir));
}

void Editor::Panels::SceneView::LookAt(const Maths::FVector3& pivot, const Maths::FVector3& dir, float radius)
{
	float pi = 3.14159265359f;
	Maths::FVector3 forward = dir;
	float angle = Maths::FVector3::AngleBetween(forward, { 0,1,0 });
	Maths::FVector3 up = (angle < FLT_EPSILON || abs(angle - pi) < FLT_EPSILON) ? Maths::FVector3(1, 0, 0) : Maths::FVector3(0, 1, 0);
	Maths::FQuaternion quat = Maths::FQuaternion::LookAt(forward, up);

	if (m_camera.GetProjectionMode() == ::Rendering::Settings::EProjectionMode::ORTHOGRAPHIC) {
		this->GetCameraController().MoveToPose(pivot - dir * radius, quat);
	}
	else
	{
		this->GetCameraController().MoveToPose(pivot - dir * radius, quat);
	}
}

Maths::FVector2 Editor::Panels::SceneView::worldToScreen(const Maths::FVector3& worldPos)
{
	return this->GetCamera()->WordlToScreen(worldPos);
}


void Editor::Panels::SceneView::FitToScene(const Maths::FVector3& dir)
{
	::Rendering::Geometry::BoundingSphere sphere;
	if (!GetSceneSphere(sphere))
	{
		return;
	}

	ApplyFitPose(sphere, dir, PoseForDirection(dir));
}

bool Editor::Panels::SceneView::GetSelectionSphere(
	::Rendering::Geometry::BoundingSphere& p_outSphere)
{
	if (!HasSelectedEntity())
	{
		return false;
	}
	auto* scene = GetScene();
	if (scene == nullptr)
	{
		return false;
	}

	// A picked face or edge is only a topology leaf: the mesh it belongs to lives on
	// the actor that batches it (AllFaces / AllEdges, or the topo actor itself), and
	// the leaf carries no renderable row of its own. Walk the transform hierarchy up
	// until one is found, so a selected face can still be framed - otherwise anything
	// that fits the selection (the view cube above all) silently does nothing whenever
	// a face is selected. The chain is the same one the actor hierarchy uses
	// (Actor::SetParent sets the transform's parent).
	auto const& renderables = scene->GetManagers().GetRenderableManager();
	auto const& transforms = scene->GetManagers().GetTransformManager();

	auto entity = mTargetEntity;
	auto instance = transforms.GetInstance(entity);
	for (; instance != 0; instance = transforms.GetParent(instance))
	{
		entity = transforms.GetEntity(instance);
		if (renderables.GetInstance(entity) != 0)
		{
			break;
		}
	}
	if (instance == 0)
	{
		return false;
	}
	auto model = renderables.GetModel(renderables.GetInstance(entity));
	if (model == nullptr)
	{
		return false;
	}

	p_outSphere = model->GetBoundingSphere();
	p_outSphere.position = Maths::FMatrix4::MulPoint(
		transforms.GetWorldMatrix(instance),
		p_outSphere.position);
	Maths::FVector3 worldScale = transforms.GetWorldScale(instance);
	p_outSphere.radius *= worldScale.Max();
	return IsFrameable(p_outSphere);
}

bool Editor::Panels::SceneView::GetSceneSphere(
	::Rendering::Geometry::BoundingSphere& p_outSphere)
{
	using namespace ::Core::ECS::Components;

	// Merge every active model's bounds, transformed to world space, so the fit
	// covers the whole scene instead of the models' local spheres.
	bool hasBounds = false;
	auto* scene = GetScene();
	if (scene == nullptr)
	{
		return false;
	}

	// entity-first: the models live in the scene's RenderableManager, the pose in the
	// TransformManager's columns (the actor's transform is the same row when attached).
	auto const& renderables = scene->GetManagers().GetRenderableManager();
	auto const& transforms = scene->GetManagers().GetTransformManager();
	for (::Ecs::Entity entity : scene->GetEntities())
	{
		auto const renderable = renderables.GetInstance(entity);
		if (!renderable) continue;

		if (!scene->GetManagers().GetEntityInfoManager().IsActive(entity)) continue;

		auto model = renderables.GetModel(renderable);
		if (model == nullptr) continue;

		auto modelSphere = model->GetBoundingSphere();
		if (!IsFrameable(modelSphere)) continue;

		auto const transform = transforms.GetInstance(entity);
		if (!transform) continue;

		modelSphere.position = Maths::FMatrix4::MulPoint(
			transforms.GetWorldMatrix(transform),
			modelSphere.position
		);
		Maths::FVector3 worldScale = transforms.GetWorldScale(transform);
		modelSphere.radius *= worldScale.Max();
		// A scale can turn a valid sphere into an unusable one; the merge below must
		// not see that either.
		if (!IsFrameable(modelSphere)) continue;

		if (!hasBounds)
		{
			p_outSphere = modelSphere;
			hasBounds = true;
		}
		else
		{
			p_outSphere.merge(modelSphere);
		}
	}
	return hasBounds;
}

bool Editor::Panels::SceneView::GetFocusSphere(
	::Rendering::Geometry::BoundingSphere& p_outSphere)
{
	// The selection when there is one, the whole scene otherwise: the same choice
	// the view cube faces make.
	return GetSelectionSphere(p_outSphere) || GetSceneSphere(p_outSphere);
}

void Editor::Panels::SceneView::ApplyFitPose(
	::Rendering::Geometry::BoundingSphere& p_sphere,
	const Maths::FVector3& p_forward,
	const Maths::FQuaternion& p_rotation)
{
	// Adjust the projection first, then place the camera on the fit axis at a
	// distance that contains the bounding sphere. The orientation is the one the
	// caller asked for, so its forward is p_forward and the camera looks straight
	// at the center of the sphere.
	m_camera.ProjectionFitToSphere(p_sphere, p_forward);

	const float pi = 3.14159265359f;
	const float eff = pi / 180.0f;
	Maths::FVector3 target;
	if (m_camera.GetProjectionMode() == ::Rendering::Settings::EProjectionMode::ORTHOGRAPHIC)
	{
		target = p_sphere.position - p_forward * p_sphere.radius;
	}
	else
	{
		const float distance = p_sphere.radius / std::sin(eff * m_camera.GetFov() / 2.0f);
		target = p_sphere.position - p_forward * distance;
	}
	// The fit is only as good as the sphere and the direction it was handed, and a
	// pose that is not finite would be dropped further down with nothing said about
	// where it came from - so it is reported here, with the values, and not pushed.
	if (!std::isfinite(target.x) || !std::isfinite(target.y) || !std::isfinite(target.z))
	{
		CORE_WARN(
			"[Camera] fit dropped: sphere center ({0}, {1}, {2}) radius {3}, "
			"direction ({4}, {5}, {6}), fov {7} give a target that is not finite",
			p_sphere.position.x, p_sphere.position.y, p_sphere.position.z,
			p_sphere.radius,
			p_forward.x, p_forward.y, p_forward.z,
			m_camera.GetFov());
		return;
	}
	// One line per fit, because this is the only place that knows what was framed:
	// when the view ends up somewhere useless right after a file was opened, the two
	// numbers that matter are the sphere that was used and whether the scene query
	// had bounds at all (a build made before the model existed leaves none).
	{
		const auto* bvhService = GetBvhService();
		const auto* sceneBvh = bvhService != nullptr ? bvhService->m_sceneBvh : nullptr;
		const bool hasQueryBounds = sceneBvh != nullptr && sceneBvh->m_bounds.isValid();
		CORE_INFO(
			"[Camera] fit: center ({0}, {1}, {2}) radius {3} -> target ({4}, {5}, {6}), "
			"fov {7}, near {8} far {9}, scene query {10}",
			p_sphere.position.x, p_sphere.position.y, p_sphere.position.z,
			p_sphere.radius,
			target.x, target.y, target.z,
			m_camera.GetFov(),
			m_camera.GetNear(),
			m_camera.GetFar(),
			hasQueryBounds ? "has bounds" : "empty");
	}
	GetCameraController().MoveToPose(target, p_rotation);
}

void Editor::Panels::SceneView::FitToFocusWithRotation(const Maths::FQuaternion& p_rotation)
{
	::Rendering::Geometry::BoundingSphere sphere;
	if (!GetFocusSphere(sphere))
	{
		return;
	}
	ApplyFitPose(sphere, p_rotation * Maths::FVector3::Forward, p_rotation);
}

void Editor::Panels::SceneView::BuildBvh()
{
	// The scene query structures are built on demand and nothing fills them for a
	// file that was just read, so this is the place a load can ask for them. The
	// caller has to be inside the render loop: BvhService::Process copies the mesh
	// domain palettes through the GL context.
	if (auto* service = GetBvhService())
	{
		service->BuildSceneBvh();
		// The renderer keeps no logger of its own, so whatever it had to leave out while
		// indexing the scene is reported here, by the side that can say it.
		for (const std::string& problem : service->buildProblems)
		{
			CORE_WARN("[BvhService] {0}", problem);
		}
	}
}

void Editor::Panels::SceneView::RequestFitWhenReady(std::function<void()> p_onFitted)
{
	m_onFitted = std::move(p_onFitted);
	m_fitPending = true;
	m_fitFramesLeft = kFitTimeoutFrames;
}

bool Editor::Panels::SceneView::IsFitPending() const
{
	return m_fitPending;
}

int Editor::Panels::SceneView::PendingFitFrames() const
{
	return m_fitFramesLeft;
}

bool Editor::Panels::SceneView::ShouldTraceFitFrames() const
{
	// The first frames of the wait are the ones worth tracing: a crash a few frames after
	// a read says the scene or the topology actors are not ready for what was read.
	return m_fitPending && m_fitFramesLeft > kFitTimeoutFrames - 8;
}

void Editor::Panels::SceneView::TickRequestedFit()
{
	if (!m_fitPending)
	{
		return;
	}

	if (HasModelToFrame())
	{
		// The triangles of the read come first: a scene query build that runs before them
		// comes back empty. Once there is something to index - or once the wait has run
		// out, so a triangle-free document is still framed - the build and the fit happen
		// in the same frame, still inside the render loop, which is what BuildBvh needs.
		if (HasTrianglesToQuery() || m_fitFramesLeft <= 1)
		{
			m_fitPending = false;
			CORE_INFO("[Viewer] the document was read; building the scene query");
			BuildBvh();
			CORE_INFO("[Viewer] scene query built; framing the view");
			FitToFocus(GetCamera()->GetTransform().GetWorldForward());
			CORE_INFO("[Viewer] view framed");
			// Taken before it runs: the callback may ask for another fit (a second document
			// opened from a slot), and that request must survive this one.
			if (m_onFitted)
			{
				const std::function<void()> onFitted = std::move(m_onFitted);
				m_onFitted = nullptr;
				onFitted();
			}
		}
		else
		{
			--m_fitFramesLeft;
		}
	}
	else if (--m_fitFramesLeft <= 0)
	{
		// Nothing frameable ever came out of the read (an unreadable file): stop waiting, so
		// an unrelated later actor cannot trigger this fit after the fact.
		m_fitPending = false;
		m_onFitted = nullptr;
	}
}

bool Editor::Panels::SceneView::HasModelToFrame()
{
	// A read can put its actors in the scene before the shapes they will hold exist (a STEP
	// import builds them on a job thread), and framing those would frame the previous file
	// instead of the one that was just read.
	auto* scene = GetScene();
	if (scene == nullptr)
	{
		return false;
	}
	auto const& renderables = scene->GetManagers().GetRenderableManager();
	for (::Ecs::Entity entity : scene->GetEntities())
	{
		auto const renderable = renderables.GetInstance(entity);
		if (!renderable) continue;
		if (!scene->GetManagers().GetEntityInfoManager().IsActive(entity))
			continue;
		auto* model = renderables.GetModel(renderable);
		if (model != nullptr && model->GetBoundingSphere().radius > 0.0f)
			return true;
	}
	return false;
}

bool Editor::Panels::SceneView::HasTrianglesToQuery()
{
	auto* scene = GetScene();
	if (scene == nullptr)
	{
		return false;
	}
	auto const& renderables = scene->GetManagers().GetRenderableManager();
	for (::Ecs::Entity entity : scene->GetEntities())
	{
		auto const renderable = renderables.GetInstance(entity);
		if (!renderable) continue;
		if (!scene->GetManagers().GetEntityInfoManager().IsActive(entity))
			continue;
		auto* model = renderables.GetModel(renderable);
		if (model == nullptr)
			continue;
		for (auto* mesh : model->GetMeshes())
		{
			if (mesh == nullptr)
				continue;
			if (mesh->GetPrimitiveMode() != ::Rendering::Settings::EPrimitiveMode::TRIANGLES)
				continue;
			if (mesh->GetBoundingBox().isValid())
				return true;
		}
	}
	return false;
}

void Editor::Panels::SceneView::SetGizmoOperation(Editor::Core::EGizmoOperation p_operation)
{
	m_currentOperation = p_operation;
}

Editor::Core::EGizmoOperation Editor::Panels::SceneView::GetGizmoOperation() const
{
	return m_currentOperation;
}

void Editor::Panels::SceneView::ReceiveEvent(const InputEvent& p_event)
{
	// Base first: the view owns the InputState its camera controller reads.
	AView::ReceiveEvent(p_event);

	if (p_event.type == InputEvent::EType::MouseButtonPress && p_event.button == MOUSE_BUTTON_RIGHT)
	{
		// The camera turns around the point under the cursor. That point is what
		// the picking target writes next to the id of every pixel it draws, and it
		// is already in the result the last hover or click pick left behind: there
		// is no ray through the scene to cast, and nothing to read back here.
		if (pickingResult.hasWorldPosition)
		{
			m_roaterCenter = pickingResult.worldPosition;
		}
	}

	if (!m_cameraController.IsRightMousePressed() && p_event.type == InputEvent::EType::KeyPress)
	{
		if (p_event.key == KEYW) {
			m_currentOperation = Editor::Core::EGizmoOperation::TRANSLATE;
		}
		else if (p_event.key == KEYE) {
			m_currentOperation = Editor::Core::EGizmoOperation::ROTATE;
		}
		else if (p_event.key == KEYR) {
			m_currentOperation = Editor::Core::EGizmoOperation::SCALE;
		}
	}
}

bool Editor::Panels::SceneView::MouseHit(Maths::FVector3& out)
{
	auto[x,y]=input.GetMousePosition();
	auto ray = GetCamera()->GetMouseRay(x, y);
	auto* bvh = GetBvhService();
	if (bvh == nullptr) {
		return false;
	}
	::Core::SceneSystem::HitRes res;
	bool flag=MOON::DebugSettings::instance().getOrDefault<bool>("BvhRayHit",false);
	if (!flag) { 
		if (bvh->RayIteratorHit(ray, res)){
			out=res.hitPoint;
			return true;
		}
		return false;
	}
	if (bvh->RayHit(ray, res)) {
		out = res.hitPoint;
		return true;
	}
	return false;
}

bool Editor::Panels::SceneView::MouseClipHit(Maths::FVector3& out, const Maths::FVector4& clipPlane)
{
	auto [x, y] = input.GetMousePosition();
	auto ray = GetCamera()->GetMouseRay(x, y);
	::Core::SceneSystem::HitRes res;
	auto* bvh = GetBvhService();
	if (bvh != nullptr && bvh->ClipRayHit(ray, clipPlane, res)) {
		out = res.hitPoint;
		return true;
	}
	return false;
}

Editor::Rendering::PickingRenderPass::PickingResult Editor::Panels::SceneView::GetPickResult()
{
	return pickingResult.result;
}

bool Editor::Panels::SceneView::GetPickWorldPosition(Maths::FVector3& p_out) const
{
	if (!pickingResult.hasWorldPosition)
	{
		return false;
	}
	p_out = pickingResult.worldPosition;
	return true;
}

::Rendering::Geometry::Ray Editor::Panels::SceneView::GetMouseRay()
{
	
	auto [x, y] = input.GetMousePosition();
	return GetCamera()->GetMouseRay(x, y);
}

void Editor::Panels::SceneView::SelectEntity(::Ecs::Entity p_entity)
{
	mTargetEntity = p_entity;
}

::Ecs::Entity Editor::Panels::SceneView::GetSelectedEntity()
{
	return mTargetEntity;
}

void Editor::Panels::SceneView::UnselectEntity()
{
	mTargetEntity = Ecs::Entity{};
}

bool Editor::Panels::SceneView::HasSelectedEntity()
{
	auto* scene = GetScene();
	return scene != nullptr && !mTargetEntity.isNull()
		&& scene->HasEntity(mTargetEntity);
}


Core::Rendering::SceneRenderer::SceneDescriptor Editor::Panels::SceneView::CreateSceneDescriptor()
{
	auto descriptor = AViewControllable::CreateSceneDescriptor();
	descriptor.fallbackMaterial = m_fallbackMaterial.DefaultInstance();

	if (false)
	{
		auto& scene = *GetScene();

		if (auto* sceneCamera = scene.FindMainCamera())
		{
			m_camera.SetFrustumGeometryCulling(sceneCamera->HasFrustumGeometryCulling());
			m_camera.SetFrustumLightCulling(sceneCamera->HasFrustumLightCulling());
			descriptor.frustumOverride = sceneCamera->GetFrustum();
		}
	}

	return descriptor;
}

void Editor::Panels::SceneView::DrawFrame()
{
	HandleEntityPicking();
	Editor::Panels::AViewControllable::DrawFrame();
}

bool IsResizing()
{
	return false;
}

void Editor::Panels::SceneView::HandleEntityPicking()
{
	ZoneScoped;

	if (m_gizmoOperations.IsPicking() && input.IsMouseButtonReleased(MouseButton::MOUSE_BUTTON_LEFT))
	{
		m_gizmoOperations.StopPicking();
		//GetScene()->BuildSceneBvh();
	}

	// While a gizmo drag is active there is nothing to pick: skip it entirely, and leave a pending
	// click pending (it is resolved once the drag is over).
	if (m_gizmoOperations.IsPicking())
	{
		return;
	}

	// A click is the same asynchronous readback as the hover highlight, so it has to be consumed
	// before the hover block below takes the slot it is waiting for. Its pixels were copied by the
	// frame that rendered it, which is the frame before this one when the render thread is doing the
	// work.
	ResolvePendingClick();

	const auto [viewWidth, viewHeight] = GetSafeSize();
	if (viewWidth == 0 || viewHeight == 0)
	{
		return;
	}

	const auto mousePos = input.GetMousePosition();

	// Screen widgets (navigation cube, HUD buttons, ...) own the cursor while it
	// is over them: skip scene picking so a click there does not also select the
	// actor behind the widget, and hovering it does not highlight the scene.
	if (MOON::ScreenOverlayRegistry::Instance().BlocksSceneCursor(
		static_cast<float>(mousePos.first),
		static_cast<float>(mousePos.second)))
	{
		m_highlightedEntity = {};
		m_highlightedGizmoDirection = {};
		return;
	}

	// Clamp to the picking target: a drag can move the cursor outside the
	// viewport, and reading outside the framebuffer is undefined.
	const int mouseX = std::clamp(
		static_cast<int>(mousePos.first),
		0,
		static_cast<int>(viewWidth) - 1
	);
	const int mouseY = std::clamp(
		static_cast<int>(viewHeight - mousePos.second - 1.0),
		0,
		static_cast<int>(viewHeight) - 1
	);

	auto& scene = *GetScene();
	auto& actorPickingPass = m_renderer->GetPass<Rendering::PickingRenderPass>("Picking");

	// The picking pass is a full second scene render, so it is only drawn when
	// something actually asks for a pick. Requests are throttled: hovering and
	// camera motion refresh the target at most every kPickThrottleMs ms, while a
	// click always requests one exact frame.
	constexpr auto kPickThrottleMs = std::chrono::milliseconds(33); // ~30 Hz for hover

	const bool mouseMoved = mousePos != m_lastPickingMouse;
	const bool leftPressed = input.IsMouseButtonPressed(MouseButton::MOUSE_BUTTON_LEFT);
	const bool leftDown = input.IsMouseButtonDown(MouseButton::MOUSE_BUTTON_LEFT);
	// Right / middle are camera navigation (orbit / pan): the hover highlight is
	// not useful while navigating, so the picking target is left untouched.
	const bool cameraNavigation =
		input.IsMouseButtonDown(MouseButton::MOUSE_BUTTON_MIDDLE)
		|| input.IsMouseButtonDown(MouseButton::MOUSE_BUTTON_RIGHT);

	const Maths::FMatrix4 viewProjection = m_camera.GetViewProjectionMatrix();
	bool cameraMoved = false;
	if (m_hasLastPickViewProjection)
	{
		for (int i = 0; i < 16 && !cameraMoved; ++i)
		{
			cameraMoved = std::abs(viewProjection.data[i] - m_lastPickViewProjection.data[i]) > 1e-6f;
		}
	}

	if (leftPressed)
	{
		// Selection has to be pixel exact: force this frame's target and resolve it after
		// the frame has been drawn (see ResolvePendingClick).
		actorPickingPass.RequestPick(static_cast<uint32_t>(mouseX), static_cast<uint32_t>(mouseY));
		m_clickPickPending = true;
		m_clickPickX = mouseX;
		m_clickPickY = mouseY;
		m_lastPickingMouse = mousePos;
		m_pickRequestTime = std::chrono::steady_clock::now();
	}
	else if ((mouseMoved || cameraMoved) && !cameraNavigation)
	{
		const auto now = std::chrono::steady_clock::now();
		if (!leftDown && now - m_pickRequestTime >= kPickThrottleMs)
		{
			actorPickingPass.RequestPick(static_cast<uint32_t>(mouseX), static_cast<uint32_t>(mouseY));
			m_lastPickingMouse = mousePos;
			m_pickRequestTime = std::chrono::steady_clock::now();
		}
	}

	m_lastPickViewProjection = viewProjection;
	m_hasLastPickViewProjection = true;

	// Hovering consumes the asynchronous result: the CPU never waits for the GPU.
	Rendering::PickingRenderPass::PickHit finishedPick;
	uint32_t pickX = 0;
	uint32_t pickY = 0;
	if (actorPickingPass.TryConsumePick(scene, finishedPick, pickX, pickY))
	{
		pickingResult = finishedPick;
		ApplyPickResult(pickingResult.result);
	}
}

void Editor::Panels::SceneView::ClearHoverHighlight()
{
	m_highlightedEntity = {};
	m_highlightedGizmoDirection = {};
}

void Editor::Panels::SceneView::ApplyPickResult(
	const Rendering::PickingRenderPass::PickingResult& p_result
)
{
	m_highlightedEntity = {};
	m_highlightedGizmoDirection = {};

	if (p_result.has_value())
	{
		if (const auto pval = std::get_if<::Ecs::Entity>(&p_result.value()))
		{
			m_highlightedEntity = *pval;
		}
		else if (const auto pval = std::get_if<Editor::Core::GizmoBehaviour::EDirection>(&p_result.value()))
		{
			m_highlightedGizmoDirection = *pval;
		}
	}
}

void Editor::Panels::SceneView::ResolvePendingClick()
{
	if (!m_clickPickPending)
	{
		return;
	}

	auto& scene = *GetScene();
	auto& actorPickingPass = m_renderer->GetPass<Rendering::PickingRenderPass>("Picking");

	// The click's pixel comes back through the same asynchronous readback the hover highlight uses:
	// the pass wrote it this frame, the side that owns the context copied it, and it is on the CPU
	// either by the time this runs (single-threaded) or a frame later. Nothing here waits for the
	// GPU - the synchronous pair this replaced cost two pipeline stalls per click.
	Rendering::PickingRenderPass::PickHit finishedPick;
	uint32_t pickX = 0;
	uint32_t pickY = 0;
	while (actorPickingPass.TryConsumePick(scene, finishedPick, pickX, pickY))
	{
		if (pickX != static_cast<uint32_t>(m_clickPickX)
			|| pickY != static_cast<uint32_t>(m_clickPickY))
		{
			// A hover result that arrived in the meantime: apply it and keep looking for the click.
			pickingResult = finishedPick;
			ApplyPickResult(pickingResult.result);
			continue;
		}

		m_clickPickPending = false;
		pickingResult = finishedPick;
		ApplyPickResult(pickingResult.result);

		if (m_highlightedGizmoDirection)
		{
			// The gizmo drags the selected entity; its pose is a row of the transform manager.
			m_gizmoOperations.StartPicking(
				scene.GetManagers().GetTransformManager(),
				mTargetEntity,
				m_camera.GetPosition(),
				m_currentOperation,
				m_highlightedGizmoDirection.value());
		}
		else if (!m_highlightedEntity.isNull())
		{
			// The pick result *is* the selection: the view already speaks entities.
			SelectEntity(m_highlightedEntity);
		}
		else if (!finishedPick.hitSomething)
		{
			UnselectEntity();
		}
		return;
	}

	// Not on the CPU yet (or the readback ring was full when it was requested): ask again for the
	// same pixel, so a click cannot be lost to a dropped request. The picking pass renders on
	// demand, so this costs one extra pick pass per frame until the bytes arrive.
	actorPickingPass.RequestPick(
		static_cast<uint32_t>(m_clickPickX), static_cast<uint32_t>(m_clickPickY));
}

