#include <Core/Rendering/EngineDrawableDescriptor.h>
#include "DebugModelRenderFeature.h"
#include "Core/Global/ServiceLocator.h"
#include "Core/ResourceManagement/ModelManager.h"
#include "Core/ResourceManagement/ShaderManager.h"
#include "OutlineRenderFeature.h"
#include <Rendering/Utils/Conversions.h>

#include <Ecs/Scene.h>
#include <Ecs/CameraManager.h>
#include <Ecs/EntityInfoManager.h>
#include <Ecs/ReflectionProbeManager.h>
#include <Ecs/RenderableManager.h>
#include <Ecs/TransformManager.h>

namespace
{
	constexpr uint32_t kStencilMask = 0xFF;
	constexpr int32_t kStencilReference = 1;
	constexpr std::string_view kOutlinePassName = "OUTLINE_PASS";

	/** The children of an entity, walked through the transform columns: the hierarchy used
	 * to be read off the editor object's child list, and the transform manager is where it
	 * lives now. The order does not matter here - both passes just draw. */
	template<typename F>
	void ForEachChild(::Ecs::Scene& p_scene, ::Ecs::Entity p_entity, F&& p_fn)
	{
		::Ecs::TransformManager& transforms = p_scene.GetManagers().GetTransformManager();
		const ::Ecs::TransformManager::Instance instance = transforms.GetInstance(p_entity);
		if (instance == 0)
		{
			return;
		}
		for (auto child = transforms.GetFirstChild(instance);
			child != 0;
			child = transforms.GetNextSibling(child))
		{
			p_fn(transforms.GetEntity(child));
		}
	}
}

Editor::Rendering::OutlineRenderFeature::OutlineRenderFeature(
	::Rendering::Core::CompositeRenderer& p_renderer,
	::Rendering::Features::EFeatureExecutionPolicy p_executionPolicy
) :
	::Rendering::Features::ARenderFeature(p_renderer, p_executionPolicy)
{
	/* Stencil Fill Material */
	m_stencilFillMaterial.SetMaterial(GetShaderService[":Shaders/OutlineFallback.shader"]);

	/* Outline Material */
	m_outlineMaterial.SetMaterial(GetShaderService[":Shaders/OutlineFallback.shader"]);
}

void Editor::Rendering::OutlineRenderFeature::DrawOutline(
	::Ecs::Scene& p_scene,
	::Ecs::Entity p_entity,
	const Maths::FVector4& p_color,
	float p_thickness
)
{
	DrawStencilPass(p_scene, p_entity);
	DrawOutlinePass(p_scene, p_entity, p_color, p_thickness);
}

void Editor::Rendering::OutlineRenderFeature::DrawStencilPass(::Ecs::Scene& p_scene, ::Ecs::Entity p_entity)
{
	auto pso = m_renderer.CreatePipelineState();

	pso.stencilTest = true;
	pso.stencilWriteMask = kStencilMask;
	pso.stencilFuncRef = kStencilReference;
	pso.stencilFuncMask = kStencilMask;
	pso.stencilOpFail = ::Rendering::Settings::EOperation::REPLACE;
	pso.depthOpFail = ::Rendering::Settings::EOperation::REPLACE;
	pso.bothOpFail = ::Rendering::Settings::EOperation::REPLACE;
	pso.colorWriting.mask = 0x00;

	DrawEntityToStencil(pso, p_scene, p_entity);
}

void Editor::Rendering::OutlineRenderFeature::DrawOutlinePass(::Ecs::Scene& p_scene, ::Ecs::Entity p_entity, const Maths::FVector4& p_color, float p_thickness)
{
	auto pso = m_renderer.CreatePipelineState();

	pso.stencilTest = true;
	pso.stencilOpFail = ::Rendering::Settings::EOperation::KEEP;
	pso.depthOpFail = ::Rendering::Settings::EOperation::KEEP;
	pso.bothOpFail = ::Rendering::Settings::EOperation::REPLACE;
	pso.stencilFuncOp = ::Rendering::Settings::EComparaisonAlgorithm::NOTEQUAL;
	pso.stencilFuncRef = kStencilReference;
	pso.stencilFuncMask = kStencilMask;
	pso.rasterizationMode = ::Rendering::Settings::ERasterizationMode::LINE;
	pso.lineWidthPow2 = ::Rendering::Utils::Conversions::FloatToPow2(p_thickness);

	DrawEntityOutline(pso, p_scene, p_entity, p_color);
}

void Editor::Rendering::OutlineRenderFeature::DrawEntityToStencil(::Rendering::Data::PipelineState p_pso, ::Ecs::Scene& p_scene, ::Ecs::Entity p_entity)
{
	// "Switched off" is the effective state - the info manager walks the ancestry, so a
	// hidden ancestor takes its whole subtree with it, as it did when this asked the actor.
	if (!p_scene.GetManagers().GetEntityInfoManager().IsActive(p_entity))
	{
		return;
	}

	::Ecs::TransformManager& transforms = p_scene.GetManagers().GetTransformManager();
	const ::Ecs::TransformManager::Instance instance = transforms.GetInstance(p_entity);
	if (instance == 0)
	{
		return;
	}

	/* Render static mesh outline and bounding spheres */
	::Ecs::RenderableManager& renderables = p_scene.GetManagers().GetRenderableManager();
	::Ecs::MaterialManager& materials = p_scene.GetManagers().GetMaterialManager();
	const ::Ecs::RenderableManager::Instance renderable = renderables.GetInstance(p_entity);
	if (renderable != 0)
	{
		if (::Rendering::Resources::Model* model = renderables.GetModel(renderable))
		{
			const ::Ecs::MaterialManager::Instance material = materials.GetInstance(p_entity);
			if (material != 0)
			{
				DrawModelToStencil(
					p_pso,
					transforms.GetWorldMatrix(instance),
					*model,
					materials.Get(material).materials
				);
			}
		}
	}

	/* Render camera component outline */
	if (p_scene.GetManagers().GetCameraManager().HasComponent(p_entity))
	{
		auto translation = Maths::FMatrix4::Translation(transforms.GetWorldPosition(instance));
		auto rotation = Maths::FQuaternion::ToMatrix4(transforms.GetWorldRotation(instance));
		auto model = translation * rotation;
		DrawModelToStencil(p_pso, model, *GetModelService[":Models/Camera.fbx"]);
	}

	if (p_scene.GetManagers().GetReflectionProbeManager().HasComponent(p_entity))
	{
		const ::Ecs::ReflectionProbeData& probe =
			p_scene.GetManagers().GetReflectionProbeManager().GetData(
				p_scene.GetManagers().GetReflectionProbeManager().GetInstance(p_entity));
		const auto translation = Maths::FMatrix4::Translation(
			transforms.GetWorldPosition(instance) + probe.GetCapturePosition()
		);
		const auto rotation = Maths::FQuaternion::ToMatrix4(transforms.GetWorldRotation(instance));
		const auto scale = Maths::FMatrix4::Scaling({ 0.5f, 0.5f, 0.5f });
		const auto model = translation * rotation * scale;
		DrawModelToStencil(p_pso, model, *GetModelService[":Models/Sphere.fbx"]);
	}

	ForEachChild(p_scene, p_entity, [this, p_pso, &p_scene](::Ecs::Entity p_child)
	{
		DrawEntityToStencil(p_pso, p_scene, p_child);
	});
}

void Editor::Rendering::OutlineRenderFeature::DrawEntityOutline(
	::Rendering::Data::PipelineState p_pso,
	::Ecs::Scene& p_scene,
	::Ecs::Entity p_entity,
	const Maths::FVector4& p_color
)
{
	if (!p_scene.GetManagers().GetEntityInfoManager().IsActive(p_entity))
	{
		return;
	}

	::Ecs::TransformManager& transforms = p_scene.GetManagers().GetTransformManager();
	const ::Ecs::TransformManager::Instance instance = transforms.GetInstance(p_entity);
	if (instance == 0)
	{
		return;
	}

	::Ecs::RenderableManager& renderables = p_scene.GetManagers().GetRenderableManager();
	::Ecs::MaterialManager& materials = p_scene.GetManagers().GetMaterialManager();
	const ::Ecs::RenderableManager::Instance renderable = renderables.GetInstance(p_entity);
	if (renderable != 0)
	{
		if (::Rendering::Resources::Model* model = renderables.GetModel(renderable))
		{
			const ::Ecs::MaterialManager::Instance material = materials.GetInstance(p_entity);
			if (material != 0)
			{
				DrawModelOutline(
					p_pso,
					transforms.GetWorldMatrix(instance),
					*model,
					p_color,
					materials.Get(material).materials
				);
			}
		}
	}

	if (p_scene.GetManagers().GetCameraManager().HasComponent(p_entity))
	{
		auto translation = Maths::FMatrix4::Translation(transforms.GetWorldPosition(instance));
		auto rotation = Maths::FQuaternion::ToMatrix4(transforms.GetWorldRotation(instance));
		auto model = translation * rotation;
		DrawModelOutline(p_pso, model, *GetModelService[":Models/Camera.fbx"], p_color);
	}

	if (p_scene.GetManagers().GetReflectionProbeManager().HasComponent(p_entity))
	{
		const ::Ecs::ReflectionProbeData& probe =
			p_scene.GetManagers().GetReflectionProbeManager().GetData(
				p_scene.GetManagers().GetReflectionProbeManager().GetInstance(p_entity));
		const auto translation = Maths::FMatrix4::Translation(
			transforms.GetWorldPosition(instance) + probe.GetCapturePosition()
		);
		const auto rotation = Maths::FQuaternion::ToMatrix4(transforms.GetWorldRotation(instance));
		const auto scale = Maths::FMatrix4::Scaling({ 0.5f, 0.5f, 0.5f });
		const auto model = translation * rotation * scale;
		DrawModelOutline(p_pso, model, *GetModelService[":Models/Sphere.fbx"], p_color);
	}

	ForEachChild(p_scene, p_entity, [this, p_pso, &p_scene, &p_color](::Ecs::Entity p_child)
	{
		DrawEntityOutline(p_pso, p_scene, p_child, p_color);
	});
}

void Editor::Rendering::OutlineRenderFeature::DrawModelToStencil(
	::Rendering::Data::PipelineState p_pso,
	const Maths::FMatrix4& p_worldMatrix,
	::Rendering::Resources::Model& p_model,
	Tools::Utils::OptRef<const ::Ecs::MaterialData::MaterialList> p_materials
)
{
	const std::string outlinePassName{ kOutlinePassName };

	for (auto mesh : p_model.GetMeshes())
	{
		auto getStencilMaterial = [&]() -> ::Rendering::Data::MaterialInstance& {
			auto material = p_materials.has_value() ? p_materials->at(mesh->GetMaterialIndex()[0]) : nullptr;
			if (material && material->IsValid() && material->HasPass(outlinePassName))
			{
				return *material;
			}
			return m_stencilFillMaterial.DefaultInstance();
			};

		auto& targetMaterial = getStencilMaterial();

		auto stateMask = targetMaterial.GenerateStateMask();

		auto engineDrawableDescriptor = ::Core::Rendering::EngineDrawableDescriptor{
			p_worldMatrix,
			Maths::FMatrix4::Identity
		};

		::Rendering::Entities::Drawable element;
		element.mesh = *mesh;
		element.material = targetMaterial;
		element.stateMask = stateMask;
		element.stateMask.depthTest = false;
		element.stateMask.colorWriting = false;
		element.pass = outlinePassName;

		element.AddDescriptor(engineDrawableDescriptor);

		m_renderer.DrawEntity(p_pso, element);
	}
}

void Editor::Rendering::OutlineRenderFeature::DrawModelOutline(
	::Rendering::Data::PipelineState p_pso,
	const Maths::FMatrix4& p_worldMatrix,
	::Rendering::Resources::Model& p_model,
	const Maths::FVector4& p_color,
	Tools::Utils::OptRef<const ::Ecs::MaterialData::MaterialList> p_materials
)
{
	const std::string outlinePassName{ kOutlinePassName };

	for (auto mesh : p_model.GetMeshes())
	{
		auto getStencilMaterial = [&]() -> ::Rendering::Data::MaterialInstance& {
			auto material = p_materials.has_value() ? p_materials->at(mesh->GetMaterialIndex()[0]) : nullptr;
			if (material && material->IsValid() && material->HasPass(outlinePassName))
			{
				return *material;
			}
			return m_stencilFillMaterial.DefaultInstance();
			};

		auto& targetMaterial = getStencilMaterial();

		// Set the outline color property if it exists
		if (targetMaterial.GetProperty("_OutlineColor"))
		{
			targetMaterial.SetProperty("_OutlineColor", p_color);
		}

		auto stateMask = targetMaterial.GenerateStateMask();

		auto engineDrawableDescriptor = ::Core::Rendering::EngineDrawableDescriptor{
			p_worldMatrix,
			Maths::FMatrix4::Identity
		};

		::Rendering::Entities::Drawable drawable;
		drawable.mesh = *mesh;
		drawable.material = targetMaterial;
		drawable.stateMask = stateMask;
		drawable.stateMask.depthTest = false;
		drawable.pass = outlinePassName;

		drawable.AddDescriptor(engineDrawableDescriptor);

		m_renderer.DrawEntity(p_pso, drawable);
	}
}
