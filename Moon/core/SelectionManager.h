#pragma once
#include <vector>
#include <Ecs/Entity.h>
#include <Interactive/Interactive/EventObject.h>
#define GetSelection MOON::SelectionManager::instance()
namespace MOON
{
	/**
	* One entry of the selection: an entity.
	*
	* This used to be the editor object's integer id. The pick results are entities now (see
	* Core::SceneSystem::HitRes), and an entity id carries its generation, so a selection left
	* behind by a destroyed object can be told apart from a live one instead of silently
	* resolving to whatever took its slot. The editor object is a lookup away
	* (Core::SceneSystem::Scene::GetActor) and stays the thing the tree and the property panel
	* work with.
	*/
	struct SelectID
	{
		SelectID() = default;
		explicit SelectID(Ecs::Entity p_entity) : entity(p_entity) {}

		bool operator==(const SelectID& p_other) const = default;

		void reset() { entity = Ecs::Entity{}; }
		bool isValid() const { return !entity.isNull(); }
		Ecs::Entity entity;
	};

	enum SelectEvent {
		SelectEdge = 1001,
		SelectFace,
		SelectAny,
		/** The selection was emptied - a click on empty space. It is not "any selection
		 * changed": nothing is selected any more, and a listener that wants to act on what was
		 * picked has nothing to act on. Kept separate so that distinction is explicit instead of
		 * a listener having to check for an empty set. */
		ClearSelect,
		None
	};
	enum SelectMode
	{
		OverrideSelect = 0,
		AddSelect
	};
	class SelectionManager:public EventObject
	{
	public:
		static SelectionManager& instance();
		void setPreselect(SelectID id);
		
		void select(const std::vector<SelectID>& selectIdLists);
		void clearSelect();
		void clearPreselect();
		SelectID getPreselect();
		std::vector<SelectID> getSelect();
		void setSelectMode(SelectMode mode);
		~SelectionManager();
	private:
		SelectionManager();
		class Internal;
		Internal* mInternal = nullptr;
	};
}
