#pragma once
#include <cstdint>

#include <Rendering/Backend/ResourceHandle.h>
#include <Rendering/Settings/EPrimitiveMode.h>

namespace Rendering::Backend
{
	struct HwBufferObject;
	struct HwVertexArray;

	/** One draw call, as a command.
	 *
	 * It carries the mesh's backend resources - the vertex array it draws from, its buffers and
	 * the index count - not the front-end IMesh: the mesh object can be destroyed before the
	 * render thread replays this command, and the handles stay valid until the destroy command
	 * recorded after the draw runs. No front-end pointer and no GL name travel through the
	 * command. */
	struct DrawMeshRequest
	{
		ResourceHandle<HwVertexArray> vertexArray;
		ResourceHandle<HwBufferObject> vertexBuffer;
		ResourceHandle<HwBufferObject> indexBuffer;
		uint32_t indexCount = 0;
		::Rendering::Settings::EPrimitiveMode primitiveMode = ::Rendering::Settings::EPrimitiveMode::TRIANGLES;
		uint32_t instances = 1;
	};
}
