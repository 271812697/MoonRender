#pragma once
namespace Core { class Engine; }
namespace Ecs { class Scene; }
namespace MOON {
// 读取 STEP 模型并返回其形状
	namespace IO {
       void ReadSTEP(const char* filePath, Core::Engine& engine, Ecs::Scene* scene);
	   void ReadSTEPBin(const char* filePath, Core::Engine& engine, Ecs::Scene* scene);
	}
}

