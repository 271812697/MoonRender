#pragma once

namespace tinyxml2
{
	class XMLDocument;
	class XMLNode;
}

namespace Core { class Engine; }
namespace Ecs { class Scene; }

namespace Core::SceneSystem
{
	/** Reads and writes the scene document (the <scene version="2"><actors> format).
	 *
	 * The file is a list of entities; each entity's name, tag, active flag and pose are the rows
	 * of the managers, and its parent is a document position (not an entity id). The serializer
	 * is free functions over an Ecs::Scene and the Core::Engine that creates the entities while
	 * reading.
	 */
	class SceneSerializer
	{
	public:
		static void Serialize(
			Ecs::Scene const& p_scene,
			tinyxml2::XMLDocument& p_doc,
			tinyxml2::XMLNode* p_root);

		static void Deserialize(
			Core::Engine& p_engine,
			Ecs::Scene& p_scene,
			tinyxml2::XMLDocument& p_doc,
			tinyxml2::XMLNode* p_root);
	};
}
