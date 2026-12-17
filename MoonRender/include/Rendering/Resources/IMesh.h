#pragma once
#include <Rendering/Backend/ResourceHandle.h>
#include <Rendering/Geometry/BoundingSphere.h>
#include <Rendering/Geometry/bbox.h>

namespace Rendering::Backend
{
	struct HwBufferObject;
	struct HwVertexArray;
}

namespace Rendering::Resources
{
	/**
	* Interface for any mesh
	*/
	class IMesh
	{
	public:
		virtual void Bind(int index=0) const = 0;
		virtual void Unbind() const = 0;
		virtual uint32_t GetVertexCount() const = 0;
		virtual uint32_t GetIndexCount(int index=0) const = 0;
		/** The backend resources of sub-mesh p_index, handed to the draw command so the render
		 * thread never dereferences the front-end mesh. */
		virtual Rendering::Backend::ResourceHandle<Rendering::Backend::HwVertexArray>
			GetVertexArrayHandle(int p_index = 0) const
		{
			(void)p_index;
			return {};
		}
		virtual Rendering::Backend::ResourceHandle<Rendering::Backend::HwBufferObject>
			GetVertexBufferHandle() const
		{
			return {};
		}
		virtual Rendering::Backend::ResourceHandle<Rendering::Backend::HwBufferObject>
			GetIndexBufferHandle(int p_index = 0) const
		{
			(void)p_index;
			return {};
		}
		virtual const Rendering::Geometry::BoundingSphere& GetBoundingSphere()  = 0;
		virtual const Rendering::Geometry::bbox& GetBoundingBox()=0;
	};
}
