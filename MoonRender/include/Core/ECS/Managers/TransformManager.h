#pragma once

// Compatibility header. The old Core::ECS managers are the new Ecs layer's managers now;
// the implementation lives in Ecs/TransformManager.{h,cpp}. The old name stays as an alias so
// the components/editor that are not migrated yet keep compiling.

#include <Ecs/TransformManager.h>

namespace Core::ECS
{
	using TransformManager = ::Ecs::TransformManager;
}
