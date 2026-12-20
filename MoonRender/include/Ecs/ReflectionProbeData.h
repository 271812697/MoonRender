#pragma once

// ReflectionProbeData: the payload of a reflection probe row (Ecs::ReflectionProbeManager).
//
// It is the old Core::ECS::Components::CReflectionProbe data moved here: the cubemaps, the
// framebuffers they are captured into, the probe UBO, the capture state and the serialized
// settings. The component is now only a handle (manager + row), like CLight/CPostProcessStack.
//
// Two things differ from the component version on purpose:
//
//  - The GPU objects (cubemaps, framebuffers, UBO) are made on first use, not in the constructor.
//    A manager row has to be creatable without a GL context: the headless ECS tests build worlds,
//    and the editor makes probes in scenes that may never be rendered. Nothing is allocated until
//    a render pass prepares the probe (PrepareUBO) or asks for its framebuffer/cubemap.
//  - The ping-pong state is an index into the two arrays instead of a CircularIterator member.
//    CircularIterator (and PingPongFramebuffer, which derives from it) keeps a std::span to the
//    array it wraps, so moving the payload would leave that span pointing at the moved-from
//    object. The payload is moved whenever the component's staging copy takes or gives back a row.
//
// The pose is not stored here: PrepareUBO takes the transform, so the payload holds no pointer
// back into the ECS (and cannot dangle when the transform row moves or goes away).

#include <Rendering/Data/BufferObject.h>
#include <Rendering/Data/Framebuffer.h>
#include <Rendering/Data/Texture.h>
#include <Rendering/Entities/ITransform.h>

#include <Maths/FVector3.h>

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace Ecs
{
	/**
	* The data of a reflection probe: the GPU resources that capture the surroundings into a
	* cubemap, the capture state and the settings the component serializes.
	*/
	class ReflectionProbeData
	{
	public:
		enum class ERefreshMode : uint32_t
		{
			REALTIME,
			ONCE,
			ON_DEMAND
		};

		enum class ECaptureSpeed : uint32_t
		{
			ONE_FACE = 1,		// Capture one face per frame
			TWO_FACES = 2,		// Capture two faces per frame
			THREE_FACES = 3,	// Capture three faces per frame
			SIX_FACES = 6		// Capture all six faces per frame
		};

		enum class EInfluencePolicy : uint32_t
		{
			LOCAL,
			GLOBAL
		};

		ReflectionProbeData();
		~ReflectionProbeData();

		ReflectionProbeData(ReflectionProbeData const&) = delete;
		ReflectionProbeData& operator=(ReflectionProbeData const&) = delete;
		ReflectionProbeData(ReflectionProbeData&& p_other) noexcept;
		ReflectionProbeData& operator=(ReflectionProbeData&& p_other) noexcept;

		// --- settings (the serialized properties) -------------------------------------------

		void SetRefreshMode(ERefreshMode p_mode);
		ERefreshMode GetRefreshMode() const noexcept;

		void SetCaptureSpeed(ECaptureSpeed p_speed);
		ECaptureSpeed GetCaptureSpeed() const noexcept;

		void SetCapturePosition(Maths::FVector3 const& p_position);
		Maths::FVector3 const& GetCapturePosition() const noexcept;

		void SetBrightness(float p_brightness);
		float GetBrightness() const noexcept;

		void SetCubemapResolution(uint32_t p_resolution);
		uint32_t GetCubemapResolution() const noexcept;

		void SetInfluencePolicy(EInfluencePolicy p_policy);
		EInfluencePolicy GetInfluencePolicy() const noexcept;

		void SetInfluenceSize(Maths::FVector3 const& p_size);
		Maths::FVector3 const& GetInfluenceSize() const noexcept;

		void SetBoxProjection(bool p_enabled);
		bool IsBoxProjectionEnabled() const noexcept;

		// --- capture ------------------------------------------------------------------------

		/// Requests the cubemap to be updated (the next frame, unless p_forceImmediate).
		void RequestCapture(bool p_forceImmediate = false);

		/// Restarts the face progression (the old data is kept until a capture completes).
		void ResetCaptureProgress() noexcept { m_captureFaceIndex = 0; }

		/// The last complete cubemap: the one materials sample.
		std::shared_ptr<::Rendering::Data::Texture> GetCubemap() const;

		/// The cubemap faces to capture this frame (empty: nothing to do).
		std::vector<uint32_t> GetCaptureFaceIndices();

		/// The framebuffer the faces are rendered into.
		::Rendering::Data::Framebuffer& GetTargetFramebuffer() const;

		/// The probe UBO (the reflection render feature binds it).
		::Rendering::Data::BufferObject& GetUniformBuffer() const;

		/// Uploads this frame's probe data (position/rotation/brightness/box) to the UBO.
		void PrepareUBO(::Rendering::Entities::ITransform const& p_transform) const;

		/// Called after the last face was drawn: starts the mipmaps and flips the ping-pong.
		void NotifyCubemapComplete();

		bool IsDoubleBuffered() const noexcept;

	private:
		struct CaptureRequestDesc
		{
			bool forceImmediate = false;
		};

		/// The GPU objects of one probe, made on first use (see the top of this file).
		struct Resources
		{
			Resources();

			std::array<::Rendering::Data::Framebuffer, 2> framebuffers;
			std::array<std::shared_ptr<::Rendering::Data::Texture>, 2> cubemaps;
			std::unique_ptr<::Rendering::Data::BufferObject> uniformBuffer;
		};

		/// Makes the GPU objects if this probe has none yet.
		void EnsureResources() const;

		/// (Re)builds the cubemaps and their framebuffers for the current settings.
		void AllocateResources();

		/// Index of the cubemap being captured, and of the complete one materials sample.
		uint32_t BackIndex() const noexcept { return m_cubemapIndex; }
		uint32_t CompleteIndex() const noexcept { return (uint32_t(m_cubemapIndex) + 1u) % 2u; }

		/// Null until the probe is first used by a render pass.
		mutable std::unique_ptr<Resources> m_resources;

		/// Which of the two cubemaps is the back buffer (0 or 1).
		uint8_t m_cubemapIndex = 0;
		uint32_t m_captureFaceIndex = 0; // Current frame index in the capture process
		std::optional<CaptureRequestDesc> m_captureRequest = std::nullopt;
		bool m_isAnyCubemapComplete = false;

		// Serialized properties
		ERefreshMode m_refreshMode = ERefreshMode::REALTIME;
		ECaptureSpeed m_captureSpeed = ECaptureSpeed::ONE_FACE; // Number of faces to capture per frame
		uint32_t m_resolution = 512;
		Maths::FVector3 m_capturePosition{ 0.0f, 0.0f, 0.0f };
		float m_brightness = 1.0f;
		EInfluencePolicy m_influencePolicy = EInfluencePolicy::GLOBAL;
		Maths::FVector3 m_influenceSize{ 10.0f, 10.0f, 10.0f };
		bool m_boxProjection = false;
	};
}
