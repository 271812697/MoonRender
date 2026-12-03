#include "Interactive/Widgets/AxisTranslationWidget.h"
#include "Interactive/Im3DRenderer.h"
#include "Interactive/MathUtil/MathUtil.h"
#include "Core/Global/ServiceLocator.h"
#include "Rendering/Resources/Mesh.h"
#include "Rendering/Resources/Model.h"
#include "renderer/Context.h"
#include "Interactive/GizmoBehaviour.h"
#include "renderer/SceneView.h"
#include "Interactive/ViewData.h"
#include <cmath>
namespace MOON {
		// Same FIXED_SCALE ratio as GizmoCell.shader (see ClipPlane.cpp for the full
	// derivation): the widget is scaled by ratio / refRatio so it keeps a
	// constant screen size as the camera moves. The reference ratio is captured
	// on the first frame, locking the gizmo to the size it had when it appeared.
	static float ComputeFixedScaleRatio(
		Editor::Panels::SceneView& p_view,
		const Eigen::Vector3f& p_worldPos)
	{
		const auto* camera = p_view.GetCamera();
		if (!camera) return 1.0f;

		const auto& projection = camera->GetProjectionMatrix();
		const float proj11 = projection(1, 1);
		const float screenHeight = static_cast<float>(p_view.GetRenderer().GetFrameDescriptor().renderHeight);
		if (proj11 <= 0.0f || screenHeight <= 0.0f) return 1.0f;

		if (camera->GetProjectionMode() == ::Rendering::Settings::EProjectionMode::ORTHOGRAPHIC)
		{
			return 400.0f / (proj11 * screenHeight);
		}

		const Maths::FVector3 viewPos = camera->GetViewMatrix().MulPoint(
			Maths::FVector3{ p_worldPos.x(), p_worldPos.y(), p_worldPos.z() });
		const float depth = std::abs(viewPos.z);
		return 400.0f * depth / (proj11 * screenHeight);
	}
class AxisTranslationWidget::Internal {
	public:
		Internal(AxisTranslationWidget*s):self(s){}
		~Internal(){}
	private:
		friend AxisTranslationWidget;
		AxisTranslationWidget* self = nullptr;
		Eigen::Vector3f center = {0,0,0};
		Eigen::Vector3f normal = { 1,0,0 };
		
		Eigen::Vector3f originCenter = {0,0,0};
		WidgetViewData viewData;
		GizmoAxisTranslate transLatePick;
		
		std::string curHitTarget = "";
		float mRefScaleRatio = -1.0f;
		float mLastScale = 1.0f;
	};
	AxisTranslationWidget::AxisTranslationWidget(const std::string& name):EventWidget(name), mInternal(new Internal(this)),mState(Stop)
	{
		std::vector<Eigen::Vector3f>f;
		Maths::FMatrix4 matrix =Maths::FMatrix4::Translation({ 0,0,0 }) * Maths::FMatrix4::Scaling({ 10,10,10 });
		auto model = GetModelService[":Models/Arrow_Translate.fbx"];
		for (auto mesh : model->GetMeshes()) {
			int vcnt = mesh->GetVertexCount();
			int icnt = mesh->GetIndexCount();
			int num = icnt > 0 ? icnt : vcnt;
			for (int i = 0; i < num; i += 3) {
				auto v0 = Maths::FMatrix4::MulPoint(matrix, mesh->GetVertexPosition(i));
				auto v1 = Maths::FMatrix4::MulPoint(matrix, mesh->GetVertexPosition(i + 1));
				auto v2 = Maths::FMatrix4::MulPoint(matrix, mesh->GetVertexPosition(i + 2));
				f.push_back(Eigen::Vector3f(v0.x,v0.y,v0.z));
				f.push_back(Eigen::Vector3f(v1.x, v1.y, v1.z));
				f.push_back(Eigen::Vector3f(v2.x, v2.y, v2.z));
			}
		}
		mInternal->viewData.setTriangleFace("Arrow", f, {255,255,255,0});
		setActive(true);
		configureOnViewParameters();
	}
	AxisTranslationWidget::~AxisTranslationWidget()
	{
		delete mInternal;
	}
	void AxisTranslationWidget::onUpdate()
	{
		const float ratio = ComputeFixedScaleRatio(*m_sceneView, mInternal->center);
		// One on-screen size, whatever camera happened to be looking when the handle appeared.
		//
		// The handle used to freeze the ratio of its first frame and scale by how far the camera
		// had moved since, which keeps it constant - at the size that first frame gave it. Start
		// with the camera far away and it came out a few pixels wide. The ratio is inversely
		// proportional to pixels per world unit (200 of them per unit, see
		// ComputeFixedScaleRatio), so scaling by the ratio itself and dividing by the size the
		// arrow is modelled at gives a target measured in pixels instead of in what the camera
		// saw first.
		constexpr float kAuthoredWorldSize = 10.0f;
		constexpr float kTargetPixels = 110.0f;
		const float scale = kTargetPixels * ratio / (200.0f * kAuthoredWorldSize);
		mInternal->mLastScale = scale;

		Eigen::Matrix4f scaleMat = Eigen::Matrix4f::Identity();
		scaleMat(0, 0) = scaleMat(1, 1) = scaleMat(2, 2) = scale;

		const auto& faces = mInternal->viewData.getFaces();
		// 法线在 WidgetViewData 构造三角形时就算好了（TriangleFace::RebuildNormals）。
		renderer->pushEnableLit(true);
		for (int i = 0; i < faces.size(); i++) {
			renderer->pushMatrix(faces[i].model * scaleMat);
			renderer->drawTriangleList(faces[i].faces, faces[i].normals, 1.0, faces[i].color);
			renderer->popMatrix();
		}
		renderer->popEnableLit();

		updateOnViewParameter();
	}
	void AxisTranslationWidget::setUpOrigin(float x, float y, float z)
	{
		mInternal->center = Eigen::Vector3f(x, y, z);
		mInternal->originCenter = mInternal->center;
		TriangleFace* face;
		if (mInternal->viewData.getTriangleFace("Arrow", face)) {
			face->model.block(0, 3, 3, 1) = mInternal->center;
		}
	}
	void AxisTranslationWidget::setUpDir(float x, float y, float z)
	{
		mInternal->normal = Eigen::Vector3f(x,y,z).normalized();
		TriangleFace* face;
		if (mInternal->viewData.getTriangleFace("Arrow",face)) {
			face->model.block(0, 0, 3, 3) = RotationMatrixZ(mInternal->normal);
		}
	}

	void AxisTranslationWidget::setUpScale(float s)
	{
		mInternal->viewData.setTriangleFaceScale("Arrow",s);
	}


	float AxisTranslationWidget::getLength()
	{
		return (mInternal->originCenter - mInternal->center).norm();
	}

	void AxisTranslationWidget::setLength(float len)
	{
		mInternal->center = len * mInternal->normal + mInternal->originCenter;
		TriangleFace* face;
		if (mInternal->viewData.getTriangleFace("Arrow", face)) {
			face->model.block(0, 3, 3, 1) = mInternal->center;
		}
	}

	void AxisTranslationWidget::configureOnViewParameters()
	{
		// No label: the arrow already says what the number is, and the box is a bare
		// input field beside its tip.
		m_onViewParameters.add("length", false);
		if (OnViewParameter* parameter = m_onViewParameters.at(0)) {
			parameter->setVisible(false);
		}

		// Typing edits the text only: the number is applied when it is confirmed (enter),
		// so the owner is rebuilt once per accepted value instead of once per keystroke.
		m_onViewParameters.onEditingFinished = [this](int, double p_value) {
			setLength(static_cast<float>(p_value));
			InvokeEvent(AxisTranslationEvent::LengthChange);
			endLengthEdit();
		};
		// Escape (or the mouse leaving the handle) drops what was typed without touching
		// the length: nothing was applied while the text was being edited.
		m_onViewParameters.onReleased = [this](int) {
			if (OnViewParameter* parameter = m_onViewParameters.at(0)) {
				parameter->setValue(getLength());
			}
		};
	}

	void AxisTranslationWidget::updateOnViewParameter()
	{
		OnViewParameter* parameter = m_onViewParameters.at(0);
		if (parameter == nullptr) {
			return;
		}

		// Visible while the handle is hovered or dragged, and kept up while the box has
		// the keyboard: the mouse can leave the arrow on its way to the box, and hiding
		// it then would make the number impossible to reach.
		const bool shown = mState != Stop || m_onViewParameters.isEditing();
		parameter->setVisible(shown);
		if (shown && m_sceneView != nullptr) {
			// The box sits next to the arrow tip, the way FreeCAD puts the spin box next
			// to the point the number belongs to. The tip is in world space; the box is
			// a Qt child of the viewport, so it takes viewport pixels.
			const Maths::FVector2 screen = m_sceneView->worldToScreen(Maths::FVector3{
				mInternal->center.x(), mInternal->center.y(), mInternal->center.z() });
			parameter->setScreenPosition(screen.x + 18.0f, screen.y - 12.0f);
			if (!parameter->isSet()) {
				parameter->setValue(getLength());
			}
		}
		m_onViewParameters.update();
	}

	void AxisTranslationWidget::endLengthEdit()
	{
		if (mState != AxisT) {
			return;
		}
		mState = Hot;
		mInternal->viewData.setTriangleFace("Arrow", Eigen::Vector4<uint8_t>(255, 255, 255, 0));
	}

	void AxisTranslationWidget::onSetActive(bool p_flag)
	{
		if (p_flag) {
			return;
		}
		// A handle that goes away must not leave its box behind: the box is a child of
		// the viewport, not of this widget, so nothing else would take it down.
		mState = Stop;
		if (OnViewParameter* parameter = m_onViewParameters.at(0)) {
			parameter->release();
			parameter->setVisible(false);
		}
		m_onViewParameters.update();
	}

	void AxisTranslationWidget::onLeftMousePressed()
	{
		if(mState==Hot) {
			if (mInternal->curHitTarget == "Arrow") {
				mState = AxisT;
				mInternal->viewData.setTriangleFace("Arrow", Eigen::Vector4<uint8_t>(255, 0, 255, 255));
				mInternal->transLatePick.startPick(mInternal->normal, mInternal->center);
				// The drag is also the moment to type a length: the box takes the
				// keyboard, released so that this drag starts from the mouse's value.
				if (OnViewParameter* parameter = m_onViewParameters.at(0)) {
					parameter->release();
					parameter->setFocus();
				}
			}
		}
	}
	void AxisTranslationWidget::onLeftMouseReleased()
	{
		if (mState == AxisT ) {
			mState = Hot;
			mInternal->viewData.setTriangleFace("Arrow", Eigen::Vector4<uint8_t>(255, 255, 255, 0));
			if (!mImInvoke) {
				this->InvokeEvent(AxisTranslationEvent::LengthChange);
			}
		}
	}
	void AxisTranslationWidget::onMouseMove()
	{	
		if (mState == Stop) {	
			auto ray=m_sceneView->GetMouseRay();
			Ray it(Eigen::Vector3f(ray.origin_.x, ray.origin_.y, ray.origin_.z), Eigen::Vector3f(ray.direction_.x, ray.direction_.y, ray.direction_.z));
			mInternal->curHitTarget =mInternal->viewData.hitFace(it, mInternal->mLastScale);
			if (mInternal->curHitTarget == "Arrow") {
				mState = Hot;
				mInternal->viewData.setTriangleFace("Arrow", Eigen::Vector4<uint8_t>(255,0,0,255));
			}
		}
		else if (mState == Hot) {
			
			auto ray = m_sceneView->GetMouseRay();
			Ray it(Eigen::Vector3f(ray.origin_.x, ray.origin_.y, ray.origin_.z), Eigen::Vector3f(ray.direction_.x, ray.direction_.y, ray.direction_.z));
			mInternal->curHitTarget = mInternal->viewData.hitFace(it, mInternal->mLastScale);
			if (mInternal->curHitTarget == "") {
				mState = Stop;
				mInternal->viewData.setTriangleFace("Arrow", Eigen::Vector4<uint8_t>(255, 255, 255, 0));
				// The keyboard goes back to the viewport with the handle.
				if (OnViewParameter* parameter = m_onViewParameters.at(0)) {
					parameter->release();
				}
			}
		}
		else if (mState==AxisT) {
			auto& param = renderer->getFrameParam();
			mInternal->transLatePick.apply(param.rayDirection, param.rayOrigin, mInternal->center);
			TriangleFace* face;
			if (mInternal->viewData.getTriangleFace("Arrow", face)) {
				face->model.block(0, 3, 3, 1) = mInternal->center;
			}
			if (mImInvoke) {
				this->InvokeEvent(AxisTranslationEvent::LengthChange);
			}
		}
	}
}