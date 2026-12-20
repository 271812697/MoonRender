#include "Ecs/ReflectionProbeData.h"

#include <format>

#include <Maths/FMatrix4.h>
#include <Maths/FQuaternion.h>
#include <Maths/FVector4.h>
#include <Rendering/Data/Renderbuffer.h>

#include <cassert>

namespace
{
	/// The probe UBO, in the layout the shaders declare as ubo_ReflectionProbeData.
	constexpr size_t kUBOSize =
		sizeof(Maths::FVector4) +	// Position (vec3)
		sizeof(Maths::FMatrix4) +	// Rotation (mat3)
		sizeof(Maths::FVector4) +	// Box Center (vec3)
		sizeof(Maths::FVector4) +	// Box Extents (vec3)
		sizeof(float) +				// Brightness (float)
		sizeof(int) +				// Box Projection (bool)
		sizeof(int);                //Local

	constexpr char const* kFramebufferName = "ReflectionProbeFramebuffer";

	bool RequiresDoubleBuffering(Ecs::ReflectionProbeData::ECaptureSpeed p_speed)
	{
		return p_speed != Ecs::ReflectionProbeData::ECaptureSpeed::SIX_FACES;
	}
}

Ecs::ReflectionProbeData::Resources::Resources() :
	framebuffers{
		::Rendering::Data::Framebuffer{ std::format("{}PingPong{}", kFramebufferName, 0) },
		::Rendering::Data::Framebuffer{ std::format("{}PingPong{}", kFramebufferName, 1) }
	},
	uniformBuffer{ std::make_unique<::Rendering::Data::BufferObject>(::Rendering::Settings::EBufferType::UNIFORM) }
{
	uniformBuffer->Allocate(kUBOSize, ::Rendering::Settings::EAccessSpecifier::STREAM_DRAW);
}

Ecs::ReflectionProbeData::ReflectionProbeData() = default;

Ecs::ReflectionProbeData::~ReflectionProbeData() = default;

Ecs::ReflectionProbeData::ReflectionProbeData(ReflectionProbeData&& p_other) noexcept = default;

Ecs::ReflectionProbeData& Ecs::ReflectionProbeData::operator=(ReflectionProbeData&& p_other) noexcept = default;

void Ecs::ReflectionProbeData::SetRefreshMode(ERefreshMode p_mode)
{
	m_refreshMode = p_mode;
}

Ecs::ReflectionProbeData::ERefreshMode Ecs::ReflectionProbeData::GetRefreshMode() const noexcept
{
	return m_refreshMode;
}

void Ecs::ReflectionProbeData::SetCaptureSpeed(ECaptureSpeed p_speed)
{
	const bool requiredDoubleBuffering = IsDoubleBuffered();
	const bool willRequireDoubleBuffering = RequiresDoubleBuffering(p_speed);

	m_captureSpeed = p_speed;
	m_captureFaceIndex = 0; // Reset the capture face index, to make sure we start from the first face again.

	// Progressive uses double buffering, while immediate (6 face per frame) doesn't.
	// This makes sure that the proper resources are allocated for the given refresh mode.
	// (Nothing to reallocate while the probe has not been used by a render pass yet: the first
	// allocation reads the settings as they are then.)
	if (m_resources && requiredDoubleBuffering != willRequireDoubleBuffering)
	{
		AllocateResources();
	}
}

Ecs::ReflectionProbeData::ECaptureSpeed Ecs::ReflectionProbeData::GetCaptureSpeed() const noexcept
{
	return m_captureSpeed;
}

void Ecs::ReflectionProbeData::SetCapturePosition(Maths::FVector3 const& p_position)
{
	m_capturePosition = p_position;
}

Maths::FVector3 const& Ecs::ReflectionProbeData::GetCapturePosition() const noexcept
{
	return m_capturePosition;
}

void Ecs::ReflectionProbeData::SetBrightness(float p_brightness)
{
	m_brightness = p_brightness;
}

float Ecs::ReflectionProbeData::GetBrightness() const noexcept
{
	return m_brightness;
}

void Ecs::ReflectionProbeData::SetCubemapResolution(uint32_t p_resolution)
{
	assert(p_resolution > 0 && "Cubemap resolution must be greater than 0");
	assert((p_resolution & (p_resolution - 1)) == 0 && "Cubemap resolution must be a power of 2");

	if (p_resolution != m_resolution)
	{
		m_resolution = p_resolution;

		if (m_resources)
		{
			AllocateResources();
		}
	}
}

uint32_t Ecs::ReflectionProbeData::GetCubemapResolution() const noexcept
{
	return m_resolution;
}

void Ecs::ReflectionProbeData::SetInfluencePolicy(EInfluencePolicy p_policy)
{
	m_influencePolicy = p_policy;
}

Ecs::ReflectionProbeData::EInfluencePolicy Ecs::ReflectionProbeData::GetInfluencePolicy() const noexcept
{
	return m_influencePolicy;
}

void Ecs::ReflectionProbeData::SetInfluenceSize(Maths::FVector3 const& p_size)
{
	m_influenceSize = p_size;
}

Maths::FVector3 const& Ecs::ReflectionProbeData::GetInfluenceSize() const noexcept
{
	return m_influenceSize;
}

void Ecs::ReflectionProbeData::SetBoxProjection(bool p_enabled)
{
	m_boxProjection = p_enabled;
}

bool Ecs::ReflectionProbeData::IsBoxProjectionEnabled() const noexcept
{
	return m_boxProjection;
}

void Ecs::ReflectionProbeData::RequestCapture(bool p_forceImmediate)
{
	m_captureFaceIndex = 0;

	if (m_captureRequest.has_value() && m_captureRequest->forceImmediate)
	{
		// If a request already exists and is set to force immediate,
		// we ignore the new request.
		return;
	}

	m_captureRequest = {
		.forceImmediate = p_forceImmediate
	};
}

std::shared_ptr<::Rendering::Data::Texture> Ecs::ReflectionProbeData::GetCubemap() const
{
	EnsureResources();

	const auto& target =
		IsDoubleBuffered() ?
		m_resources->cubemaps[CompleteIndex()] :
		m_resources->cubemaps[0];

	assert(target != nullptr && "Cubemap is not initialized");
	return target;
}

void Ecs::ReflectionProbeData::PrepareUBO(::Rendering::Entities::ITransform const& p_transform) const
{
	const auto& probePosition = p_transform.GetWorldPosition() + m_capturePosition;
	const auto& boxPosition = p_transform.GetWorldPosition();
	const auto& probeRotation = p_transform.GetWorldRotation();
	const auto& probeRotationMatrix = Maths::FQuaternion::ToMatrix3(Maths::FQuaternion::Normalize(probeRotation));

	// UBO is padding sensitive, so we need to ensure proper alignment.
#pragma pack(push, 1)
	struct
	{
		Maths::FVector4 position;
		Maths::FMatrix4 rotation;
		Maths::FVector4 boxCenter;
		Maths::FVector4 boxHalfExtents;
		float brightness;
		bool boxProjection;
		std::byte padding1[3];
		bool local;
		std::byte padding2[3];
	} uboDataPage{
		.position = probePosition,
		.rotation = probeRotationMatrix,
		.boxCenter = boxPosition,
		.boxHalfExtents = m_influenceSize,
		.brightness = m_brightness,
		.boxProjection = m_boxProjection && m_influencePolicy == EInfluencePolicy::LOCAL,
		.local = m_influencePolicy == EInfluencePolicy::LOCAL,
	};
#pragma pack(pop)

	static_assert(sizeof(uboDataPage) == kUBOSize, "UBO data size mismatch");

	GetUniformBuffer().Upload(&uboDataPage);
}

std::vector<uint32_t> Ecs::ReflectionProbeData::GetCaptureFaceIndices()
{
	auto targetFaceCount = [&]() -> uint32_t {
		const bool captureRequested = m_captureRequest.has_value();
		const bool immediateCaptureRequested =
			(captureRequested && m_captureRequest->forceImmediate) ||
			// Always make sure to capture all faces immediately when no cubemap is complete,
			// unless we are in "on demand" mode.
			(m_refreshMode != ERefreshMode::ON_DEMAND && !m_isAnyCubemapComplete);

		if (immediateCaptureRequested)
		{
			return 6; // Capture all faces immediately
		}

		if (captureRequested || m_refreshMode == ERefreshMode::REALTIME)
		{
			return static_cast<uint32_t>(m_captureSpeed);
		}

		return 0;
		}();

		if (targetFaceCount == 0)
		{
			return {}; // No faces to capture
		}

		const auto lastIndex = m_captureFaceIndex + (targetFaceCount - 1);

		assert(
			lastIndex < 6&&
			"We shouldn't request more than one cubemap to be modified at a time."
			// Expected indices are:
			// [0, 1, 2, 3, 4, 5] for 6 faces per frame,
			// [0, 1, 2], [3, 4, 5] for 3 faces per frame,
			// [0, 1], [2, 3], [4, 5] for 2 faces per frame,
			// [0], [1], [2], [3], [4], [5] for 1 face per frame.
		);

		std::vector<uint32_t> faceIndices;
		faceIndices.reserve(targetFaceCount);

		for (uint32_t i = m_captureFaceIndex; i <= lastIndex; ++i)
		{
			faceIndices.push_back(i);
		}

		// Update the index for the next capture
		m_captureFaceIndex = (lastIndex + 1) % 6;

		return faceIndices;
}

void Ecs::ReflectionProbeData::NotifyCubemapComplete()
{
	EnsureResources();

	if (m_captureRequest)
	{
		m_captureRequest.reset(); // Discard the capture request after processing it.
	}

	// This is to keep track of whether any cubemap is complete.
	// Useful to ensure that we always have a valid cubemap to present.
	m_isAnyCubemapComplete = true;

	// Once the cubemap is complete, we can generate the mipmaps
	// that will be used to sample the average color of the cubemap (diffuse IBL).
	m_resources->cubemaps[BackIndex()]->GenerateMipmaps();

	// When using double buffering (i.e. progressive capture), we need to
	// update which buffer is the back buffer and which one is the complete buffer (presented to shaders).
	if (IsDoubleBuffered())
	{
		m_cubemapIndex = uint8_t((uint32_t(m_cubemapIndex) + 1u) % 2u);
	}
}

::Rendering::Data::Framebuffer& Ecs::ReflectionProbeData::GetTargetFramebuffer() const
{
	EnsureResources();

	auto& framebuffer =
		IsDoubleBuffered() ?
		m_resources->framebuffers[BackIndex()] :
		m_resources->framebuffers[0];

	assert(framebuffer.IsValid() && "Framebuffer is invalid");
	return framebuffer;
}

::Rendering::Data::BufferObject& Ecs::ReflectionProbeData::GetUniformBuffer() const
{
	EnsureResources();

	assert(m_resources->uniformBuffer != nullptr && "Uniform buffer is not initialized");
	return *m_resources->uniformBuffer;
}

bool Ecs::ReflectionProbeData::IsDoubleBuffered() const noexcept
{
	return RequiresDoubleBuffering(m_captureSpeed);
}

void Ecs::ReflectionProbeData::EnsureResources() const
{
	if (m_resources)
	{
		return;
	}

	// First use: this is where the GPU objects are made. It only ever happens on the rendering
	// side (a render pass prepares the probe), so there is a driver to record the commands into.
	const_cast<ReflectionProbeData*>(this)->AllocateResources();
}

void Ecs::ReflectionProbeData::AllocateResources()
{
	if (!m_resources)
	{
		m_resources = std::make_unique<Resources>();
	}

	// Reset the ping pong state
	m_cubemapIndex = 0;

	// This forces a capture on the next frame,
	// as we always want to have at least one valid cubemap.
	m_isAnyCubemapComplete = false;

	m_captureFaceIndex = 0;

	// Allocate 1 or 2 cubemaps (depending on double buffering)
	const uint8_t cubemapCount = IsDoubleBuffered() ? 2 : 1;

	for (uint8_t i = 0; i < cubemapCount; ++i)
	{
		auto& cubemap = m_resources->cubemaps[i];
		cubemap = std::make_shared<::Rendering::Data::Texture>(
			::Rendering::Settings::ETextureType::TEXTURE_CUBE,
			"ReflectionProbeCubemap"
		);

		cubemap->Allocate(
			::Rendering::Settings::TextureDesc{
				.width = m_resolution,
				.height = m_resolution,
				.minFilter = ::Rendering::Settings::ETextureFilteringMode::LINEAR_MIPMAP_LINEAR,
				.magFilter = ::Rendering::Settings::ETextureFilteringMode::LINEAR,
				.horizontalWrap = ::Rendering::Settings::ETextureWrapMode::CLAMP_TO_EDGE,
				.verticalWrap = ::Rendering::Settings::ETextureWrapMode::CLAMP_TO_EDGE,
				.internalFormat = ::Rendering::Settings::EInternalFormat::RGBA32F,
				.useMipMaps = true
			}
		);

		auto& framebuffer = m_resources->framebuffers[i];

		for (uint32_t faceIndex = 0; faceIndex < 6; ++faceIndex)
		{
			framebuffer.Attach<::Rendering::Data::Texture>(
				cubemap,
				::Rendering::Settings::EFramebufferAttachment::COLOR,
				faceIndex, // Each color attachment is a face of the cubemap
				faceIndex // Each face of the cubemap is accessed by its layer index
			);
		}

		// Depth buffer
		const auto renderbuffer = std::make_shared<::Rendering::Data::Renderbuffer>(false);
		const auto internalFormat = ::Rendering::Settings::EInternalFormat::DEPTH_COMPONENT;
		renderbuffer->Allocate(m_resolution, m_resolution, internalFormat);
		framebuffer.Attach(renderbuffer, ::Rendering::Settings::EFramebufferAttachment::DEPTH);

		// Validation
		framebuffer.Validate();
	}
}
