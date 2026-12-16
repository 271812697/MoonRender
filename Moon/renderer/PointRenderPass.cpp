#include <ranges>
#include <Ecs/MaterialOps.h>
#include <Core/Rendering/EngineDrawableDescriptor.h>
#include <Rendering/Backend/BackendResources.h>

#include "Core/Global/ServiceLocator.h"
#include "PointRenderPass.h"
#include "renderer/DebugSceneRenderer.h"
#include <glad/glad.h>
static ::Rendering::Resources::Model* sphere = nullptr;

Editor::Rendering::PointRenderPass::PointRenderPass(::Rendering::Core::CompositeRenderer& p_renderer)
	: ::Rendering::Core::ARenderPass(p_renderer)
{
	m_PointMaterial.SetMaterial(::Core::Global::ServiceLocator::Get<Editor::Core::Context>().shaderManager[":Shaders\\Point.shader"]);
	m_PointMaterial.SetDepthTest(true);
	sphere= ::Core::Global::ServiceLocator::Get<Editor::Core::Context>().modelManager[":Models/Sphere.fbx"];

}

void Editor::Rendering::PointRenderPass::Draw(::Rendering::Data::PipelineState p_pso)
{

	auto& debugSceneDescriptor = m_renderer.GetDescriptor<Editor::Rendering::DebugSceneRenderer::DebugSceneDescriptor>();
	//m_renderer.Clear(false, true, false);
	// The selected entity is what to draw the points of: both the model and the pose come out of
	// the scene's manager rows, so this pass never touches the editor object.
	auto& scene = m_renderer.GetDescriptor<::Core::Rendering::SceneRenderer::SceneDescriptor>().scene;
	auto const selectedEntity = debugSceneDescriptor.selectedEntity;
	if (!selectedEntity.isNull())
	{
		auto const& renderables = scene.GetManagers().GetRenderableManager();
		auto const& transforms = scene.GetManagers().GetTransformManager();
		auto const renderable = renderables.GetInstance(selectedEntity);
		auto* selectModel = renderable ? renderables.GetModel(renderable) : nullptr;
		auto const transform = transforms.GetInstance(selectedEntity);
		if (selectModel != nullptr && transform != 0) {
			auto engineDrawableDescriptor = ::Core::Rendering::EngineDrawableDescriptor{
			transforms.GetWorldMatrix(transform),
	        Maths::FMatrix4::Identity
			};
			
			auto selectMesh=selectModel->GetMeshes()[0];
			// The mesh holds handles now (see docs/RenderThreadPlan.md §8.45): the GL names the
			// fixed-function calls below need are resolved from them.
			const uint32_t sphereVao = ::Rendering::Backend::Records::VertexArrayName(
				sphere->GetMeshes()[0]->GetVertexArrayHandle());
			const uint32_t instanceVBO = ::Rendering::Backend::Records::BufferName(
				selectMesh->GetVertexBufferHandle());

			glBindVertexArray(sphereVao);
			glBindBuffer(GL_ARRAY_BUFFER, instanceVBO);
			// Instance attribute 5 = the position of each vertex of the selected
			// mesh. The stride has to come from the mesh: a model loaded from a file
			// uses the 14 float Vertex layout, while a STEP/topology batch uses the
			// 10 float VertexBVH one, and reading either with the other's stride
			// lands the points between vertices.
			glEnableVertexAttribArray(5);
			glVertexAttribPointer(
				5, 3, GL_FLOAT, GL_FALSE, selectMesh->GetVertexStride(), (void*)0);
			glVertexAttribDivisor(5, 1);  // ????????
			glBindVertexArray(0);
			glBindBuffer(GL_ARRAY_BUFFER, 0);
			m_PointMaterial.SetGPUInstances(selectMesh->GetVertexCount());
			auto stateMask = m_PointMaterial.GenerateStateMask();
			::Rendering::Entities::Drawable element;
			
			element.mesh = *sphere->GetMeshes()[0];
			element.material = m_PointMaterial.DefaultInstance();
			element.stateMask = stateMask;
			element.AddDescriptor(engineDrawableDescriptor);
			m_renderer.DrawEntity(p_pso, element);
		}
	}
}
