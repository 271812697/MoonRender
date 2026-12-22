#include "core/SelectionManager.h"
#include "renderer/SceneView.h"
#include "core/Global/ServiceLocator.h"
#include "core/component/TopoShapeView.h"
#include <Ecs/EntityInfoOps.h>
#include <unordered_set>

namespace MOON {
	namespace
	{
		// The topology leaves (Face_*/Edge_*) can live at arbitrary depth below
		// the topo actor (Solid/Shell groups), so resolve the selection by the
		// leaf name and by walking up to the TopoShapeView owner instead of
		// relying on the old Face/Edge render-children hierarchy.
		struct TopoSelectionInfo
		{
			::Core::ECS::Components::TopoShapeView* topo = nullptr;
			int childId = -1;
			bool isFace = false;
			bool isEdge = false;
			bool isVertex = false;
		};
		TopoSelectionInfo ResolveTopoSelection(::Ecs::Entity leaf)
		{
			TopoSelectionInfo info;
			if (leaf.isNull()) {
				return info;
			}
			// Asked by entity: the name of a leaf, its ancestors and the shape it belongs to are all
			// rows (stage C of docs/FeatureRebuild.md), so the pick resolution does not need an
			// editor object at all.
			Ecs::Scene* scene = GetMainScene;
			if (scene == nullptr) {
				return info;
			}
			const std::string name = Ecs::NameOf(*scene, leaf);
			if (name.rfind("Face_", 0) == 0) {
				info.isFace = true;
			}
			else if (name.rfind("Edge_", 0) == 0) {
				info.isEdge = true;
			}
			else if (name.rfind("Vertex_", 0) == 0) {
				info.isVertex = true;
			}
			else {
				return info;
			}
			try {
				// "Face_"/"Edge_" carry one digit prefix less than "Vertex_".
				info.childId = std::stoi(name.substr(info.isVertex ? 7 : 5));
			}
			catch (...) {
				return info;
			}
			for (::Ecs::Entity cur = ::Ecs::ParentOf(*scene, leaf);
				!cur.isNull(); cur = ::Ecs::ParentOf(*scene, cur)) {
				if (auto* handle = MOON::TopoShapeHandleOf(*scene, cur)) {
					info.topo = handle;
					break;
				}
			}
			return info;
		}
	}

	struct SelectIDHash
	{
		size_t operator()(const SelectID& id) const noexcept
		{
			return std::hash<uint32_t>{}(id.entity.getId());
		}
	};
	class SelectionManager::Internal 
	{
	public:
		Internal(SelectionManager* s):self(s){
			mSelectMode=OverrideSelect;
		}
		~Internal() {
		}
		void clearSelectEffect(const std::unordered_set<SelectID, SelectIDHash>& clearList) {
		
			std::unordered_map<::Core::ECS::Components::TopoShapeView*, int>selectFaceMap;
			std::unordered_map<::Core::ECS::Components::TopoShapeView*, int>selectEdgeMap;
			std::unordered_map<::Core::ECS::Components::TopoShapeView*, int>selectVertexMap;
			for (auto& id : clearList) {
				if (GetMainScene == nullptr || !GetMainScene->HasEntity(id.entity)) {
					continue;
				}
				{
					auto info = ResolveTopoSelection(id.entity);
					if (info.topo && info.childId != -1) {
						if (info.isFace) {
							selectFaceMap[info.topo] = 1;
						}
						else if (info.isEdge) {
							selectEdgeMap[info.topo] = 1;
						}
						else if (info.isVertex) {
							selectVertexMap[info.topo] = 1;
						}
					}
				}
			}
			for (auto& it : selectFaceMap) {
				it.first->selectChildFaces({});
			}
			for (auto& it : selectEdgeMap) {
				it.first->clearSelectLines();
			}
			for (auto& it : selectVertexMap) {
				it.first->clearSelectVertex();
			}
		}
	private:
		friend SelectionManager;
		SelectionManager* self = nullptr;
		SelectID preSelect;

		std::unordered_set<SelectID, SelectIDHash>selectIDs;
		SelectMode mSelectMode;
	};
	SelectionManager& SelectionManager::instance()
	{
		static SelectionManager manager;
		return manager;
	}
	void SelectionManager::setPreselect(SelectID id)
	{
		if (mInternal->preSelect != id) {
			clearPreselect();
			mInternal->preSelect = id;
			if (mInternal->preSelect.isValid()) {
				if (GetMainScene != nullptr && GetMainScene->HasEntity(mInternal->preSelect.entity)) {
					auto info = ResolveTopoSelection(mInternal->preSelect.entity);
					if (info.topo && info.childId != -1) {
						if (info.isFace) {
							info.topo->hoverChild(info.childId);
						}
						else if (info.isEdge) {
							info.topo->hoverChildLine(info.childId);
						}
						else if (info.isVertex) {
							info.topo->hoverChildVertex(info.childId);
						}
					}
				}
			}
		}
	}
	void SelectionManager::select(const std::vector<SelectID>& selectIdLists)
	{
		std::unordered_set<SelectID, SelectIDHash> beforeSelect = mInternal->selectIDs;
		//this means select nothing we need clear
		if (mInternal->mSelectMode == SelectMode::OverrideSelect&& selectIdLists.size()==0) {
			const bool changed = !mInternal->selectIDs.empty();
			mInternal->clearSelectEffect(mInternal->selectIDs);
			mInternal->selectIDs.clear();
			// A click on empty space is how a user drops what was selected (and, for a task that
			// was only being offered on a picked face, how they drop that too). It gets its own
			// event: nothing is selected afterwards, so it is not the "something was picked" event
			// listeners use to act on a pick. Returning without any event left every listener
			// believing the old selection was still standing.
			if (changed) {
				InvokeEvent(ClearSelect);
			}
			return;
		}
		
		if (mInternal->mSelectMode==SelectMode::OverrideSelect) {
			mInternal->selectIDs.clear();
			mInternal->selectIDs.insert(selectIdLists.begin(), selectIdLists.end());
		}
		else if(mInternal->mSelectMode == SelectMode::AddSelect)
		{
			if (selectIdLists.size() > 0) {
				mInternal->selectIDs.insert( selectIdLists.begin(), selectIdLists.end());
			}
		}
		if (mInternal->selectIDs != beforeSelect)
		{
			mInternal->clearSelectEffect(beforeSelect);
			std::unordered_map<::Core::ECS::Components::TopoShapeView*, std::vector<int>>selectFaceMap;
			std::unordered_map<::Core::ECS::Components::TopoShapeView*, std::vector<int>>selectEdgeMap;
			std::unordered_map<::Core::ECS::Components::TopoShapeView*, std::vector<int>>selectVertexMap;
			for (auto& id:mInternal->selectIDs) {
				if (GetMainScene == nullptr || !GetMainScene->HasEntity(id.entity)) {
					continue;
				}
				{
					auto info = ResolveTopoSelection(id.entity);
					if (info.topo && info.childId != -1) {
						if (info.isFace) {
							selectFaceMap[info.topo].push_back(info.childId);
						}
						else if (info.isEdge) {
							selectEdgeMap[info.topo].push_back(info.childId);
						}
						else if (info.isVertex) {
							selectVertexMap[info.topo].push_back(info.childId);
						}
					}
				}
			}
			for(auto&it:selectFaceMap){
				it.first->selectChildFaces(it.second);
			}
			for (auto& it : selectEdgeMap) {
				it.first->selectChildLines(it.second);
			}
			for (auto& it : selectVertexMap) {
				it.first->selectChildVertex(it.second);
			}
			InvokeEvent(SelectAny);
		}
	}
	void SelectionManager::clearSelect()
	{
		mInternal->selectIDs.clear();
	}
	void SelectionManager::clearPreselect()
	{
		if (mInternal->preSelect.isValid()) {
			if (GetMainScene != nullptr && GetMainScene->HasEntity(mInternal->preSelect.entity)) {
				auto info = ResolveTopoSelection(mInternal->preSelect.entity);
				if (info.topo) {
					if (info.isFace) {
						info.topo->clearHover();
					}
					else if (info.isEdge) {
						info.topo->clearHoverLine();
					}
					else if (info.isVertex) {
						info.topo->clearHoverVertex();
					}
				}
			}
			mInternal->preSelect.reset();
		}
	}
	SelectID SelectionManager::getPreselect()
	{
		return mInternal->preSelect;
	}
	std::vector<SelectID> SelectionManager::getSelect()
	{
		return std::vector<SelectID>{ mInternal->selectIDs.begin(), mInternal->selectIDs.end() };
	}
	void SelectionManager::setSelectMode(SelectMode mode)
	{
		mInternal->mSelectMode = mode;
	}
	SelectionManager::~SelectionManager()
	{
		if (mInternal) {
			delete mInternal;
		}
	}
	SelectionManager::SelectionManager():mInternal(new Internal(this))
	{
	}
}
