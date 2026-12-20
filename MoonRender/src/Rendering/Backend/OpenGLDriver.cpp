#include <Rendering/Backend/OpenGLDriver.h>
#include <algorithm>
#include <string>
#include <vector>
#include <Rendering/HAL/OpenGL/GLProgramBindings.h>

#include <glad/glad.h>

// Tracy's GPU context lives on this thread (GLBackend::Init made it here), so this is
// the only place a GPU zone can be opened: the recording side only names them.
#include <tracy/TracyOpenGL.hpp>


#include <Rendering/Backend/CommandStream.h>

#include <cstdio>
#include <cstdlib>
#include <Rendering/Backend/BackendResources.h>
#include <Rendering/HAL/ShaderProgram.h>
#include <Rendering/HAL/Texture.h>
#include <Rendering/HAL/Framebuffer.h>
#include <Rendering/HAL/Renderbuffer.h>
#include <Rendering/HAL/VertexArray.h>
#include <Core/Rendering/FramebufferUtil.h>
#include <Rendering/HAL/OpenGL/GLTypes.h>
#include <Rendering/HAL/OpenGL/GLBuffer.h>
#include <Rendering/Data/DescriptorSet.h>
#include <Rendering/Settings/EBindingPoint.h>
#include <Rendering/Utils/Conversions.h>
#include <Rendering/Utils/FrameTrace.h>

#include <cstdint>

#include <tracy/Tracy.hpp>

namespace
{
	/** The buffer object a handle names, or null when there is none: the create command that makes
	 * it runs earlier in the same batch, and a released or stale handle resolves to nothing
	 * (Filament's handle_cast<GLBufferObject*>). */
	/** The backend object a texture handle names, on the side that owns the context. */
	::Rendering::HAL::Texture* ResolveTexture(
		::Rendering::Backend::ResourceHandle<::Rendering::Backend::HwTexture> p_handle)
	{
		return ::Rendering::Backend::GetHandleAllocator().HandleCast<::Rendering::HAL::Texture>(p_handle);
	}

	::Rendering::HAL::GLBuffer* ResolveBuffer(uint32_t p_handleId)
	{
		return ::Rendering::Backend::GetHandleAllocator().HandleCast<::Rendering::HAL::GLBuffer>(
			::Rendering::Backend::ResourceHandle<::Rendering::Backend::HwBufferObject>{ p_handleId });
	}
	/** The same for a command that carries the typed handle: the command keeps it (a four byte
	 * value), the executor resolves it here, where the object lives. */
	::Rendering::HAL::GLBuffer* ResolveBuffer(
		::Rendering::Backend::ResourceHandle<::Rendering::Backend::HwBufferObject> p_handle)
	{
		return ResolveBuffer(p_handle.GetId());
	}


	/** The same for the container objects: the render target and its renderbuffer. */
	::Rendering::HAL::Framebuffer* ResolveFramebuffer(
		::Rendering::Backend::ResourceHandle<::Rendering::Backend::HwFramebuffer> p_handle)
	{
		return ::Rendering::Backend::GetHandleAllocator().HandleCast<::Rendering::HAL::Framebuffer>(p_handle);
	}

	::Rendering::HAL::Renderbuffer* ResolveRenderbuffer(
		::Rendering::Backend::ResourceHandle<::Rendering::Backend::HwRenderbuffer> p_handle)
	{
		return ::Rendering::Backend::GetHandleAllocator().HandleCast<::Rendering::HAL::Renderbuffer>(p_handle);
	}
}
namespace Rendering::Backend
{
	/** The GPU zones open in the batch being executed, innermost last. Each entry owns the
	 * Tracy scope whose construction takes the begin timestamp and whose destruction takes the
	 * end one; the commands only carry the name the scope is created with. */
	struct OpenGLDriver::GpuZones
	{
		struct Entry
		{
			const void* sourceLocation = nullptr;
			std::unique_ptr<tracy::GpuCtxScope> scope;
		};

		std::vector<Entry> entries;
	};

	OpenGLDriver::OpenGLDriver(::Rendering::HAL::Backend& p_backend) noexcept
		: m_backend(p_backend)
	{
	}

	OpenGLDriver::~OpenGLDriver() = default;

	void OpenGLDriver::BeginGpuZone(const void* p_sourceLocation)
	{
	#if defined(TRACY_ENABLE)
		if (m_gpuZones == nullptr)
		{
			m_gpuZones = std::make_unique<GpuZones>();
		}
		GpuZones::Entry entry;
		entry.sourceLocation = p_sourceLocation;
		entry.scope = std::make_unique<tracy::GpuCtxScope>(
			static_cast<const tracy::SourceLocationData*>(p_sourceLocation), true);
		m_gpuZones->entries.push_back(std::move(entry));
	#else
		(void)p_sourceLocation;
	#endif
	}

	void OpenGLDriver::EndGpuZone(const void* p_sourceLocation)
	{
	#if defined(TRACY_ENABLE)
		if (m_gpuZones == nullptr || m_gpuZones->entries.empty())
		{
			return;
		}
		if (m_gpuZones->entries.back().sourceLocation != p_sourceLocation)
		{
			// Nested zones closed out of order: the tracer would attribute the span to the
			// wrong pass, so say so rather than hiding it.
			std::fprintf(stderr, "[gpu zone] close does not match the open zone\n");
			std::fflush(stderr);
		}
		m_gpuZones->entries.pop_back();
	#else
		(void)p_sourceLocation;
	#endif
	}

	void OpenGLDriver::CloseOpenGpuZones()
	{
	#if defined(TRACY_ENABLE)
		if (m_gpuZones == nullptr || m_gpuZones->entries.empty())
		{
			return;
		}
		std::fprintf(stderr, "[gpu zone] %zu zone(s) left open at the end of a batch\n",
			m_gpuZones->entries.size());
		std::fflush(stderr);
		m_gpuZones->entries.clear();
	#endif
	}

	void OpenGLDriver::Execute(void* p_begin, void* p_end)
	{
		if (p_begin == nullptr || p_begin == p_end)
		{
			return;
		}

		// MOON_CMD_TRACE: name the command that raised a GL error. The error queue is per context,
		// so one command's failure surfaces at whatever the next check is; this attributes it to the
		// command that caused it instead of to the draw that happened to look next.
		static const bool traceCommands = std::getenv("MOON_CMD_TRACE") != nullptr;

		const intptr_t end = reinterpret_cast<intptr_t>(p_end);
		CommandBase* command = static_cast<CommandBase*>(p_begin);
		while (command != nullptr && reinterpret_cast<intptr_t>(command) < end)
		{
			CommandBase* const current = command;
			command = current->Run(*this);
			if (traceCommands)
			{
				const GLenum error = glGetError();
				if (error != GL_NO_ERROR)
				{
					std::fprintf(stderr, "[cmd] %s -> 0x%04x\n", current->GetName(),
						static_cast<unsigned>(error));
					std::fflush(stderr);
				}
			}
		}

		// A batch is a frame: every zone it opened was closed by the command that followed
		// its pass. One that was not must not outlive the batch and nest under the next frame.
		CloseOpenGpuZones();
	}

	void OpenGLDriver::ResetAppliedState(const ::Rendering::Data::PipelineState& p_state)
	{
		m_appliedState = p_state;
	}

	// One body per entry of DriverAPI.inc. They are listed here by hand rather than generated:
	// a body is where the conversion to the backend's types happens, and that is worth reading.

	void OpenGLDriver::Viewport(int32_t p_x, int32_t p_y, int32_t p_width, int32_t p_height)
	{
		m_backend.SetViewport(
			static_cast<uint32_t>(p_x),
			static_cast<uint32_t>(p_y),
			static_cast<uint32_t>(p_width),
			static_cast<uint32_t>(p_height));
	}

	void OpenGLDriver::Scissor(int32_t p_x, int32_t p_y, int32_t p_width, int32_t p_height)
	{
		m_backend.SetScissor(
			static_cast<uint32_t>(p_x),
			static_cast<uint32_t>(p_y),
			static_cast<uint32_t>(p_width),
			static_cast<uint32_t>(p_height));
	}

	void OpenGLDriver::Capability(::Rendering::Settings::ERenderingCapability p_capability, bool p_enabled)
	{
		m_backend.SetCapability(p_capability, p_enabled);

		// The pipeline state is this side's cache of what GL is in, so a capability flipped outside
		// it has to be reflected here too: otherwise the next PipelineState that asks for the
		// opposite of the *cached* value would not issue the call (the overlay leaves SCISSOR_TEST
		// on, and the next frame's state says off - the diff used to miss exactly that).
		using namespace ::Rendering::Settings;
		switch (p_capability)
		{
		case ERenderingCapability::BLEND: m_appliedState.blending = p_enabled; break;
		case ERenderingCapability::CULL_FACE: m_appliedState.culling = p_enabled; break;
		case ERenderingCapability::DEPTH_TEST: m_appliedState.depthTest = p_enabled; break;
		case ERenderingCapability::DITHER: m_appliedState.dither = p_enabled; break;
		case ERenderingCapability::POLYGON_OFFSET_FILL: m_appliedState.polygonOffsetFill = p_enabled; break;
		case ERenderingCapability::SAMPLE_ALPHA_TO_COVERAGE: m_appliedState.sampleAlphaToCoverage = p_enabled; break;
		case ERenderingCapability::SCISSOR_TEST: m_appliedState.scissorTest = p_enabled; break;
		case ERenderingCapability::STENCIL_TEST: m_appliedState.stencilTest = p_enabled; break;
		case ERenderingCapability::MULTISAMPLE: m_appliedState.multisample = p_enabled; break;
		default: break;
		}
	}

	void OpenGLDriver::BlendingEquation(::Rendering::Settings::EBlendingEquation p_equation)
	{
		m_backend.SetBlendingEquation(p_equation);
	}

	void OpenGLDriver::BlendingFunction(
		::Rendering::Settings::EBlendingFactor p_source,
		::Rendering::Settings::EBlendingFactor p_destination)
	{
		m_backend.SetBlendingFunction(p_source, p_destination);
	}

	/** Binds the pass's render target; null means the default framebuffer. The name is asked for
	 * here, when the command runs, so a target resized after recording still binds right. */
		/** Binds the target the handle names, or the default framebuffer for a null handle. The name is
	 * asked for here, when the command runs, so a target made earlier in the batch binds right. */
	void OpenGLDriver::BindFramebufferObject(
		::Rendering::Backend::ResourceHandle<::Rendering::Backend::HwFramebuffer> p_framebuffer)
	{
		const uint32_t id = ::Rendering::Backend::Records::FramebufferName(p_framebuffer);
		m_backend.BindFramebuffer(id);

		// MOON_FRAME_TRACE: whether the bound target is complete. A pass that draws into a target
		// whose attachments were never built reports here, with the GL status, instead of a stream of
		// GL_INVALID_FRAMEBUFFER_OPERATION later. The pass name is the label the recording side
		// published, because this side only sees the bind.
		if (std::getenv("MOON_FRAME_TRACE") != nullptr && id != 0)
		{
			const GLenum status = glCheckNamedFramebufferStatus(id, GL_FRAMEBUFFER);
			std::fprintf(stderr, "[fbo] bind %u status=0x%04x pass=%s\n", id, status,
				::Rendering::Utils::FrameTrace::GetPass());
			std::fflush(stderr);
		}
	}

	void OpenGLDriver::UpdateTextureObject(
	::Rendering::Backend::ResourceHandle<::Rendering::Backend::HwTexture> p_texture,
	uint32_t p_x, uint32_t p_y, uint32_t p_width, uint32_t p_height,
	::Rendering::Backend::PixelBufferDescriptor p_pixels)
{
	::Rendering::HAL::Texture* const target = ResolveTexture(p_texture);
	if (target == nullptr || !p_pixels.IsValid())
	{
		return;
	}

	// A rectangle inside storage that already exists (Filament's update2DImage): the atlas
	// that grows as glyphs are baked, the view cube's labels after a language switch.
	target->UploadSubImage(p_pixels.Data(), p_pixels.Format(), p_pixels.Type(),
		p_x, p_y, p_width, p_height);
}


void OpenGLDriver::MakeCurrent()
	{
		// Filament's OpenGLDriver::makeCurrent: the platform makes the context current, then the
		// bindings that belonged to whatever context was current before are invalidated. Our
		// per-context state is re-applied by the frame's own commands.
		if (m_contextHost == nullptr)
		{
			return;
		}
		if (!m_contextHost->MakeCurrent())
		{
			static bool reported = false;
			if (!reported)
			{
				reported = true;
				std::fprintf(stderr, "[GL] makeCurrent failed on the executor's thread\n");
				std::fflush(stderr);
			}
		}
	}

	void OpenGLDriver::CreateProgramObject(
	::Rendering::Backend::ResourceHandle<::Rendering::Backend::HwProgram> p_program,
	std::shared_ptr<const std::vector<::Rendering::Backend::ShaderSourceSpec>> p_stages,
	std::shared_ptr<const ::Rendering::Data::DescriptorSetInfo> p_bindings)
{
	// Filament's createProgram: the stages' sources travel with the command and the build
	// happens here, where the context is. The program object lives in the handle's slot - the
	// construct below is what makes it - and its Build is what attaches, links, reflects and
	// throws the stages away. The binding map is declared right after the link, because that is
	// when the program exists to be told about its slots.
	if (!static_cast<bool>(p_program) || p_stages == nullptr)
	{
		return;
	}

	::Rendering::Backend::Records::CreateProgram(p_program);
	Rendering::HAL::ShaderProgram* const program =
		::Rendering::Backend::GetHandleAllocator().HandleCast<Rendering::HAL::ShaderProgram>(p_program);
	if (program == nullptr)
	{
		return;
	}

	program->Build(*p_stages);

	if (p_bindings != nullptr)
	{
		program->DeclareBindings(*p_bindings);
	}
}

void OpenGLDriver::BindProgramObject(
	::Rendering::Backend::ResourceHandle<::Rendering::Backend::HwProgram> p_program)
{
	// Filament's bindProgram. The object only exists after the create command ran - which is
	// why the recording side names the handle and this side resolves it. A null here means the
	// program is not built (yet): leave the bound one alone rather than unbinding everything.
	if (!static_cast<bool>(p_program))
	{
		glUseProgram(0);
		return;
	}

	::Rendering::HAL::ShaderProgram* const program =
		::Rendering::Backend::GetHandleAllocator().HandleCast<::Rendering::HAL::ShaderProgram>(p_program);
	if (program != nullptr)
	{
		program->Bind();
	}
}

void OpenGLDriver::DeclareProgramBindingsObject(
	::Rendering::Backend::ResourceHandle<::Rendering::Backend::HwProgram> p_program,
	std::shared_ptr<const ::Rendering::Data::DescriptorSetInfo> p_bindings)
{
	::Rendering::HAL::ShaderProgram* const program =
		::Rendering::Backend::GetHandleAllocator().HandleCast<::Rendering::HAL::ShaderProgram>(p_program);
	if (program == nullptr || p_bindings == nullptr)
	{
		return;
	}

	program->DeclareBindings(*p_bindings);
}

	void OpenGLDriver::ReadPixelsObject(
		::Rendering::Backend::ResourceHandle<::Rendering::Backend::HwFramebuffer> p_framebuffer,
		std::shared_ptr<std::vector<uint8_t>> p_data,
		uint32_t p_x, uint32_t p_y, uint32_t p_width, uint32_t p_height,
		::Rendering::Settings::EPixelDataFormat p_format,
		::Rendering::Settings::EPixelDataType p_type,
		std::function<void()> p_onDone)
	{
		// Filament's readPixels: the target is named by its handle and resolved here. The attachment
		// is whatever a recorded SetFramebufferReadBufferObject selected - picking selects one, reads
		// it, then selects the next.
		const uint32_t framebuffer = ::Rendering::Backend::Records::FramebufferName(p_framebuffer);
		if (framebuffer == 0 || p_data == nullptr || p_width == 0 || p_height == 0)
		{
			return;
		}

		if (p_data->size() < static_cast<size_t>(p_width) * p_height * 4)
		{
			p_data->resize(static_cast<size_t>(p_width) * p_height * 4);
		}

		glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer);
		glPixelStorei(GL_PACK_ALIGNMENT, 1);
		glReadPixels(static_cast<GLint>(p_x), static_cast<GLint>(p_y),
			static_cast<GLsizei>(p_width), static_cast<GLsizei>(p_height),
			::Rendering::HAL::EnumToValue<GLenum>(p_format),
			::Rendering::HAL::EnumToValue<GLenum>(p_type),
			p_data->data());
		glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);

		// The callback runs here, where the bytes are: a caller on the recording side never reads a
		// buffer the GPU is still filling.
		if (p_onDone)
		{
			p_onDone();
		}
	}

/** glNamedFramebufferReadBuffer on the target the handle names: the first half of a recorded
	 * readback pair (picking selects the id attachment, reads it, then the position one). */
		void OpenGLDriver::SetFramebufferReadBufferObject(
		::Rendering::Backend::ResourceHandle<::Rendering::Backend::HwFramebuffer> p_framebuffer,
		bool p_hasIndex,
		uint32_t p_index)
	{
		::Rendering::HAL::Framebuffer* const framebuffer = ResolveFramebuffer(p_framebuffer);
		if (framebuffer == nullptr)
		{
			return;
		}
		framebuffer->SetReadBuffer(p_hasIndex ? std::optional<uint32_t>(p_index) : std::nullopt);
	}

/** glReadPixels into a pixel-pack buffer: the GPU writes it, and DownloadBuffer fetches it once
	 * the buffer's fence says it is done. */
		void OpenGLDriver::ReadPixelsToBufferObject(
		::Rendering::Backend::ResourceHandle<::Rendering::Backend::HwFramebuffer> p_framebuffer,
		::Rendering::Backend::ResourceHandle<::Rendering::Backend::HwBufferObject> p_buffer,
		uint64_t p_offset,
		uint32_t p_x, uint32_t p_y, uint32_t p_width, uint32_t p_height,
		::Rendering::Settings::EPixelDataFormat p_format,
		::Rendering::Settings::EPixelDataType p_type)
	{
		::Rendering::HAL::Framebuffer* const framebuffer = ResolveFramebuffer(p_framebuffer);
		const uint32_t buffer = ::Rendering::Backend::Records::BufferName(p_buffer);
		if (framebuffer == nullptr || buffer == 0)
		{
			return;
		}

		framebuffer->ReadPixelsToBuffer(buffer, p_offset, p_x, p_y, p_width, p_height, p_format, p_type);
	}

/** The fetch half of the asynchronous readback: copies the buffer range into the request's CPU
	 * memory, but only once the fence says the GPU is done with it. Telling the recording side that
	 * it has to try again is the callback's false. */
		void OpenGLDriver::DownloadBufferObject(
		::Rendering::Backend::ResourceHandle<::Rendering::Backend::HwBufferObject> p_buffer,
		uint64_t p_offset,
		uint64_t p_size,
		std::shared_ptr<std::vector<uint8_t>> p_data,
		std::function<void(bool)> p_onDone)
	{
		// The fetch half of the asynchronous readback: the GPU wrote the bytes, and this copies them
		// into the caller's memory - but only once the fence says it may. Telling the recording side
		// to try again next frame is the callback's false; nothing here ever waits.
		::Rendering::HAL::GLBuffer* const buffer = ResolveBuffer(p_buffer);
		if (buffer == nullptr || p_data == nullptr || p_size == 0)
		{
			return;
		}

		if (!buffer->IsFenceSignaled())
		{
			if (p_onDone)
			{
				p_onDone(false);
			}
			return;
		}

		if (p_data->size() < p_size)
		{
			p_data->resize(static_cast<size_t>(p_size));
		}

		// glGetNamedBufferSubData with the fence already signalled: a copy, not a stall.
		glGetNamedBufferSubData(buffer->GetID(), static_cast<GLintptr>(p_offset),
			static_cast<GLsizeiptr>(p_size), p_data->data());

		if (p_onDone)
		{
			p_onDone(true);
		}
	}

	void OpenGLDriver::SetVertexArrayObjectLayout(
	::Rendering::Backend::ResourceHandle<::Rendering::Backend::HwVertexArray> p_array,
	::Rendering::Backend::ResourceHandle<::Rendering::Backend::HwBufferObject> p_vertexBuffer,
	::Rendering::Backend::ResourceHandle<::Rendering::Backend::HwBufferObject> p_indexBuffer,
	std::shared_ptr<const std::vector<::Rendering::Backend::VertexLayoutAttribute>> p_attributes)
{
	// The array and its buffers are resolved here: the create commands that made their GL names
	// ran earlier in this batch (Filament's setVertexArrayObject).
	::Rendering::HAL::VertexArray* const array =
		::Rendering::Backend::GetHandleAllocator().HandleCast<::Rendering::HAL::VertexArray>(p_array);
	::Rendering::HAL::GLBuffer* const vertexBuffer = ResolveBuffer(p_vertexBuffer);
	if (array == nullptr || vertexBuffer == nullptr || p_attributes == nullptr)
	{
		return;
	}
	::Rendering::HAL::GLBuffer* const indexBuffer = ResolveBuffer(p_indexBuffer);

	array->SetLayout(*p_attributes, vertexBuffer->GetID(),
		indexBuffer != nullptr ? indexBuffer->GetID() : 0u);
}

void OpenGLDriver::UpdateBufferObject(
	::Rendering::Backend::ResourceHandle<::Rendering::Backend::HwBufferObject> p_buffer,
	::Rendering::Backend::BufferDescriptor p_data,
	uint64_t p_offset)
{
	// The bytes belong to the descriptor the recording side handed over (Filament's
	// BufferDescriptor), so nothing here depends on the caller's memory still existing.
	::Rendering::HAL::GLBuffer* const buffer = ResolveBuffer(p_buffer);
	if (buffer == nullptr || !p_data.IsValid())
	{
		return;
	}
	buffer->Upload(p_data.Data(), ::Rendering::HAL::BufferMemoryRange{ p_offset, p_data.size });
}

void OpenGLDriver::BindDescriptor(const ::Rendering::Backend::BindDescriptorRequest& p_request)
	{
		using Kind = ::Rendering::Backend::BindDescriptorRequest::Kind;

		// A handle names the front end's object, whose GL name only exists once its create command
		// has run; a backend-only resource (render-target attachment, engine fallback) has no
		// handle and carries its name directly.
		const auto resolveBuffer = [&p_request]() -> uint32_t
		{
			if (p_request.handleId != 0)
			{
				return ::Rendering::Backend::Records::BufferName(
					::Rendering::Backend::ResourceHandle<::Rendering::Backend::HwBufferObject>{
						p_request.handleId });
			}
			return p_request.objectId;
		};
		const auto resolveTexture = [&p_request]() -> uint32_t
		{
			if (p_request.handleId != 0)
			{
				return ::Rendering::Backend::Records::TextureName(p_request.handleId);
			}
			return p_request.objectId;
		};

		switch (p_request.kind)
		{
		case Kind::UniformBuffer:
		{
			const uint32_t name = resolveBuffer();
			if (name != 0)
			{
				glBindBufferRange(GL_UNIFORM_BUFFER, p_request.slot, name,
					p_request.offset, p_request.size);
			}
			break;
		}
		case Kind::ShaderStorageBuffer:
		{
			const uint32_t name = resolveBuffer();
			if (name != 0)
			{
				glBindBufferRange(GL_SHADER_STORAGE_BUFFER, p_request.slot, name,
					p_request.offset, p_request.size);
			}
			break;
		}
		case Kind::Texture:
		{
			const uint32_t name = resolveTexture();
			if (name != 0)
			{
				glBindTextureUnit(p_request.slot, name);
			}
			break;
		}
		}
	}

		void OpenGLDriver::CopyFramebufferColorObject(
		::Rendering::Backend::ResourceHandle<::Rendering::Backend::HwFramebuffer> p_source,
		uint32_t p_sourceIndex,
		uint16_t p_sourceWidth, uint16_t p_sourceHeight,
		::Rendering::Backend::ResourceHandle<::Rendering::Backend::HwFramebuffer> p_target,
		uint32_t p_targetIndex,
		uint16_t p_targetWidth, uint16_t p_targetHeight)
	{
		// The names are resolved here, where the objects are; the sizes travel with the command,
		// because the recording side is the one that knows what its attachments are right now.
		const uint32_t source = ::Rendering::Backend::Records::FramebufferName(p_source);
		const uint32_t target = ::Rendering::Backend::Records::FramebufferName(p_target);
		if (source == 0 || target == 0)
		{
			return;
		}

		glNamedFramebufferReadBuffer(source, GL_COLOR_ATTACHMENT0 + p_sourceIndex);
		glNamedFramebufferDrawBuffer(target, GL_COLOR_ATTACHMENT0 + p_targetIndex);
		glBlitNamedFramebuffer(source, target, 0, 0, p_sourceWidth, p_sourceHeight,
			0, 0, p_targetWidth, p_targetHeight, GL_COLOR_BUFFER_BIT, GL_NEAREST);
	}

	void OpenGLDriver::CopyFramebufferDepthObject(
		::Rendering::Backend::ResourceHandle<::Rendering::Backend::HwFramebuffer> p_source,
		uint16_t p_sourceWidth, uint16_t p_sourceHeight,
		::Rendering::Backend::ResourceHandle<::Rendering::Backend::HwFramebuffer> p_target,
		uint16_t p_targetWidth, uint16_t p_targetHeight)
	{
		const uint32_t source = ::Rendering::Backend::Records::FramebufferName(p_source);
		const uint32_t target = ::Rendering::Backend::Records::FramebufferName(p_target);
		if (source == 0 || target == 0)
		{
			return;
		}

		glBlitNamedFramebuffer(source, target, 0, 0, p_sourceWidth, p_sourceHeight,
			0, 0, p_targetWidth, p_targetHeight, GL_DEPTH_BUFFER_BIT, GL_NEAREST);
	}

	void OpenGLDriver::BlitFramebufferObject(
		::Rendering::Backend::ResourceHandle<::Rendering::Backend::HwFramebuffer> p_source,
		uint16_t p_sourceWidth, uint16_t p_sourceHeight,
		uint16_t p_targetWidth, uint16_t p_targetHeight)
	{
		::Rendering::HAL::Framebuffer* const source = ResolveFramebuffer(p_source);
		if (source == nullptr)
		{
			return;
		}
		source->BlitTo(0, p_sourceWidth, p_sourceHeight, p_targetWidth, p_targetHeight);
	}

	void OpenGLDriver::ClearFramebufferAttachmentObject(
		::Rendering::Backend::ResourceHandle<::Rendering::Backend::HwFramebuffer> p_framebuffer,
		::Rendering::Settings::EFramebufferAttachment p_attachment,
		int32_t p_index)
	{
		::Rendering::HAL::Framebuffer* const framebuffer = ResolveFramebuffer(p_framebuffer);
		if (framebuffer == nullptr)
		{
			return;
		}
		framebuffer->Clear(p_attachment, p_index);
	}

void OpenGLDriver::AttachRenderbufferObject(
		::Rendering::Backend::ResourceHandle<::Rendering::Backend::HwFramebuffer> p_framebuffer,
		::Rendering::Backend::ResourceHandle<::Rendering::Backend::HwRenderbuffer> p_renderbuffer,
		::Rendering::Settings::EFramebufferAttachment p_attachment,
		uint32_t p_index)
	{
		::Rendering::HAL::Framebuffer* const framebuffer = ResolveFramebuffer(p_framebuffer);
		::Rendering::HAL::Renderbuffer* const renderbuffer = ResolveRenderbuffer(p_renderbuffer);
		if (framebuffer == nullptr || renderbuffer == nullptr)
		{
			return;
		}

		// The bind is kept because the immediate path has it (and some drivers want the
		// renderbuffer current before it is attached).
		renderbuffer->Bind();
		framebuffer->AttachRenderbuffer(p_attachment, p_index, renderbuffer->GetID());
	}

void OpenGLDriver::AllocateRenderbufferObject(
	::Rendering::Backend::ResourceHandle<::Rendering::Backend::HwRenderbuffer> p_renderbuffer,
	uint16_t p_width, uint16_t p_height,
	::Rendering::Settings::EInternalFormat p_format,
	bool p_multiSample)
{
	::Rendering::HAL::Renderbuffer* const renderbuffer =
		::Rendering::Backend::GetHandleAllocator()
			.HandleCast<::Rendering::HAL::Renderbuffer>(p_renderbuffer);
	if (renderbuffer != nullptr)
	{
		renderbuffer->Allocate(p_width, p_height, p_format, p_multiSample);
	}
}

	void OpenGLDriver::AttachTextureObject(
		::Rendering::Backend::ResourceHandle<::Rendering::Backend::HwFramebuffer> p_framebuffer,
		::Rendering::Backend::ResourceHandle<::Rendering::Backend::HwTexture> p_texture,
		::Rendering::Settings::EFramebufferAttachment p_attachment,
		uint32_t p_index, uint32_t p_level, bool p_hasLayer, uint32_t p_layer)
	{
		::Rendering::HAL::Framebuffer* const framebuffer = ResolveFramebuffer(p_framebuffer);	const uint32_t texture = ::Rendering::Backend::Records::TextureName(p_texture.GetId());
		if (framebuffer == nullptr || texture == 0)
		{
			return;
		}

		if (p_hasLayer)
		{
			framebuffer->AttachTextureLayer(p_attachment, p_index, texture, p_level, p_layer);
		}
		else
		{
			framebuffer->AttachTexture(p_attachment, p_index, texture, p_level);
		}
	}

	void OpenGLDriver::SetFramebufferDrawBuffersObject(
		::Rendering::Backend::ResourceHandle<::Rendering::Backend::HwFramebuffer> p_framebuffer,
		std::vector<uint32_t> p_indices)
	{
		::Rendering::HAL::Framebuffer* const framebuffer = ResolveFramebuffer(p_framebuffer);
		if (framebuffer == nullptr)
		{
			return;
		}
		framebuffer->SetDrawBuffers(p_indices);
	}

void OpenGLDriver::CreateFramebufferObject(
	::Rendering::Backend::ResourceHandle<::Rendering::Backend::HwFramebuffer> p_framebuffer,
	std::string p_debugName)
{
	(void)p_debugName;
	::Rendering::Backend::Records::CreateFramebuffer(p_framebuffer);
}

void OpenGLDriver::CreateRenderbufferObject(
	::Rendering::Backend::ResourceHandle<::Rendering::Backend::HwRenderbuffer> p_renderbuffer,
	std::string p_debugName)
{
	(void)p_debugName;
	::Rendering::Backend::Records::CreateRenderbuffer(p_renderbuffer);
}

void OpenGLDriver::CreateVertexArrayObject(
	::Rendering::Backend::ResourceHandle<::Rendering::Backend::HwVertexArray> p_array,
	std::string p_debugName)
{
	(void)p_debugName;
	// The slot was reserved by the driver that recorded the command: the GL array is made here.
	::Rendering::Backend::Records::CreateVertexArray(p_array);
}

void OpenGLDriver::CreateBufferObject(
	::Rendering::Backend::ResourceHandle<::Rendering::Backend::HwBufferObject> p_buffer,
	::Rendering::Settings::EBufferType p_type)
{
	// The slot was reserved by the driver that recorded the command; the object (and its GL
	// name) is made here, once - Filament's createBufferObjectR.
	::Rendering::Backend::Records::CreateBuffer(p_buffer, p_type);
}

void OpenGLDriver::AllocateBufferObject(
	::Rendering::Backend::ResourceHandle<::Rendering::Backend::HwBufferObject> p_buffer,
	uint64_t p_size,
	::Rendering::Settings::EAccessSpecifier p_usage)
{
	// The storage belongs to the object the create command made earlier in this batch: this
	// is where the size the executor allocates is recorded, so anything resolving the handle
	// afterwards can read it (Filament's allocateBufferObject).
	::Rendering::HAL::GLBuffer* const buffer = ResolveBuffer(p_buffer);
	if (buffer == nullptr)
	{
		return;
	}
	buffer->Allocate(p_size, p_usage);
}

/** Sets a buffer's binding point where the context lives. A shader storage buffer bound on
 * the recording side is simply not bound when the draws run on another thread: the light
 * list then reads as empty and every lit surface comes out darker (docs §8.67). */
void OpenGLDriver::BindBufferObject(
	::Rendering::Backend::ResourceHandle<::Rendering::Backend::HwBufferObject> p_buffer,
	::Rendering::Settings::EBufferType p_type,
	std::optional<uint32_t> p_index)
{
	if (!static_cast<bool>(p_buffer))
	{
		// No handle: the recording side asked for nothing to be bound to that target.
		glBindBuffer(::Rendering::HAL::EnumToValue<GLenum>(p_type), 0);
		return;
	}

	::Rendering::HAL::GLBuffer* const buffer = ResolveBuffer(p_buffer);
	if (buffer == nullptr)
	{
		return;
	}

	// The object knows its own target, which is why the create command had to carry the kind
	// of buffer: binding a uniform/SSBO buffer as GL_ARRAY_BUFFER is an error.
	if (p_index.has_value())
	{
		buffer->Bind(p_index.value());
	}
	else
	{
		buffer->Bind();
	}
}

void OpenGLDriver::UnbindBufferObject(::Rendering::Settings::EBufferType p_type)
{
	glBindBuffer(::Rendering::HAL::EnumToValue<GLenum>(p_type), 0);
}

/** glBindBufferRange: a block inside a shared buffer (the pool's slices, a descriptor that
 * carries an offset + size instead of a whole buffer). */
void OpenGLDriver::BindBufferObjectRange(
	::Rendering::Backend::ResourceHandle<::Rendering::Backend::HwBufferObject> p_buffer,
	uint32_t p_index,
	uint64_t p_offset,
	uint64_t p_size)
{
	::Rendering::HAL::GLBuffer* const buffer = ResolveBuffer(p_buffer);
	if (buffer == nullptr)
	{
		return;
	}
	buffer->BindRange(p_index, p_offset, p_size);
}

void OpenGLDriver::UnmapBufferObject(
	::Rendering::Backend::ResourceHandle<::Rendering::Backend::HwBufferObject> p_buffer)
{
	::Rendering::HAL::GLBuffer* const buffer = ResolveBuffer(p_buffer);
	if (buffer == nullptr)
	{
		return;
	}
	buffer->Unmap();
}

void OpenGLDriver::InsertBufferFence(
	::Rendering::Backend::ResourceHandle<::Rendering::Backend::HwBufferObject> p_buffer)
{
	::Rendering::HAL::GLBuffer* const buffer = ResolveBuffer(p_buffer);
	if (buffer == nullptr)
	{
		return;
	}
	buffer->InsertFence();
}

void OpenGLDriver::ClearBufferFence(
	::Rendering::Backend::ResourceHandle<::Rendering::Backend::HwBufferObject> p_buffer)
{
	::Rendering::HAL::GLBuffer* const buffer = ResolveBuffer(p_buffer);
	if (buffer == nullptr)
	{
		return;
	}
	buffer->ClearFence();
}

void OpenGLDriver::DestroyBufferObject(
	::Rendering::Backend::ResourceHandle<::Rendering::Backend::HwBufferObject> p_buffer)
{
	::Rendering::Backend::HandleAllocator& allocator =
		::Rendering::Backend::GetHandleAllocator();
	::Rendering::HAL::GLBuffer* const buffer =
		allocator.HandleCast<::Rendering::HAL::GLBuffer>(p_buffer);
	if (buffer == nullptr)
	{
		allocator.Deallocate(p_buffer);
		return;
	}

	const uint32_t name = buffer->GetID();
	void* const fence = buffer->GetFence();
	// The record holds no GL work of its own: freeing it here is enough, then the names go.
	allocator.Deallocate(p_buffer);
	if (fence != nullptr)
	{
		glDeleteSync(static_cast<GLsync>(fence));
	}
	if (name != 0u)
	{
		glDeleteBuffers(1, &name);
	}
}

void OpenGLDriver::DestroyVertexArrayObject(
	::Rendering::Backend::ResourceHandle<::Rendering::Backend::HwVertexArray> p_array)
{
	::Rendering::Backend::HandleAllocator& allocator =
		::Rendering::Backend::GetHandleAllocator();
	::Rendering::HAL::VertexArray* const array =
		allocator.HandleCast<::Rendering::HAL::VertexArray>(p_array);
	if (array == nullptr)
	{
		allocator.Deallocate(p_array);
		return;
	}

	const uint32_t name = array->GetID();
	allocator.Deallocate(p_array);
	if (name != 0u)
	{
		glDeleteVertexArrays(1, &name);
	}
}

void OpenGLDriver::DestroyTextureObject(
	::Rendering::Backend::ResourceHandle<::Rendering::Backend::HwTexture> p_texture)
{
	::Rendering::Backend::HandleAllocator& allocator =
		::Rendering::Backend::GetHandleAllocator();
	::Rendering::HAL::Texture* const texture =
		allocator.HandleCast<::Rendering::HAL::Texture>(p_texture);
	if (texture == nullptr)
	{
		allocator.Deallocate(p_texture);
		return;
	}
	const uint32_t name = texture->GetID();
	const bool isTexBuffer = texture->desc.isTextureBuffer;
	const uint32_t texBufferId = texture->desc.texBufferId;
	allocator.Deallocate(p_texture);
	if (isTexBuffer && texBufferId != 0u)
	{
		glDeleteBuffers(1, &texBufferId);
	}
	if (name != 0u)
	{
		glDeleteTextures(1, &name);
	}
}

void OpenGLDriver::DestroyFramebufferObject(
	::Rendering::Backend::ResourceHandle<::Rendering::Backend::HwFramebuffer> p_framebuffer)
{
	::Rendering::Backend::HandleAllocator& allocator =
		::Rendering::Backend::GetHandleAllocator();
	::Rendering::HAL::Framebuffer* const framebuffer =
		allocator.HandleCast<::Rendering::HAL::Framebuffer>(p_framebuffer);
	if (framebuffer == nullptr)
	{
		allocator.Deallocate(p_framebuffer);
		return;
	}

	const uint32_t name = framebuffer->GetID();
	allocator.Deallocate(p_framebuffer);
	if (name != 0u)
	{
		glDeleteFramebuffers(1, &name);
	}
}

void OpenGLDriver::DestroyRenderbufferObject(
	::Rendering::Backend::ResourceHandle<::Rendering::Backend::HwRenderbuffer> p_renderbuffer)
{
	::Rendering::Backend::HandleAllocator& allocator =
		::Rendering::Backend::GetHandleAllocator();
	::Rendering::HAL::Renderbuffer* const renderbuffer =
		allocator.HandleCast<::Rendering::HAL::Renderbuffer>(p_renderbuffer);
	if (renderbuffer == nullptr)
	{
		allocator.Deallocate(p_renderbuffer);
		return;
	}

	const uint32_t name = renderbuffer->GetID();
	allocator.Deallocate(p_renderbuffer);
	if (name != 0u)
	{
		glDeleteRenderbuffers(1, &name);
	}
}

void OpenGLDriver::DestroyProgramObject(
	::Rendering::Backend::ResourceHandle<::Rendering::Backend::HwProgram> p_program)
{
	::Rendering::Backend::HandleAllocator& allocator =
		::Rendering::Backend::GetHandleAllocator();
	::Rendering::HAL::ShaderProgram* const program =
		allocator.HandleCast<::Rendering::HAL::ShaderProgram>(p_program);
	if (program == nullptr)
	{
		allocator.Deallocate(p_program);
		return;
	}

	const uint32_t name = program->GetID();
	allocator.Deallocate(p_program);
	if (name != 0u)
	{
		glDeleteProgram(name);
	}
}


	void OpenGLDriver::CreateTextureObject(
	::Rendering::Backend::ResourceHandle<::Rendering::Backend::HwTexture> p_texture,
	::Rendering::Settings::ETextureType p_type,
	std::string p_debugName)
{
	// The slot was reserved by the driver that recorded the command; the object (and its GL
	// name) is made here, once - Filament's createTextureR.
	::Rendering::Backend::Records::CreateTexture(p_texture, p_type, p_debugName);
}

void OpenGLDriver::AllocateTextureObject(
	::Rendering::Backend::ResourceHandle<::Rendering::Backend::HwTexture> p_texture,
	::Rendering::Settings::TextureDesc p_desc,
	::Rendering::Backend::PixelBufferDescriptor p_pixels)
{
	::Rendering::HAL::Texture* const target = ResolveTexture(p_texture);
	if (target == nullptr)
	{
		return;
	}

	// The bytes that travel with the command are the ones to allocate from: the descriptor's
	// own pointer names memory the recording side may have rewritten by now (a local vector of
	// block colours, a texture buffer rebuilt on every submit).
	if (p_desc.mutableDesc.has_value() && p_pixels.IsValid())
	{
		p_desc.mutableDesc.value().data = p_pixels.Data();
	}

	// A texture's storage is immutable (glTextureStorage2D): allocating again is
	// GL_INVALID_OPERATION "Texture is immutable". Only a mutable texture - a texture buffer is
	// one, its data buffer is rebuilt on every submit - may be re-specified in place.
	if (!target->IsValid() || p_desc.mutableDesc.has_value())
	{
		target->Allocate(p_desc);
	}
}

void OpenGLDriver::UploadTextureObject(
	::Rendering::Backend::ResourceHandle<::Rendering::Backend::HwTexture> p_texture,
	::Rendering::Settings::TextureDesc p_desc,
	::Rendering::Backend::PixelBufferDescriptor p_pixels,
	bool p_generateMipmaps)
{
	::Rendering::HAL::Texture* const target = ResolveTexture(p_texture);
	if (target == nullptr || !p_pixels.IsValid())
	{
		return;
	}

	// Storage once: a re-upload - the font atlas grows as glyphs are baked - only needs the
	// sub-image, which is what Upload does. IsValid() is the allocated flag.
	if (!target->IsValid())
	{
		target->Allocate(p_desc);
	}
	target->Upload(p_pixels.Data(), p_pixels.Format(), p_pixels.Type());
	if (p_generateMipmaps)
	{
		target->GenerateMipmaps();
	}
}

/** Reads a texture back and prints the first bytes: the diagnostic for "is the object holding
 * what the recording side uploaded" (a texture buffer's contents cannot be seen from a draw). */
void OpenGLDriver::PrintTextureBytes(uint32_t p_textureHandleId, uint32_t p_byteCount, const char* p_label)
{
	const auto handle = ::Rendering::Backend::ResourceHandle<::Rendering::Backend::HwTexture>{ p_textureHandleId };
	const auto* target = ResolveTexture(handle);
	if (target == nullptr || target->GetID() == 0 || p_byteCount == 0)
	{
		std::fprintf(stderr, "[texbytes] %s missing\n", p_label != nullptr ? p_label : "?");
		std::fflush(stderr);
		return;
	}

	std::vector<uint8_t> bytes(p_byteCount, 0);
	glGetTextureImage(target->GetID(), 0, GL_RGBA, GL_FLOAT, static_cast<GLsizei>(bytes.size()), bytes.data());
	std::fprintf(stderr, "[texbytes] %s id=%u bytes=", p_label != nullptr ? p_label : "?", target->GetID());
	for (uint32_t i = 0; i < p_byteCount && i < 16; ++i) { std::fprintf(stderr, "%02x", bytes[i]); }
	std::fprintf(stderr, "\n");
	std::fflush(stderr);
}

void OpenGLDriver::GenerateTextureMipmapsObject(
	::Rendering::Backend::ResourceHandle<::Rendering::Backend::HwTexture> p_texture)
{
	::Rendering::HAL::Texture* const target = ResolveTexture(p_texture);
	if (target != nullptr)
	{
		target->GenerateMipmaps();
	}
}

void OpenGLDriver::SetTextureBorderColorObject(
	::Rendering::Backend::ResourceHandle<::Rendering::Backend::HwTexture> p_texture,
	::Maths::FVector4 p_color)
{
	::Rendering::HAL::Texture* const target = ResolveTexture(p_texture);
	if (target != nullptr)
	{
		target->SetBorderColor(p_color);
	}
}

void OpenGLDriver::DrawVertexArray(const ::Rendering::Backend::DrawVertexArrayRequest& p_request)
	{
		const uint32_t array = ::Rendering::Backend::Records::VertexArrayName(
			::Rendering::Backend::ResourceHandle<::Rendering::Backend::HwVertexArray>{
				p_request.vertexArrayHandleId });
		if (array == 0 || p_request.vertexCount == 0)
		{
			return;
		}

		m_backend.BindVertexArray(array);
		if (p_request.viewportWidth > 0 && p_request.viewportHeight > 0)
		{
			m_backend.SetViewport(
				static_cast<uint32_t>(std::max(0, p_request.viewportX)),
				static_cast<uint32_t>(std::max(0, p_request.viewportY)),
				static_cast<uint32_t>(p_request.viewportWidth),
				static_cast<uint32_t>(p_request.viewportHeight));
		}
		if (std::getenv("MOON_FRAME_TRACE") != nullptr)
		{
			GLint target = 0;
			GLint program = 0;
			GLint viewport[4] = { 0, 0, 0, 0 };
			glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &target);
			glGetIntegerv(GL_CURRENT_PROGRAM, &program);
			glGetIntegerv(GL_VIEWPORT, viewport);
			std::fprintf(stderr,
				"[ova] pass=%s array=%u count=%u prim=0x%04x target=%d program=%u vp=%d,%d,%dx%d\n",
				::Rendering::Utils::FrameTrace::GetPass(), array, p_request.vertexCount,
				p_request.primitiveMode, static_cast<int>(target), program,
				viewport[0], viewport[1], viewport[2], viewport[3]);
			std::fflush(stderr);
		}
		glDrawArrays(static_cast<GLenum>(p_request.primitiveMode), 0,
			static_cast<GLsizei>(p_request.vertexCount));
	}

	/** One entry of the 2D overlay's list: bind its array, scissor, bind its texture, draw the range. */
	void OpenGLDriver::DrawIndexedVertexArray(const ::Rendering::Backend::DrawIndexedVertexArrayRequest& p_request)
	{
		using namespace ::Rendering::Backend;

		const uint32_t array = Records::VertexArrayName(
			ResourceHandle<HwVertexArray>{ p_request.vertexArrayHandleId });
		if (array == 0 || p_request.indexCount == 0)
		{
			return;
		}

		if (p_request.scissor)
		{
			// The list clips in pixels from the top-left; glScissor counts from the bottom-left,
			// which is the flip the recording side already did before handing the rectangle over.
			glEnable(GL_SCISSOR_TEST);
			glScissor(p_request.scissorX, p_request.scissorY,
				p_request.scissorWidth, p_request.scissorHeight);
		}

		uint32_t texture = p_request.textureName;
		if (p_request.textureHandleId != 0)
		{
			// A front-end texture: its GL name only exists on this side, and only after the create
			// command that ran earlier in the batch.
			const auto handle = ResourceHandle<::Rendering::Backend::HwTexture>{ p_request.textureHandleId };
			if (const auto* resolved = GetHandleAllocator().HandleCast<::Rendering::HAL::Texture>(handle))
			{
				texture = resolved->GetID();
			}
		}

		m_backend.BindVertexArray(array);
		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_2D, texture);
		// Absolute vertex indices across the whole buffer: the list writes them that way, so the
		// command only selects a range of them (no base vertex).
		glDrawElements(static_cast<GLenum>(p_request.primitiveMode),
			static_cast<GLsizei>(p_request.indexCount), GL_UNSIGNED_INT,
			reinterpret_cast<void*>(static_cast<uintptr_t>(p_request.indexOffset) * sizeof(uint32_t)));
	}

	void OpenGLDriver::SetProgramMatrix4(const ::Rendering::Backend::ProgramMatrix4Request& p_request)
	{
		if (p_request.programName == 0)
		{
			return;
		}

		// glUniform* applies to the program in use.
		glUseProgram(p_request.programName);
		const GLint location = glGetUniformLocation(p_request.programName, p_request.name.c_str());
		if (location >= 0)
		{
			glUniformMatrix4fv(location, 1, GL_FALSE, p_request.value.data());
		}
	}

	void OpenGLDriver::UploadOverlayVertices(::Rendering::Backend::UploadOverlayVerticesRequest p_request)
	{
		using namespace ::Rendering::Backend;

		const uint32_t array = Records::VertexArrayName(
			ResourceHandle<HwVertexArray>{ p_request.vertexArrayHandleId });
		const uint32_t buffer = Records::BufferName(
			ResourceHandle<HwBufferObject>{ p_request.vertexBufferHandleId });
		if (array == 0 || buffer == 0 || p_request.stride == 0 || p_request.vertices.empty())
		{
			return;
		}

		// The overlay's VertexFormat (editor side): position+size at 0, colour at 16, normal at 20,
		// uv at 32. The stride comes with the request because that struct is padded, and the
		// pointers are re-described on every upload because the stride changes between draws.
		constexpr GLuint kPositionLocation = 0;
		constexpr GLuint kColorLocation = 1;
		constexpr GLuint kNormalLocation = 2;
		constexpr GLuint kUvLocation = 3;
		constexpr GLuint kExtraLocation0 = 4;
		constexpr GLuint kExtraLocation1 = 5;

		m_backend.BindVertexArray(array);
		glBindBuffer(GL_ARRAY_BUFFER, buffer);
		const auto stride = static_cast<GLsizei>(p_request.stride);
		glVertexAttribPointer(kPositionLocation, 4, GL_FLOAT, GL_FALSE, stride, (GLvoid*)0);
		glVertexAttribPointer(kColorLocation, 4, GL_UNSIGNED_BYTE, GL_TRUE, stride, (GLvoid*)16);
		glVertexAttribPointer(kNormalLocation, 3, GL_FLOAT, GL_FALSE, stride, (GLvoid*)20);
		glVertexAttribPointer(kUvLocation, 2, GL_FLOAT, GL_FALSE, stride, (GLvoid*)32);
		glEnableVertexAttribArray(kPositionLocation);
		glEnableVertexAttribArray(kColorLocation);
		glEnableVertexAttribArray(kNormalLocation);
		glEnableVertexAttribArray(kUvLocation);

		// A custom effect's per-vertex data sits at the end of each vertex; attributes the shader
		// does not declare cost nothing, but one it declares and we leave enabled would read a
		// stale stride, so both are turned off when a run does not carry them.
		if (p_request.extraFloats > 0)
		{
			const size_t extraOffset = p_request.stride - p_request.extraFloats * sizeof(float);
			glVertexAttribPointer(kExtraLocation0,
				static_cast<GLint>(std::min(p_request.extraFloats, 4u)), GL_FLOAT, GL_FALSE,
				stride, (GLvoid*)extraOffset);
			glEnableVertexAttribArray(kExtraLocation0);
			if (p_request.extraFloats > 4)
			{
				glVertexAttribPointer(kExtraLocation1,
					static_cast<GLint>(p_request.extraFloats - 4u), GL_FLOAT, GL_FALSE,
					stride, (GLvoid*)(extraOffset + 4 * sizeof(float)));
				glEnableVertexAttribArray(kExtraLocation1);
			}
			else
			{
				glDisableVertexAttribArray(kExtraLocation1);
			}
		}
		else
		{
			glDisableVertexAttribArray(kExtraLocation0);
			glDisableVertexAttribArray(kExtraLocation1);
		}

		glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(p_request.vertices.size()),
			p_request.vertices.data(), GL_STREAM_DRAW);
	}
	void OpenGLDriver::DrawMesh(const ::Rendering::Backend::DrawMeshRequest& p_request)
	{
		if (p_request.instances == 0 || p_request.indexCount == 0)
		{
			return;
		}

		// The draw command names the backend array, not the front-end mesh: the mesh may already
		// be gone, and the destroy command recorded after this one has not run yet.
		const uint32_t vertexArray = ::Rendering::Backend::Records::VertexArrayName(
			p_request.vertexArray);
		if (vertexArray == 0)
		{
			return;
		}
		m_backend.BindVertexArray(vertexArray);

		// MOON_FRAME_TRACE: a draw that produces nothing says nothing. For the geometry sized
		// draws print the state that decides it - the target actually bound, the program, depth
		// test, and the GL error the call itself raised.
		const bool traceDrawState = std::getenv("MOON_DRAW_TRACE") != nullptr
			&& p_request.indexCount > 1000;
		if (traceDrawState)
		{
			GLint target = 0;
			GLint program = 0;
			GLint depthFunc = 0;
			GLboolean depthMask = GL_FALSE;
			GLboolean colorMask[4] = { GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE };
			GLint polygonMode[2] = { 0, 0 };
			GLint viewport[4] = { 0, 0, 0, 0 };
			glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &target);
			glGetIntegerv(GL_CURRENT_PROGRAM, &program);
			glGetIntegerv(GL_DEPTH_FUNC, &depthFunc);
			glGetBooleanv(GL_DEPTH_WRITEMASK, &depthMask);
			glGetBooleanv(GL_COLOR_WRITEMASK, colorMask);
			glGetIntegerv(GL_POLYGON_MODE, polygonMode);
			glGetIntegerv(GL_VIEWPORT, viewport);
			GLint blendSrc = 0, blendDst = 0, blendSrcA = 0, blendDstA = 0;
			glGetIntegerv(GL_BLEND_SRC_RGB, &blendSrc);
			glGetIntegerv(GL_BLEND_DST_RGB, &blendDst);
			glGetIntegerv(GL_BLEND_SRC_ALPHA, &blendSrcA);
			glGetIntegerv(GL_BLEND_DST_ALPHA, &blendDstA);
			std::fprintf(stderr,
				"[dm] S pass=%s target=%d prog=%u depth=%d/0x%04x mask=%d cm=%d%d%d%d cull=%d poly=%04x "
				"vp=%d,%d,%dx%d blend=%d/0x%04x/0x%04x/0x%04x/0x%04x err=0x%04x\n",
				::Rendering::Utils::FrameTrace::GetPass(), static_cast<int>(target), program,
				glIsEnabled(GL_DEPTH_TEST), depthFunc, depthMask ? 1 : 0,
				colorMask[0] ? 1 : 0, colorMask[1] ? 1 : 0, colorMask[2] ? 1 : 0,
				colorMask[3] ? 1 : 0, glIsEnabled(GL_CULL_FACE), polygonMode[0],
				viewport[0], viewport[1], viewport[2], viewport[3],
				glIsEnabled(GL_BLEND), static_cast<unsigned>(blendSrc), static_cast<unsigned>(blendDst),
				static_cast<unsigned>(blendSrcA), static_cast<unsigned>(blendDstA), glGetError());
			std::fflush(stderr);

			// The two UBOs the vertex path depends on: a block with no buffer behind it, or a
			// zero matrix, collapses the geometry to a point - which draws nothing and says nothing.
			// The material's own block is dumped too: it is what the shading reads first (albedo,
			// roughness/metallic, emissive), and a stale or unbound one looks like "wrong lighting".
			for (const char* blockName : { "EngineUBO", "ObjectUBO", "MaterialParams" })
			{
				const GLuint block = glGetUniformBlockIndex(program, blockName);
				if (block == GL_INVALID_INDEX)
				{
					std::fprintf(stderr, "[dm] U %s missing\n", blockName);
					continue;
				}
				GLint binding = -1;
				GLint uboName = 0;
				GLint uboStart = 0;
				float row[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
				// EngineUBO carries the camera first and the lights after it: six rows is enough to
				// tell "same camera, different light" apart from "same everything" (a light that
				// differs there darkens every lit surface by a constant factor - §8.60).
				float rows[64] = { 0.0f };
				const bool wide = std::strcmp(blockName, "EngineUBO") == 0 || std::strcmp(blockName, "MaterialParams") == 0;
				glGetActiveUniformBlockiv(program, block, GL_UNIFORM_BLOCK_BINDING, &binding);
				glGetIntegeri_v(GL_UNIFORM_BUFFER_BINDING, binding, &uboName);
				glGetIntegeri_v(GL_UNIFORM_BUFFER_START, binding, &uboStart);
				if (uboName != 0)
				{
					glGetNamedBufferSubData(uboName, uboStart, sizeof(row), row);
					if (wide)
					{
						glGetNamedBufferSubData(uboName, uboStart, sizeof(rows), rows);
					}
				}
				std::fprintf(stderr, "[dm] U %s blk=%d bind=%d ubo=%d start=%d row0=%.3f,%.3f,%.3f,%.3f\n",
					blockName, static_cast<int>(block), binding, uboName, uboStart,
					row[0], row[1], row[2], row[3]);
				if (wide && uboName != 0)
				{
					// The light rows sit after the camera matrices; a per-block hash says "same
					// contents" without printing a thousand floats, and the first 32 floats still show
					// where a difference starts.
					std::vector<uint8_t> blockBytes(2048, 0);
					glGetNamedBufferSubData(uboName, uboStart,
						static_cast<GLsizeiptr>(blockBytes.size()), blockBytes.data());
					uint64_t hash = 1469598103934665603ull;
					for (const uint8_t byte : blockBytes) { hash = (hash ^ byte) * 1099511628211ull; }
					std::fprintf(stderr, "[dm] U %s hash=%016llx f8=%.3f,%.3f,%.3f,%.3f\n", blockName,
						static_cast<unsigned long long>(hash),
						reinterpret_cast<const float*>(blockBytes.data())[4],
						reinterpret_cast<const float*>(blockBytes.data())[5],
						reinterpret_cast<const float*>(blockBytes.data())[6],
						reinterpret_cast<const float*>(blockBytes.data())[7]);
				}
				if (wide)
				{
					for (int r = 1; r < 8; ++r)
					{
						std::fprintf(stderr, "[dm] U %s row%d=%.3f,%.3f,%.3f,%.3f\n", blockName, r,
							rows[r * 4 + 0], rows[r * 4 + 1], rows[r * 4 + 2], rows[r * 4 + 3]);
					}
				}
			}

			// Every sampler the program declares, with the texture actually bound to its unit.
			GLint uniformCount = 0;
			glGetProgramiv(program, GL_ACTIVE_UNIFORMS, &uniformCount);
			GLchar uniformName[128];
			for (GLint i = 0; i < uniformCount; ++i)
			{
				GLint size = 0;
				GLenum type = 0;
				GLsizei length = 0;
				glGetActiveUniform(program, static_cast<GLuint>(i), sizeof(uniformName), &length,
					&size, &type, uniformName);
				if (type != GL_SAMPLER_2D && type != GL_SAMPLER_2D_ARRAY && type != GL_SAMPLER_CUBE
					&& type != GL_SAMPLER_BUFFER)
				{
					continue;
				}
				const GLint location = glGetUniformLocation(program, uniformName);
				GLint unit = -1;
				GLint texture = 0;
				if (location >= 0)
				{
					glGetUniformiv(program, location, &unit);
					if (unit >= 0)
					{
						// Ask for the binding the sampler's own target keeps: a cube map or a buffer
						// texture is not in GL_TEXTURE_BINDING_2D, so reading that one reported 0 for
						// both and hid the difference it was added to show (docs §8.60).
						switch (type)
						{
						case GL_SAMPLER_CUBE:
							glGetIntegeri_v(GL_TEXTURE_BINDING_CUBE_MAP, unit, &texture);
							break;
						case GL_SAMPLER_BUFFER:
							glGetIntegeri_v(GL_TEXTURE_BINDING_BUFFER, unit, &texture);
							break;
						case GL_SAMPLER_2D_ARRAY:
							glGetIntegeri_v(GL_TEXTURE_BINDING_2D_ARRAY, unit, &texture);
							break;
						default:
							glGetIntegeri_v(GL_TEXTURE_BINDING_2D, unit, &texture);
							break;
						}
					}
				}
				std::fprintf(stderr, "[dm] T %s unit=%d tex=%d\n", uniformName, unit, texture);			}
			std::fflush(stderr);

			// The vertex array itself: an attribute whose buffer or offset is wrong draws
			// collapsed geometry, which looks exactly like "nothing was drawn".
			GLint arrayBinding = 0;
			glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &arrayBinding);
			for (GLuint index = 0; index < 5; ++index)
			{
				GLint enabled = 0, size = 0, type = 0, stride = 0, buffer = 0;
				void* pointer = nullptr;
				glGetVertexAttribiv(index, GL_VERTEX_ATTRIB_ARRAY_ENABLED, &enabled);
				if (enabled == 0)
				{
					break;
				}
				glGetVertexAttribiv(index, GL_VERTEX_ATTRIB_ARRAY_SIZE, &size);
				glGetVertexAttribiv(index, GL_VERTEX_ATTRIB_ARRAY_TYPE, &type);
				glGetVertexAttribiv(index, GL_VERTEX_ATTRIB_ARRAY_STRIDE, &stride);
				glGetVertexAttribiv(index, GL_VERTEX_ATTRIB_ARRAY_BUFFER_BINDING, &buffer);
				glGetVertexAttribPointerv(index, GL_VERTEX_ATTRIB_ARRAY_POINTER, &pointer);
				std::fprintf(stderr, "[dm] A%u array=%d size=%d type=0x%04x stride=%d off=%lld buf=%d\n",
					index, static_cast<int>(arrayBinding), size, static_cast<unsigned>(type), stride,
					static_cast<long long>(reinterpret_cast<intptr_t>(pointer)), buffer);
			}
			GLint elementBuffer = 0;
			glGetIntegerv(GL_ELEMENT_ARRAY_BUFFER_BINDING, &elementBuffer);
			std::fprintf(stderr, "[dm] E elementBuffer=%d\n", elementBuffer);
			std::fflush(stderr);
		}

		// The draw call itself. The array and the program are already bound and the state already
		// applied (the material's bind commands and the PipelineState command ran before this one),
		// so nothing is left here but instancing the indices.
		glDrawElementsInstanced(static_cast<GLenum>(p_request.primitiveMode),
			static_cast<GLsizei>(p_request.indexCount), GL_UNSIGNED_INT, nullptr,
			static_cast<GLsizei>(p_request.instances));
	}

	void OpenGLDriver::PipelineState(::Rendering::Data::PipelineState p_state)
	{
		// Applied in full, every time. The original diffed against m_appliedState; without that cache
		// the state cannot drift out of sync with what GL is really in - which is the failure this
		// had when it was reconstructed (the two modes then rendered the same thing again). The
		// diffing is a throughput optimisation to add back, not a correctness feature.
		using namespace ::Rendering::Settings;

		m_backend.SetCapability(ERenderingCapability::BLEND, p_state.blending);
		if (p_state.blending)
		{
			m_backend.SetBlendingEquation(p_state.blendingEquation);
			m_backend.SetBlendingFunction(p_state.blendingSrcFactor, p_state.blendingDestFactor);
		}

		m_backend.SetCapability(ERenderingCapability::CULL_FACE, p_state.culling);
		if (p_state.culling)
		{
			m_backend.SetCullFace(p_state.cullFace);
		}

		m_backend.SetCapability(ERenderingCapability::DEPTH_TEST, p_state.depthTest);
		if (p_state.depthTest)
		{
			m_backend.SetDepthAlgorithm(p_state.depthFunc);
		}
		m_backend.SetDepthWriting(p_state.depthWriting);
		m_backend.SetColorWriting(p_state.colorWriting.r, p_state.colorWriting.g,
			p_state.colorWriting.b, p_state.colorWriting.a);

		m_backend.SetRasterizationMode(p_state.rasterizationMode);
		m_backend.SetRasterizationLinesWidth(p_state.lineWidth);


		if (p_state.polygonOffsetFill)
		{
			// The offset itself, not only the capability: the depth is reversed (GL_GREATER), so
			// "further away" is a smaller value and the push is negative.
			m_backend.PolygonOffset(-1.0f, -1.0f);
		}
		m_backend.SetCapability(ERenderingCapability::POLYGON_OFFSET_FILL, p_state.polygonOffsetFill);
		m_backend.SetCapability(ERenderingCapability::POLYGON_OFFSET_LINE, p_state.polygonOffsetLine);
		m_backend.SetCapability(ERenderingCapability::SAMPLE_ALPHA_TO_COVERAGE,
			p_state.sampleAlphaToCoverage);
		m_backend.SetCapability(ERenderingCapability::MULTISAMPLE, p_state.multisample);
		m_backend.SetCapability(ERenderingCapability::DITHER, p_state.dither);
		m_backend.SetCapability(ERenderingCapability::SCISSOR_TEST, p_state.scissorTest);

		m_backend.SetCapability(ERenderingCapability::STENCIL_TEST, p_state.stencilTest);
		if (p_state.stencilTest)
		{
			m_backend.SetStencilAlgorithm(p_state.stencilFuncOp,
				static_cast<int32_t>(p_state.stencilFuncRef),
				static_cast<uint32_t>(p_state.stencilFuncMask));
			m_backend.SetStencilMask(p_state.stencilWriteMask);
			m_backend.SetStencilOperations(p_state.stencilOpFail, p_state.depthOpFail, p_state.bothOpFail);
		}

		m_appliedState = p_state;
	}
	void OpenGLDriver::SetClearColor(float p_red, float p_green, float p_blue, float p_alpha)
	{
		m_backend.SetClearColor(p_red, p_green, p_blue, p_alpha);
	}

	void OpenGLDriver::Clear(bool p_colorBuffer, bool p_depthBuffer, bool p_stencilBuffer)
	{
		m_backend.Clear(p_colorBuffer, p_depthBuffer, p_stencilBuffer);
	}
}
