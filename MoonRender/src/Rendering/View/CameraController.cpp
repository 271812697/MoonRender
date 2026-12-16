
#include <Rendering/View/CameraController.h>
#include <Core/SceneSystem/BvhService.h>
#include <Ecs/Scene.h>
#include <Ecs/EntityInfoManager.h>
#include <Ecs/RenderableManager.h>
#include <Ecs/TransformManager.h>
#include <iostream>
#include <algorithm>
#include <cmath>
#include <limits>

namespace
{
	/** Length of the scene bounding box diagonal, or 0.0f when the scene has no
	 * usable bounds.
	 *
	 * A scene BVH that was built while no triangle mesh was in the scene keeps the
	 * default (empty) box - pmin at +max, pmax at -max - so its extents come out as
	 * negative infinity and any size taken from it is inf. That is not a size, and
	 * multiplying it by a zero scroll ("0 * inf") is a NaN, which is how a camera
	 * that was never touched ends up with a NaN position.
	 */
	float SceneExtentLength(::Core::SceneSystem::BvhService* p_bvhService)
	{
		if (p_bvhService == nullptr) {
			return 0.0f;
		}
		auto* bvh = p_bvhService->m_sceneBvh;
		if (bvh == nullptr || !bvh->m_bounds.isValid()) {
			return 0.0f;
		}
		const float length = bvh->m_bounds.extents().Length();
		return std::isfinite(length) ? length : 0.0f;
	}

	/** How far outside the scene the mirror plane is taken, as a share of the scene's bounding
	 * box diagonal (with a floor for a scene a couple of units across).
	 *
	 * The plane has to miss the model. A sketch is a zero-thickness face, so the bounding box
	 * face it defines *is* its own plane: a circle picked up by the grid used to be reflected
	 * onto itself and overlapped it at some camera angles. The same margin also keeps the whole
	 * scene on one side of a plane picked at a side of the box, where the model used to straddle
	 * it.
	 */
	constexpr float kMirrorPlaneMarginShare = 0.05f;
	constexpr float kMirrorPlaneMarginMin = 0.1f;
}


Editor::Core::MirrorPlane ComputeMirrorPlane(const Maths::FVector3& CameraPos, const Maths::FVector3& CameraForward, const Maths::FVector3& BBoxMin, const Maths::FVector3& BBoxMax)
{
	// The candidate faces are taken a margin outside the scene (see kMirrorPlaneMarginShare):
	// a plane that touches the model reflects what lies on it onto itself, and a flat sketch is
	// exactly the case - its bounding box has no thickness and its face is the sketch's plane.
	const float diagonal = (BBoxMax - BBoxMin).Length();
	const float gap = std::max(kMirrorPlaneMarginMin, diagonal * kMirrorPlaneMarginShare);
	const Maths::FVector3 Min(BBoxMin.x - gap, BBoxMin.y - gap, BBoxMin.z - gap);
	const Maths::FVector3 Max(BBoxMax.x + gap, BBoxMax.y + gap, BBoxMax.z + gap);

	Maths::FVector3 Center = (Min + Max) * 0.5f;
	Maths::FVector3 Extent = (Max - Min) * 0.5f;

	Editor::Core::MirrorPlane Faces[6];

	Faces[0] = { Maths::FVector3(-1,0,0), Maths::FVector3(Min.x, Center.y, Center.z), 0.0f };
	Faces[1] = { Maths::FVector3(1,0,0), Maths::FVector3(Max.x, Center.y, Center.z), 0.0f };
	Faces[2] = { Maths::FVector3(0,-1,0), Maths::FVector3(Center.x, Min.y, Center.z), 0.0f };
	Faces[3] = { Maths::FVector3(0,1,0), Maths::FVector3(Center.x, Max.y, Center.z), 0.0f };
	Faces[4] = { Maths::FVector3(0,0,-1), Maths::FVector3(Center.x, Center.y, Min.z), 0.0f };
	Faces[5] = { Maths::FVector3(0,0,1), Maths::FVector3(Center.x, Center.y, Max.z), 0.0f };

	float totalArea = (Extent.x * Extent.y + Extent.y * Extent.z + Extent.x * Extent.z) * 2.0f;

	for (int i = 0; i < 6; ++i)
	{
		float dotNormalForward = Maths::FVector3::Dot(Faces[i].Normal, CameraForward);
		float dist = Maths::FVector3::Dot(Faces[i].Normal, CameraPos - Faces[i].Point);

		bool isFront = dist < 0.0f;
		bool isHorizontal = (i == 2 || i == 3);

		float facingScore = 0.0f;
		if (isFront && dotNormalForward < 0.0f)
			facingScore = std::abs(dotNormalForward);

		float distScore = 0.0f;
		if (isFront)
		{
			float d = std::abs(dist);
			distScore = 1.0f / (1.0f + d * 0.15f);
		}

		float areaScore = 0.1f;
		if (i == 0 || i == 1) areaScore = Extent.y * Extent.z;
		if (i == 2 || i == 3) areaScore = Extent.x * Extent.z;
		if (i == 4 || i == 5) areaScore = Extent.x * Extent.y;
		areaScore = std::clamp(areaScore / (totalArea * 0.3f), 0.1f, 1.0f);

		float horizontalBonus = isHorizontal ? 1.8f : 1.0f;
		float finalScore = (facingScore * 0.5f + distScore * 0.3f + areaScore * 0.2f) * horizontalBonus;

		Faces[i].Score = isFront ? finalScore : 0.0f;
	}

	int bestIdx = 0;
	for (int i = 1; i < 6; ++i)
	{
		if (Faces[i].Score > Faces[bestIdx].Score)
			bestIdx = i;
	}

	return Faces[bestIdx];
}
Editor::Core::CameraController::CameraController(
	Editor::Panels::AView& p_view,
	::Rendering::Entities::Camera& p_camera
) :
	m_view(p_view),
	m_camera(p_camera)
{
	m_camera.SetFov(60.0f);
	mirrorPlane= { Maths::FVector3(0,1,0),Maths::FVector3(0,0,0),0 };
}

void Editor::Core::CameraController::SetInputCaptureQuery(InputCaptureQuery p_query)
{
	m_isInputCaptured = std::move(p_query);
}

/** How far back the camera has to stand to have an entity and everything under it in view.
 *
 * Read off the scene's rows: the model and its bounds come from the renderable column, the
 * scale and the hierarchy from the transform column, "is it switched off" from the info
 * manager. It used to walk the editor object.
 */
float GetEntityFocusDist(::Ecs::Scene& p_scene, ::Ecs::Entity p_entity)
{
	float distance = 4.0f;

	::Ecs::TransformManager& transforms = p_scene.GetManagers().GetTransformManager();
	const ::Ecs::TransformManager::Instance instance = transforms.GetInstance(p_entity);
	if (instance == 0 || !p_scene.GetManagers().GetEntityInfoManager().IsActive(p_entity))
	{
		return distance;
	}

	::Ecs::RenderableManager& renderables = p_scene.GetManagers().GetRenderableManager();
	const ::Ecs::RenderableManager::Instance renderable = renderables.GetInstance(p_entity);
	if (renderable != 0)
	{
		const bool hasCustomBoundingSphere =
			renderables.GetFrustumBehaviour(renderable) == ::Ecs::RenderableManager::EFrustumBehaviour::CUSTOM_BOUNDS;
		::Rendering::Resources::Model* model = renderables.GetModel(renderable);
		const auto* boundingSphere = hasCustomBoundingSphere
			? &renderables.GetCustomBoundingSphere(renderable)
			: model != nullptr ? &model->GetBoundingSphere() : nullptr;
		const auto& entityScale = transforms.GetWorldScale(instance);
		const auto scaleFactor = std::max(std::max(entityScale.x, entityScale.y), entityScale.z);

		distance = std::max(distance, boundingSphere
			? (boundingSphere->radius + Maths::FVector3::Length(boundingSphere->position)) * scaleFactor * 2.0f
			: 10.0f);
	}

	for (auto child = transforms.GetFirstChild(instance);
		child != 0;
		child = transforms.GetNextSibling(child))
	{
		distance = std::max(distance, GetEntityFocusDist(p_scene, transforms.GetEntity(child)));
	}

	return distance;
}

void ::Editor::Core::CameraController::HandleInputs(float p_deltaTime)
{
	HandleMouseReleased();
	HandleMousePressed();
	UpdateDepthRange();
	auto& input = m_view.getInutState();
	if (m_view.HasSelectedEntity()) {

		const ::Ecs::Entity selected = m_view.GetSelectedEntity();
		::Ecs::Scene* scene = m_view.GetScene();

		if (input.IsKeyPressed(Editor::Panels::KEYF))
		{
			MoveToTarget(selected);
		}

		auto focusObjectFromAngle = [this, selected, scene](const Maths::FVector3& offset)
			{
				if (scene == nullptr)
				{
					return;
				}
				::Ecs::TransformManager& transforms = scene->GetManagers().GetTransformManager();
				const ::Ecs::TransformManager::Instance instance = transforms.GetInstance(selected);
				if (instance == 0)
				{
					return;
				}
				auto targetPos = transforms.GetWorldPosition(instance);
				float dist = GetEntityFocusDist(*scene, selected);
				auto camPos = targetPos + offset * dist;
				auto direction = Maths::FVector3::Normalize(targetPos - camPos);
				m_camera.SetRotation(Maths::FQuaternion::LookAt(direction, abs(direction.y) == 1.0f ? Maths::FVector3::Right : Maths::FVector3::Up));
				m_cameraDestinations.push({ camPos, m_camera.GetRotation() });
			};

		if (input.IsKeyPressed(Editor::Panels::UP))		focusObjectFromAngle(Maths::FVector3::Up);
		if (input.IsKeyPressed(Editor::Panels::DOWN))		focusObjectFromAngle(-Maths::FVector3::Up);
		if (input.IsKeyPressed(Editor::Panels::RIGHT))	focusObjectFromAngle(Maths::FVector3::Right);
		if (input.IsKeyPressed(Editor::Panels::LEFT))		focusObjectFromAngle(-Maths::FVector3::Right);
		if (input.IsKeyPressed(Editor::Panels::PageUp))	focusObjectFromAngle(Maths::FVector3::Forward);
		if (input.IsKeyPressed(Editor::Panels::PageDown))	focusObjectFromAngle(-Maths::FVector3::Forward);
	}

	// A press of a camera button takes the camera back: whatever move is still in
	// flight is dropped. While a move is being played the mouse is ignored, so
	// without this a move that cannot converge would leave the view stuck.
	if (m_rightMousePressed || m_middleMousePressed)
	{
		while (!m_cameraDestinations.empty())
		{
			m_cameraDestinations.pop();
		}
	}

	if (!m_cameraDestinations.empty())
	{
			m_currentMovementSpeed = 0.0f;

		while (m_cameraDestinations.size() != 1)
			m_cameraDestinations.pop();

		auto& [destPos, destRotation] = m_cameraDestinations.front();

		float t = m_focusLerpCoefficient * p_deltaTime;

		// The pose is only reached when both halves of it are: a fit that keeps
		// the position and only turns the view (the roll buttons of the view cube
		// turn about the view axis) would otherwise arrive on its first frame and
		// the turn would pop instead of animating.
		const float positionGap = Maths::FVector3::Distance(m_camera.GetPosition(), destPos);
		// Quaternions cover every rotation twice, so the sign of the dot product
		// carries no meaning here: |dot| = cos(half the angle between them).
		const float rotationDot = std::abs(std::clamp(
			Maths::FQuaternion::DotProduct(m_camera.GetRotation(), destRotation),
			0.0f,
			1.0f));
		const float rotationGapDegrees =
			2.0f * std::acos(rotationDot) * 180.0f / 3.14159265359f;

		if (!std::isfinite(positionGap) || !std::isfinite(rotationGapDegrees))
		{
			const bool targetIsUsable =
				std::isfinite(destPos.x) && std::isfinite(destPos.y) && std::isfinite(destPos.z)
				&& std::isfinite(destRotation.x) && std::isfinite(destRotation.y)
				&& std::isfinite(destRotation.z) && std::isfinite(destRotation.w);
			if (targetIsUsable)
			{
				// The pose asked for is good, so it is the *camera* that is broken - a
				// drag with no rotation axis used to write a NaN pose, and a NaN camera
				// never comes back on its own. This one known good value is taken
				// instead of being dropped with it.
				m_camera.SetPosition(destPos);
				m_camera.SetRotation(destRotation);
			}
			else
			{
				// A degenerate target must never hold the camera: it is dropped and the
				// pose the camera already has is kept. The module has no logger of the editor's,
				// so a diagnostic goes to stderr, which is where a host picks it up.
				std::cerr << "[Camera] dropped a camera move whose target is not finite (camera at "
					<< m_camera.GetPosition().x << ", " << m_camera.GetPosition().y << ", "
					<< m_camera.GetPosition().z << " -> " << destPos.x << ", " << destPos.y << ", "
					<< destPos.z << ")" << std::endl;
			}
			m_cameraDestinations.pop();
		}
		else if (positionGap <= 0.03f && rotationGapDegrees <= 0.25f)
		{
			m_camera.SetPosition(destPos);
			m_camera.SetRotation(destRotation);
			m_cameraDestinations.pop();
		}
		else
		{
			const Maths::FVector3 previousPosition = m_camera.GetPosition();
			const Maths::FQuaternion previousRotation = m_camera.GetRotation();

			m_camera.SetPosition(Maths::FVector3::Lerp(previousPosition, destPos, t));
			// Slerp turns at a constant rate, which is what keeps a pure roll (the
			// view cube roll buttons) smooth.
			m_camera.SetRotation(
				Maths::FQuaternion::Slerp(previousRotation, destRotation, t));

			// A step that changed nothing means float precision cannot bring the
			// camera any closer: snap instead of spinning forever, because while a
			// move is in flight the mouse is ignored.
			const bool stalled =
				Maths::FVector3::Distance(previousPosition, m_camera.GetPosition()) <= 0.0f
				&& std::abs(Maths::FQuaternion::DotProduct(
					previousRotation,
					m_camera.GetRotation())) >= 1.0f;
			if (stalled)
			{
				std::cerr << "[Camera] a camera move stopped making progress; it was snapped to its target"
					<< std::endl;
				m_camera.SetPosition(destPos);
				m_camera.SetRotation(destRotation);
				m_cameraDestinations.pop();
			}
		}
	}
	else
	{   
		// A screen widget that captured the cursor (a dragged slider or handle)
		// owns the mouse until it is released, so the camera stays out of it. Whether something
		// captured it is the host's knowledge, not the module's: it is asked through the query the
		// host installed (see SetInputCaptureQuery).
		if (m_isInputCaptured && m_isInputCaptured())
		{
			HandleCameraZoom();
			HandleCameraFPSKeyboard(p_deltaTime);
			return;
		}

		auto [xPos, yPos] = input.GetMousePosition();
		if (m_rightMousePressed || m_middleMousePressed || m_leftMousePressed)
		{

			bool wasFirstMouse = m_firstMouse;
			if (m_firstMouse)
			{
				m_lastMousePosX = xPos;
				m_lastMousePosY = yPos;
				
				HandleFirstMouse();
				m_firstMouse = false;
			}
			Maths::FVector2 mouseOffset
			{
				static_cast<float>(xPos - m_lastMousePosX),
				static_cast<float>(m_lastMousePosY - yPos)
			};

			m_lastMousePosX = xPos;
			m_lastMousePosY = yPos;
			if (m_rightMousePressed && m_enableRotate && !wasFirstMouse)
			{
				HandleCameraOrbit(m_view.GetRoaterCenter(), mouseOffset, wasFirstMouse);
			}
			else if (m_middleMousePressed && !wasFirstMouse)
			{
                HandleCameraPanning(mouseOffset, wasFirstMouse);
			}
			else
			{
				//HandleCameraFPSMouse(mouseOffset, wasFirstMouse);
			}
		}
		HandleCameraZoom();
		HandleCameraFPSKeyboard(p_deltaTime);
	}
}

void ::Editor::Core::CameraController::UpdateDepthRange()
{
	// The near plane follows the camera distance, so that zooming up to a model keeps
	// what is in front of the camera unclipped without a tiny fixed near plane eating
	// the far end of the depth range. The far plane is the perspective view's to
	// decide, and it decides to have none - see below.
	Maths::FVector3 sceneCenter = m_view.GetRoaterCenter();
	float sceneRadius = 0.0f;
	// A view can be asked to update while no scene is current (the start page, or right after a
	// project is closed): there is no bounding box to size the planes from then, and the rest of
	// this function works on the roater center alone.
	if (auto* bvhService = m_view.GetBvhService())
	{
		if (auto* bvh = bvhService->m_sceneBvh)
		{
			const auto& b = bvh->m_bounds;
			// Only a box that is a box: an empty scene BVH keeps the default box, whose
			// half diagonal overflows to inf, and a far plane taken from it would be inf as
			// well - which is not a far plane an orthographic view can use (see below).
			// Without usable bounds the roater center is used, exactly as when the scene has
			// no BVH yet.
			if (b.isValid() && std::isfinite(b.pmin.x) && std::isfinite(b.pmax.z)) {
				sceneCenter = (b.pmin + b.pmax) * 0.5f;
				sceneRadius = Maths::FVector3::Length(b.pmax - b.pmin) * 0.5f;
			}
		}
	}
	// The distance the range is sized from is the one the camera would be at without the
	// dolly that holds the framing (Camera::SetFovKeepingFraming): the planes have to stay where they
	// are while the field of view moves the eye past them.
	const float dolly = m_camera.GetDollyOffset();
	const float dist = std::max(
		Maths::FVector3::Length(m_camera.GetPosition() - sceneCenter) - dolly, 0.0f);
	const float near = std::max(dist * 0.01f, 0.001f);
	if (!std::isfinite(near)) {
		return;
	}
	// Shifting the planes by the dolly keeps them where they are in the world, but a wide field of
	// view moves the eye *forwards*, and the shift can then drag the near plane past it - a near
	// plane at or behind the eye is not a projection at all, and the whole scene drops out of the
	// frustum at once (that is what a field of view over 60 degrees used to do). It stops a hair
	// in front of the eye instead, scaled with the scene so the depth range keeps its precision.
	const float sceneScale = std::max(dist, 1.0f);
	const float nearShifted = std::max(near + dolly, sceneScale * 1.0e-4f);
	m_camera.SetNear(nearShifted);

	// A perspective view gets no far plane at all - the projection takes the limit of
	// the finite one (FMatrix4::CreateFrustum), so nothing is ever cut off for being
	// too far away. That costs nothing: with reversed-Z and a float depth buffer the
	// precision is relative to the distance (dZ ~ Z * 2^-24, see docs/DepthPrecision.md)
	// whatever the far plane is, and what is left of it - clipping - is exactly what an
	// infinite far plane gives up on purpose. Filament does the same in
	// FCamera::setProjection.
	if (m_camera.GetProjectionMode() == ::Rendering::Settings::EProjectionMode::PERSPECTIVE) {
		m_camera.SetFar(std::numeric_limits<float>::infinity());
		return;
	}

	// An orthographic view cannot be given one. Its depth is a linear map of the
	// distance, so far - near is the whole precision budget: an infinite far plane would
	// map every distance to the same depth value and the depth buffer would stop telling
	// any two surfaces apart. It keeps a far plane sized to the scene, which is also why
	// a set of bounds that overflows must not reach this line.
	const float far = std::max(dist + sceneRadius * 2.0f, 1200.0f);
	// Whatever the bounds were, a degenerate plane pair is not something the camera
	// should be given: the previous values are kept instead.
	const float farShifted = far + dolly;
	if (std::isfinite(farShifted) && nearShifted < farShifted) {
		m_camera.SetFar(farShifted);
	}
}
void Editor::Core::CameraController::HandleFirstMouse()
{
	m_orbitStartOffset = m_camera.GetPosition() - m_view.GetRoaterCenter();
	m_orbitStartRotation = m_camera.GetRotation();
	m_orbitRotation = Maths::FQuaternion::Identity;
}

void Editor::Core::CameraController::MoveToTarget(::Ecs::Entity p_target)
{
	::Ecs::Scene* scene = m_view.GetScene();
	if (scene == nullptr)
	{
		return;
	}
	::Ecs::TransformManager& transforms = scene->GetManagers().GetTransformManager();
	const ::Ecs::TransformManager::Instance instance = transforms.GetInstance(p_target);
	if (instance == 0)
	{
		return;
	}
	m_cameraDestinations.push({
		transforms.GetWorldPosition(instance) -
		m_camera.GetRotation() *
		Maths::FVector3::Forward *
		GetEntityFocusDist(*scene, p_target),
		m_camera.GetRotation()
		});
}

void Editor::Core::CameraController::ClearMovement()
{
	while (!m_cameraDestinations.empty())
	{
		m_cameraDestinations.pop();
	}
	m_leftMousePressed = false;
	m_middleMousePressed = false;
	m_rightMousePressed = false;
}

bool Editor::Core::CameraController::HasPendingMovement() const
{
	return !m_cameraDestinations.empty();
}

void Editor::Core::CameraController::MoveToPose(const Maths::FVector3& pos, const Maths::FQuaternion& quat)
{
	m_cameraDestinations.push({pos,quat});
}

void Editor::Core::CameraController::SetSpeed(float p_speed)
{
	m_cameraMoveSpeed = p_speed;
}

float Editor::Core::CameraController::GetSpeed() const
{
	return m_cameraMoveSpeed;
}

void Editor::Core::CameraController::SetZoomSpeed(float p_speed)
{
	m_zoomSpeed = p_speed;
}

void Editor::Core::CameraController::SetPosition(const Maths::FVector3& p_position)
{
	m_camera.SetPosition(p_position);
}

void Editor::Core::CameraController::SetRotation(const Maths::FQuaternion& p_rotation)
{
	m_camera.SetRotation(p_rotation);
}

const Maths::FVector3& Editor::Core::CameraController::GetPosition() const
{
	return m_camera.GetPosition();
}

const Maths::FQuaternion& Editor::Core::CameraController::GetRotation() const
{
	return m_camera.GetRotation();
}

bool Editor::Core::CameraController::IsRightMousePressed() const
{
	return m_rightMousePressed;
}

bool Editor::Core::CameraController::IsOperating() const
{
	return m_rightMousePressed || m_middleMousePressed;
}

void Editor::Core::CameraController::EnableRotate(bool flag)
{
	m_enableRotate = flag;
}

bool Editor::Core::CameraController::TryGetPendingPose(
	Maths::FVector3& p_outPosition,
	Maths::FQuaternion& p_outRotation) const
{
	if (m_cameraDestinations.empty())
	{
		return false;
	}
	// HandleInputs() keeps a single element in the queue, so the newest target
	// is the one the camera will end up on.
	const auto& destination = m_cameraDestinations.back();
	p_outPosition = std::get<0>(destination);
	p_outRotation = std::get<1>(destination);
	return true;
}

void Editor::Core::CameraController::HandleCameraPanning(const Maths::FVector2& p_mouseOffset, bool p_firstMouset)
{
	// Pass the scene size so the perspective pan scales with the model
	// (mirrors the zoom behavior which also uses the scene bounds).
	const float sceneSize = SceneExtentLength(m_view.GetBvhService());
	m_camera.HandleCameraPanning(p_mouseOffset, m_cameraDragSpeed, sceneSize);
}

void Editor::Core::CameraController::HandleCameraOrbit(
	const Maths::FVector3& center,
	const Maths::FVector2& p_mouseOffset,
	bool p_firstMouse
)
{
	auto mouseOffset = p_mouseOffset * m_cameraOrbitSpeed;

	const float offsetX = -mouseOffset.x;	// yaw delta in degrees (around camera up)
	const float offsetY = -mouseOffset.y;	// pitch delta in degrees (around camera right)

	auto yAxis = m_camera.GetTransform().GetWorldUp();
	auto xAxis = m_camera.GetTransform().GetWorldRight();
	auto rAxis = yAxis * offsetX + xAxis * offsetY;

	constexpr float kPi = 3.14159265359f;
	const float axisLength = rAxis.Length();
	if (!std::isfinite(axisLength) || axisLength <= 1.0e-6f) {
		// A press that has not moved yet - or a drag whose two deltas cancel out -
		// has no rotation axis at all. Normalising that is a division by zero, and
		// the NaN quaternion it used to produce left the camera unusable for good
		// (every later move was thrown away as "not finite"). There is nothing to
		// orbit by, so there is nothing to do.
		return;
	}
	float angleRad = axisLength / 180.0f * kPi;
	rAxis = rAxis.Normalize();

	auto quat = Maths::FQuaternion(rAxis, angleRad);

	// Accumulate the orbit rotation in world space, then rebuild the camera pose
	// from the captured start offset/rotation instead of chaining from the
	// previous frame's position. This avoids float32 error accumulation and the
	// jitter of the rotation center when the orbit radius / coordinates are large.
	m_orbitRotation = Maths::FQuaternion::Normalize(quat * m_orbitRotation);

	m_camera.SetPosition(center + m_orbitRotation * m_orbitStartOffset);
	m_camera.SetRotation(m_orbitRotation * m_orbitStartRotation);
}

void Editor::Core::CameraController::HandleCameraZoom()
{
	const auto verticalScroll = m_view.getInutState().GetMouseScroll().second;
	auto& input = m_view.getInutState();
	auto [x, y] = input.GetMousePosition();
	if (m_camera.GetProjectionMode() == ::Rendering::Settings::EProjectionMode::PERSPECTIVE)
	{
		// The step is scaled by the scene size so it stays proportional to the model
		// instead of to a fixed number of units. Only a real size is used: this runs
		// every frame, scrolling or not, so an inf size here is inf * 0 = NaN written
		// straight into the camera position, which blanks the viewport for good.
		const float sceneSize = SceneExtentLength(m_view.GetBvhService());
		if (sceneSize > 0.0f) {
			m_camera.PersertiveZoom(verticalScroll * 0.1f * sceneSize * m_zoomSpeed);
		}
		else {
			m_camera.PersertiveZoom(verticalScroll * m_zoomSpeed);
		}
	}
	else
	{
		m_camera.OrthZoom(verticalScroll * m_zoomSpeed, x, y);
	}
}

void Editor::Core::CameraController::HandleCameraFPSMouse(const Maths::FVector2& p_mouseOffset, bool p_firstMouse)
{

}

void Editor::Core::CameraController::HandleCameraFPSKeyboard(float p_deltaTime)
{
	m_targetSpeed = Maths::FVector3(0.f, 0.f, 0.f);
	auto& input = m_view.getInutState();
	if (m_rightMousePressed)
	{
		float velocity = m_cameraMoveSpeed * p_deltaTime * 2.0f;

		if (input.IsKeyDown(Editor::Panels::KEYW))
			m_targetSpeed += m_camera.transform->GetWorldForward() * velocity;
		if (input.IsKeyDown(Editor::Panels::KEYS))
			m_targetSpeed += m_camera.transform->GetWorldForward() * -velocity;
		if (input.IsKeyDown(Editor::Panels::KEYA))
			m_targetSpeed += m_camera.transform->GetWorldRight() * velocity;
		if (input.IsKeyDown(Editor::Panels::KEYD))
			m_targetSpeed += m_camera.transform->GetWorldRight() * -velocity;
		if (input.IsKeyDown(Editor::Panels::KEYE))
			m_targetSpeed += {0.0f, velocity, 0.0f};
		if (input.IsKeyDown(Editor::Panels::KEYQ))
			m_targetSpeed += {0.0f, -velocity, 0.0f};

	}

	m_currentMovementSpeed = Maths::FVector3::Lerp(m_currentMovementSpeed, m_targetSpeed, 10.0f * p_deltaTime);
	m_camera.SetPosition(m_camera.GetPosition() + m_currentMovementSpeed);
}

void Editor::Core::CameraController::HandleMousePressed()
{
	auto& input = m_view.getInutState();
	if (input.IsMouseButtonPressed(Editor::Panels::MouseButton::MOUSE_BUTTON_LEFT))
	{
		m_leftMousePressed = true;
	}

	if (input.IsMouseButtonPressed(Editor::Panels::MouseButton::MOUSE_BUTTON_MIDDLE))
	{
		m_middleMousePressed = true;
		// Start the pan from the press position too, not from wherever the previous drag
		// ended: otherwise the first move after the press applies the whole jump as a delta.
		m_firstMouse = true;
	}

	if (input.IsMouseButtonPressed(Editor::Panels::MouseButton::MOUSE_BUTTON_RIGHT))
	{
		m_rightMousePressed = true;
		// Capture the orbit start on every press. The release already resets m_firstMouse,
		// but a press that arrives before the release is processed (or a release delivered
		// outside the widget) left it false, so the first move after the press orbited from
		// the previous drag's last position and snapped the camera.
		m_firstMouse = true;
		if (!m_enableRotate)
		{
			// Say it once per press instead of silently ignoring the drag: the
			// usual reason is a sketch that never handed rotation back.
			std::cerr << "[Camera] the right button was pressed while rotation is disabled "
				"(a sketch that is still being edited?); the drag is ignored" << std::endl;
		}
	}
}

void Editor::Core::CameraController::HandleMouseReleased()
{
	auto& input = m_view.getInutState();
	if (m_leftMousePressed && input.IsMouseButtonReleased(Editor::Panels::MouseButton::MOUSE_BUTTON_LEFT))
	{
		m_leftMousePressed = false;
		m_firstMouse = true;
	}

	if (m_middleMousePressed && input.IsMouseButtonReleased(Editor::Panels::MouseButton::MOUSE_BUTTON_MIDDLE))
	{
		m_middleMousePressed = false;
		m_firstMouse = true;
	}

	if (m_rightMousePressed && input.IsMouseButtonReleased(Editor::Panels::MouseButton::MOUSE_BUTTON_RIGHT))
	{
		m_rightMousePressed = false;
		m_firstMouse = true;
		// No current scene (the start page, or a project that was just closed) means no box to put
		// the mirror plane on: the plane keeps the value it has.
		auto* bvhService = m_view.GetBvhService();
		if (bvhService == nullptr) {
			return;
		}
		auto box = bvhService->GetSceneBoundingBox();
		if (box.isValid() ) {
			// The margin that keeps the plane off the model is the mirror plane's own business:
			// it scales with the scene (see ComputeMirrorPlane).
			Maths::FVector3 cameraForward = m_camera.GetTransform().GetWorldForward();
			Maths::FVector3 cameraPos = m_camera.GetPosition();
			mirrorPlane = ComputeMirrorPlane(cameraPos, cameraForward, box.pmin, box.pmax);
		}
	}
}
