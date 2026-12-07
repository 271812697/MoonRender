#pragma once
#include <Rendering/Data/PipelineState.h>
#include <Core/ECS/Actor.h>
#include <Core/ECS/Components/CModelRenderer.h>
#include <Core/Rendering/SceneRenderer.h>
#include <Core/Resources/MaterialAsset.h>
#include <Core/SceneSystem/SceneManager.h>

#include <Ecs/Entity.h>
#include <Ecs/ReflectionProbeData.h>
#include <Ecs/TransformRef.h>

#include <Rendering/Entities/Camera.h>
#include <Rendering/Features/DebugShapeRenderFeature.h>

#include <vector>

namespace Core::Rendering
{
	/**
	* Ensures that reflection probes data is provided to
	* the appropriate drawable entities.
	*/
	class ReflectionRenderFeature : public ::Rendering::Features::ARenderFeature
	{
	public:
		/**
		* Provided by the scene renderer, this descriptor contains
		* reflection probes to evaluate and provide to the drawables.
		*
		* A probe is an entity plus the two rows the passes read: its ReflectionProbeData (cubemaps,
		* framebuffer, capture state) and a TransformRef view of its pose. The descriptor is
		* rebuilt every frame, so those pointers are valid for that frame - the old shape kept a
		* component handle, which meant the render path had to resolve the editor object for every
		* probe it looked at.
		*/
		struct ReflectionDescriptor
		{
			struct Probe
			{
				Probe(
					Ecs::Entity p_entity,
					Ecs::ReflectionProbeData& p_data,
					Ecs::TransformManager& p_transforms)
					: entity(p_entity)
					, data(&p_data)
					, transform(p_transforms, p_entity)
				{
				}

				Ecs::Entity entity;
				Ecs::ReflectionProbeData* data = nullptr;
				/// The probe's pose (its entity's transform row).
				Ecs::TransformRef transform;
			};

			std::vector<Probe> probes;
		};

		/**
		* Constructor
		* @param p_renderer
		* @param p_executionPolicy
		*/
		ReflectionRenderFeature(
			::Rendering::Core::CompositeRenderer& p_renderer,
			::Rendering::Features::EFeatureExecutionPolicy p_executionPolicy
		);

		/**
		* Prepare a given reflection probe for rendering.
		* @param p_reflectionProbe
		*/
		void PrepareProbe(ReflectionDescriptor::Probe const& p_reflectionProbe);

		/**
		* Sends the reflection probe data to the material.
		* @param p_material
		* @param p_reflectionProbe (null: neutral probe data is sent)
		*/
		void SendProbeData(
			::Rendering::Data::MaterialInstance& p_material,
			ReflectionDescriptor::Probe const* p_reflectionProbe
		);

		/**
		* Bind the reflection probe data to the proper binding point.
		* @param p_reflectionProbe
		*/
		void BindProbe(
			ReflectionDescriptor::Probe const& p_reflectionProbe
		);

	private:
		std::unique_ptr<::Rendering::Data::BufferObject> m_defaultReflectionUbo;
	protected:
		virtual void OnBeginFrame(const ::Rendering::Data::FrameDescriptor& p_frameDescriptor) override;
		virtual void OnBeforeDraw(::Rendering::Data::PipelineState& p_pso, const ::Rendering::Entities::Drawable& p_drawable);
	};
}
