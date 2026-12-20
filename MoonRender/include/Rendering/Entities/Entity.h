#pragma once

#include "Rendering/Entities/TransformHandle.h"

namespace Rendering::Entities
{
	/**
	* Represents an entity with a transformation in space.
	*
	* The transform is a non-owning view of the ECS transform when there is one, and an identity
	* owned fallback otherwise (default cameras, lights created outside an actor).
	*/
	struct Entity
	{
		TransformHandle transform;
	};
}
