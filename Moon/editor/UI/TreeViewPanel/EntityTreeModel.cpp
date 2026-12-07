#include "EntityTreeModel.h"
#include "editor/Language.h"
#include "Core/Global/ServiceLocator.h"
#include "core/component/CTopoShape.h"
#include "Core/ECS/Actor.h"
#include "Core/SceneSystem/Scene.h"
#include "renderer/Context.h"
#include "treeViewpanel.h"
#include "Sketcher/SketcherObj.h"
#include "Sketcher/SketcherObjManager.h"
#include "core/log.h"
#include "feature/Feature.h"
#include "feature/FeatureBody.h"
#include "feature/FeatureOps.h"
#include <Ecs/EntityInfoManager.h>
#include <Ecs/TransformManager.h>
#include <Ecs/EntityInfoOps.h>
#include <algorithm>
#include <functional>
#include <unordered_map>
#include <unordered_set>
#include <QTimer>

namespace MOON {

	namespace
	{
		/** The scene the tree is showing. The rows read everything they display through it. */
		Core::SceneSystem::Scene* CurrentScene()
		{
			return GetService(Editor::Core::Context).sceneManager.GetCurrentScene();
		}

		/** The editor object an entity stands for, or null when no scene knows it (an entity
		 * of a scene that has been replaced, an actor that never joined one). Only the CAD
		 * features need it: their chain, their names and their bodies live outside the ECS. */
		Core::ECS::Actor* ActorOf(::Ecs::Entity p_entity)
		{
			if (p_entity.isNull())
			{
				return nullptr;
			}
			Core::SceneSystem::Scene* scene = CurrentScene();
			return scene != nullptr ? scene->GetActor(p_entity) : nullptr;
		}

		/** What a row shows as its name. An actor that has joined a scene has a row in the
		 * info manager; one that has not carries its name on the editor object until then
		 * (see TreeViewSync: a feature tells the tree about itself right away). */
		std::string EntityName(::Ecs::Entity p_entity)
		{
			Core::SceneSystem::Scene* scene = CurrentScene();
			if (scene == nullptr || p_entity.isNull())
			{
				return {};
			}
			::Ecs::EntityInfoManager& infos = scene->GetEntityInfoManager();
			if (infos.HasComponent(p_entity))
			{
				return infos.GetName(p_entity);
			}
			Core::ECS::Actor* actor = scene->GetActor(p_entity);
			return actor != nullptr ? actor->GetName() : std::string();
		}

		std::string EntityTag(::Ecs::Entity p_entity)
		{
			Core::SceneSystem::Scene* scene = CurrentScene();
			if (scene == nullptr || p_entity.isNull())
			{
				return {};
			}
			::Ecs::EntityInfoManager& infos = scene->GetEntityInfoManager();
			if (infos.HasComponent(p_entity))
			{
				return infos.GetTag(p_entity);
			}
			Core::ECS::Actor* actor = scene->GetActor(p_entity);
			return actor != nullptr ? actor->GetTag() : std::string();
		}

		bool EntityIsActive(::Ecs::Entity p_entity)
		{
			Core::SceneSystem::Scene* scene = CurrentScene();
			if (scene == nullptr || p_entity.isNull())
			{
				return false;
			}
			::Ecs::EntityInfoManager& infos = scene->GetEntityInfoManager();
			if (infos.HasComponent(p_entity))
			{
				return infos.IsActive(p_entity);
			}
			Core::ECS::Actor* actor = scene->GetActor(p_entity);
			return actor != nullptr ? actor->IsActive() : false;
		}

		/** The transform column: the tree's hierarchy is the one the transform manager holds. */
		::Ecs::TransformManager* Transforms()
		{
			Core::SceneSystem::Scene* scene = CurrentScene();
			return scene != nullptr ? &scene->GetTransformManager() : nullptr;
		}

		::Ecs::TransformManager::Instance InstanceOf(::Ecs::Entity p_entity)
		{
			::Ecs::TransformManager* transforms = Transforms();
			return transforms != nullptr ? transforms->GetInstance(p_entity) : 0;
		}

		bool HasParent(::Ecs::Entity p_entity)
		{
			::Ecs::TransformManager* transforms = Transforms();
			const ::Ecs::TransformManager::Instance i = InstanceOf(p_entity);
			return transforms != nullptr && i != 0 && transforms->GetParent(i) != 0;
		}

		/** The children of an entity, oldest first - the order the rows are listed in.
		 *
		 * The transform manager keeps its children in a singly linked list whose head is the
		 * *newest* child (InsertNode inserts first), so the walk itself comes out backwards;
		 * the tree has always listed them in the order they were made, so it is turned round
		 * here. */
		std::vector<::Ecs::Entity> ChildrenOf(::Ecs::Entity p_entity)
		{
			std::vector<::Ecs::Entity> children;
			::Ecs::TransformManager* transforms = Transforms();
			const ::Ecs::TransformManager::Instance i = InstanceOf(p_entity);
			if (transforms == nullptr || i == 0)
			{
				return children;
			}
			for (auto child = transforms->GetFirstChild(i);
				child != 0;
				child = transforms->GetNextSibling(child))
			{
				children.push_back(transforms->GetEntity(child));
			}
			std::reverse(children.begin(), children.end());
			return children;
		}
	}

	class EntityTreeModel::EntityTreeModelInternal {
	public:
		EntityTreeModelInternal(EntityTreeModel* model, TreeViewPanel* tree) :self(model), mTreeView(tree) {

		}
		void init() {
			QList<QStandardItem*> arrays;
			sceneRoot = new QStandardItem;
			sceneRoot->setText(MOON::Language::Pick(QStringLiteral("场景对象"), QStringLiteral("SceneActor")));
			sketcherRoot = new QStandardItem;
			sketcherRoot->setText(MOON::Language::Pick(QStringLiteral("草图"), QStringLiteral("Sketcher")));
			arrays.push_back(sceneRoot);
			arrays.push_back(sketcherRoot);
			self->invisibleRootItem()->appendColumn(arrays);
			mIconMaps["eyeOpen"] = QIcon(":/entityTree/icons/pqEyeball.svg");
			mIconMaps["eyeClose"] = QIcon(":/entityTree/icons/pqEyeballClosed.svg");
			
			mIconMaps["Geomerty"] = QIcon(":/widgets/icons/Geomerty.png");
			mIconMaps["Solid"] = QIcon(":/widgets/icons/Model.png");
			mIconMaps["Shell"] = QIcon(":/widgets/icons/Model.png");
			mIconMaps["TopoGroup"] = QIcon(":/widgets/icons/Model.png");
			mIconMaps["TopoFace"] = QIcon(":/widgets/icons/Geomerty.png");
			mIconMaps["TopoEdge"] = QIcon(":/widgets/icons/Geomerty.png");
			mIconMaps["TopoVertex"] = QIcon(":/widgets/icons/Geomerty.png");
			mIconMaps["PointLight"] = QIcon(":/widgets/icons/PointLight.png");
			mIconMaps["DirectionalLight"] = QIcon(":/widgets/icons/DirectionalLight.png");
			mIconMaps["SkyBox"] = QIcon(":/widgets/icons/SkyBox.svg");
			mIconMaps["PostProcessStack"] = QIcon(":/widgets/icons/PostProcessStack.svg");
			mIconMaps[""]= QIcon(":/widgets/icons/Model.png");
			mIconMaps["Sketcher"] = QIcon(":/widgets/icons/Sketcher_NewSketch.svg");

			mIconMaps["Pad"] = QIcon(":/widgets/icons/partdesign/PartDesign_Pad.svg");
			mIconMaps["Revolve"] = QIcon(":/widgets/icons/partdesign/PartDesign_Revolution.svg");
			mIconMaps["Thickness"] = QIcon(":/widgets/icons/partdesign/PartDesign_Thickness.svg");
			mIconMaps["Fillet"] = QIcon(":/widgets/icons/partdesign/PartDesign_Fillet.svg");
			mIconMaps["Chamfer"] = QIcon(":/widgets/icons/partdesign/PartDesign_Chamfer.svg");
			mIconMaps["Pocket"] = QIcon(":/widgets/icons/partdesign/PartDesign_Pocket.svg");
			mIconMaps["Groove"] = QIcon(":/widgets/icons/partdesign/PartDesign_Groove.svg");
			mIconMaps["DatumLine"] = QIcon(":/widgets/icons/partdesign/PartDesign_Line.svg");
			mIconMaps["DatumPlane"] = QIcon(":/widgets/icons/partdesign/PartDesign_Plane.svg");
			// A body is the node its features hang under, and it wears FreeCAD's body icon.
			mIconMaps["Body"] = QIcon(":/widgets/icons/partdesign/PartDesign_Body.svg");
			mIconMaps["Pipe"] = QIcon(":/widgets/icons/partdesign/PartDesign_AdditivePipe.svg");
			mIconMaps["PipeCut"] = QIcon(":/widgets/icons/partdesign/PartDesign_SubtractivePipe.svg");
			mIconMaps["Loft"] = QIcon(":/widgets/icons/partdesign/PartDesign_AdditiveLoft.svg");
			mIconMaps["LoftCut"] = QIcon(":/widgets/icons/partdesign/PartDesign_SubtractiveLoft.svg");
			mIconMaps["Helix"] = QIcon(":/widgets/icons/partdesign/PartDesign_AdditiveHelix.svg");
			mIconMaps["HelixCut"] = QIcon(":/widgets/icons/partdesign/PartDesign_SubtractiveHelix.svg");
			// The transform features show the icons their toolbar buttons wear.
			mIconMaps["PolarPattern"] = QIcon(":/widgets/icons/partdesign/PartDesign_PolarPattern.svg");
			mIconMaps["Mirror"] = QIcon(":/widgets/icons/partdesign/PartDesign_Mirrored.svg");
			mIconMaps["LinearPattern"] = QIcon(":/widgets/icons/partdesign/PartDesign_LinearPattern.svg");
		}
	private:
		friend EntityTreeModel;
		TreeViewPanel* mTreeView = nullptr;// treeView
		bool manaulCheck = false;
		QModelIndex	mCurrentSelect;
		EntityTreeModel* self = nullptr;
		QStandardItem* sceneRoot = nullptr;
		QStandardItem* sketcherRoot = nullptr;
		std::unordered_map<std::string, QIcon>mIconMaps;
		std::unordered_map<::Ecs::Entity, QStandardItem*, utils::Entity::Hasher> entityToItem;

	};
	EntityTreeModel::EntityTreeModel(TreeViewPanel* parent) :
		QStandardItemModel(parent), mInternal(new EntityTreeModelInternal(this, parent))
	{
		mInternal->init();
		RegService(EntityTreeModel, *this);
		connect(this, &QStandardItemModel::itemChanged, this, &EntityTreeModel::onCheckStageChange);
	}
	EntityTreeModel::~EntityTreeModel()
	{
		delete mInternal;
	}
	void EntityTreeModel::beginBatchOperation()
	{		
		mInternal->mTreeView->clearHighlight();
		mInternal->mTreeView->clearLastHoverIndex();
		m_batchMode = true;
		m_batchCounter++;
		m_pendingOps.clear();

		// 🔥 暂停所有视图更新
		mInternal->mTreeView->setUpdatesEnabled(false);
		blockSignals(true);

		// 🔥 停止定时器，避免中途触发
		if (m_pendingTimer) {
			m_pendingTimer->stop();
		}
	}
	void EntityTreeModel::endBatchOperation()
	{
		m_batchCounter--;
		if (m_batchCounter > 0) {
			return;  // 嵌套批量操作
		}

		m_batchMode = false;

		// 🔥 处理所有待定操作
		processPendingUpdates();

		// 🔥 恢复视图更新
		blockSignals(false);
		mInternal->mTreeView->setUpdatesEnabled(true);

		// 🔥 一次性刷新视图
		emit layoutChanged();
		emit dataChanged(QModelIndex(), QModelIndex());
	}
	QStandardItem* EntityTreeModel::acquireItem()
	{
		return m_itemPool.acquire();
	
	}
	void EntityTreeModel::releaseItem(QStandardItem* item)
	{
		m_itemPool.release(item);
	}
	void EntityTreeModel::notifyEntitiesCreated(const std::vector<::Ecs::Entity>& entities)
	{
		if (entities.empty()) return;

		if (m_batchMode) {
			// 批量模式：收集操作
			PendingOperation op;
			op.type = PendingOperation::Add;
			op.entities = entities;
			m_pendingOps.push_back(std::move(op));
			return;
		}

		// 直接处理
		processBatchAdd(entities);
	}
	void EntityTreeModel::notifyEntitiesRemoved(const std::vector<::Ecs::Entity>& entities)
	{
		if (entities.empty()) return;

		if (m_batchMode) {
			PendingOperation op;
			op.type = PendingOperation::Remove;
			op.entities = entities;
			m_pendingOps.push_back(std::move(op));
			return;
		}

		processBatchRemove(entities);
	}
	void EntityTreeModel::notifyEntitiesModified(const std::vector<::Ecs::Entity>& entities)
	{
		if (entities.empty()) return;

		if (m_batchMode) {
			PendingOperation op;
			op.type = PendingOperation::Modify;
			op.entities = entities;
			m_pendingOps.push_back(std::move(op));
			return;
		}
		processBatchModify(entities);
	}
	void EntityTreeModel::notifyEntityCreated(::Ecs::Entity entity)
	{
		if (entity.isNull()) return;

		if (m_batchMode) {
			// 合并到批量操作
			for (auto& op : m_pendingOps) {
				if (op.type == PendingOperation::Add) {
					op.entities.push_back(entity);
					return;
				}
			}
			PendingOperation op;
			op.type = PendingOperation::Add;
			op.entities.push_back(entity);
			m_pendingOps.push_back(op);
			return;
		}

		// 🔥 使用定时器延迟50ms，合并相同时间片内的更新
		if (!m_pendingTimer) {
			m_pendingTimer = new QTimer(this);
			m_pendingTimer->setSingleShot(true);
			connect(m_pendingTimer, &QTimer::timeout, this, &EntityTreeModel::processPendingUpdates);
		}

		// 添加到待处理列表
		PendingOperation op;
		op.type = PendingOperation::Add;
		op.entities = { entity };
		m_pendingOps.push_back(op);

		m_pendingTimer->start(50);  // 50ms内所有更新合并为一次
	}
	void EntityTreeModel::notifyEntityRemoved(::Ecs::Entity entity)
	{
		if (entity.isNull()) return;

		if (m_batchMode) {
			// 合并到批量操作
			for (auto& op : m_pendingOps) {
				if (op.type == PendingOperation::Remove) {
					op.entities.push_back(entity);
					return;
				}
			}
			PendingOperation op;
			op.type = PendingOperation::Remove;
			op.entities = { entity };
			m_pendingOps.push_back(op);
			return;
		}

		// 使用延迟合并
		PendingOperation op;
		op.type = PendingOperation::Remove;
		op.entities = { entity };
		m_pendingOps.push_back(op);

		if (m_pendingTimer) {
			m_pendingTimer->start(50);
		}
	}
	void EntityTreeModel::onSketcherChange()
	{
		//mInternal->manaulCheck = false;
		//mInternal->sketcherRoot->removeRows(0, mInternal->sketcherRoot->rowCount());
		//auto sketcherList=SketcherObjManager::instance().GetAllSketcherObjs();
		//auto curActiveSketch=SketcherObjManager::instance().GetCurrentActiveSketcherObj();
		//for (int i = 0;i < sketcherList.size();i++) {
		//	QStandardItem* temp = new QStandardItem;
		//	temp->setText(QString::fromStdString("sketcher"));
		//	temp->setIcon(mInternal->mIconMaps["Sketcher"]);
		//	mInternal->sketcherRoot->setChild(mInternal->sketcherRoot->rowCount(), temp);
		//	temp->setData(QVariant::fromValue((void*)sketcherList[i]), Qt::UserRole+1);
		//	temp->setData(QVariant::fromValue((void*)nullptr), Qt::UserRole);
		//	temp->setCheckable(true);
		//	temp->setCheckState(curActiveSketch== sketcherList[i] ? Qt::Checked : Qt::Unchecked);
		//}
		//mInternal->manaulCheck =true;
	}
	void EntityTreeModel::onSceneRootChange()
	{
		Core::SceneSystem::Scene* scene = CurrentScene();
		if (scene == nullptr) {
			return;
		}
		mInternal->mTreeView->clearHighlight();
		mInternal->mTreeView->clearLastHoverIndex();
		mInternal->manaulCheck = false;
		mInternal->sceneRoot->removeRows(0, mInternal->sceneRoot->rowCount());
		mInternal->entityToItem.clear();
		// The entities of the scene are what the tree shows - one row per actor, in the
		// order they were created in.
		const std::vector<::Ecs::Entity>& entities = scene->GetEntities();
		beginBatchOperation();
		notifyEntitiesCreated(entities);
		
		endBatchOperation();
	
		mInternal->manaulCheck = true;
	}
	void EntityTreeModel::processPendingUpdates()
	{
		if (m_pendingOps.empty()) return;
		// 🔥 合并操作（同类型且同Entity只保留最后一次）
		std::unordered_map<::Ecs::Entity, PendingOperation::Type, utils::Entity::Hasher> lastOp;
		// 从后往前遍历，保留最后一次操作
		for (auto it = m_pendingOps.rbegin(); it != m_pendingOps.rend(); ++it) {
			for (auto entity : it->entities) {
				if (lastOp.find(entity) == lastOp.end()) {
					lastOp[entity] = it->type;
				}
				else if (it->type== PendingOperation::Type::Remove) {
					lastOp[entity] = it->type;
				}
			}
		}

		// 按类型分组处理
		std::vector<::Ecs::Entity> toAdd;
		std::vector<::Ecs::Entity> toRemove;
		std::vector<::Ecs::Entity> toModify;

		// Walked in the order the entities were queued in rather than over the map: the
		// map only says *what* happened to each entity, and its own order is a hash
		// order, which is how the features of a document that was just read ended up
		// in the tree in an order that was not the one they were built in.
		std::unordered_set<::Ecs::Entity, utils::Entity::Hasher> queued;
		for (const PendingOperation& op : m_pendingOps) {
			for (::Ecs::Entity entity : op.entities) {
				if (!queued.insert(entity).second) {
					continue;  // already placed by its first appearance
				}
				switch (lastOp[entity]) {
				case PendingOperation::Add:
					toAdd.push_back(entity);
					break;
				case PendingOperation::Remove:
					toRemove.push_back(entity);
					break;
				case PendingOperation::Modify:
					toModify.push_back(entity);
					break;
				}
			}
		}

		m_pendingOps.clear();

		// 🔥 执行批量操作
		if (!toRemove.empty()) {
			processBatchRemove(toRemove);
		}
		if (!toAdd.empty()) {
			processBatchAdd(toAdd);
		}
		if (!toModify.empty()) {
			processBatchModify(toModify);
		}

		// 发射聚合信号
		if (!toAdd.empty() || !toRemove.empty()) {
			emit layoutChanged();
		}
	}
	QStandardItem* EntityTreeModel::sceneRoot()
	{
		return mInternal->sceneRoot;
	}
	QStandardItem* EntityTreeModel::entityItem(::Ecs::Entity p_entity)
	{
		auto found = mInternal->entityToItem.find(p_entity);
		return found != mInternal->entityToItem.end() ? found->second : nullptr;
	}
	// 同步子节点状态（父节点勾选/取消时调用）
	void syncChildItems(QStandardItem* parent, Qt::CheckState state) {
		for (int i = 0; i < parent->rowCount(); ++i) {
			QStandardItem* child = parent->child(i);
			if (child && child->isCheckable() && child->checkState() != state) {
				child->setCheckState(state);
				// 如果子节点还有子节点，递归同步
				if (child->hasChildren()) {
					syncChildItems(child, state);
				}
			}
		}
	}

	// 同步父节点状态（子节点勾选/取消时调用）
	void syncParentItem(QStandardItem* parent) {
		int checkedCount = 0;
		int totalCount = parent->rowCount();

		// 统计已勾选的子节点数量
		for (int i = 0; i < totalCount; ++i) {
			QStandardItem* child = parent->child(i);
			if (child && child->isCheckable() && child->checkState() == Qt::Checked) {
				checkedCount++;
			}
		}

		// 根据子节点勾选情况更新父节点状态
		Qt::CheckState newState;
		if (checkedCount == 0) {
			newState = Qt::Unchecked;      // 全未勾选
		}
		else if (checkedCount == totalCount) {
			newState = Qt::Checked;        // 全勾选
		}
		else {
			newState = Qt::PartiallyChecked; // 部分勾选（半选状态）
		}

		if (parent->checkState() != newState) {
			parent->setCheckState(newState);
			// 如果父节点还有父节点，递归检查
			if (parent->parent()) {
				syncParentItem(parent->parent());
			}
		}
	}

	void EntityTreeModel::onCheckStageChange(QStandardItem* item)
	{
		//// 防止递归调用导致的死循环
		static bool isProcessing = false;
		if (isProcessing) {
			return;
		}
		isProcessing = true;

		// 如果是父节点，同步所有子节点状态
		if (item->hasChildren()) {
			syncChildItems(item, item->checkState());
		}
		// 如果是子节点，检查是否需要同步父节点状态
		if (item->parent()) {
			syncParentItem(item->parent());
		}

		if (item->isCheckable()) {
			const ::Ecs::Entity entity = getEntityFromItem(item);
			if (!entity.isNull()) {
				const bool checked = item->checkState() == Qt::Checked;
				// The eye below the row's name. The flag is the entity's own row, and the
				// descendants follow it - that is what Actor::SetActive meant (stage C of
				// docs/FeatureRebuild.md), now done from the rows.
				Core::SceneSystem::Scene* scene = CurrentScene();
				if (scene != nullptr) {
					::Ecs::SetActiveRecursive(*scene, entity, checked);
					// Walk up the hierarchy and refresh the TopoShape render buffer whenever any
					// node of a topo actor is toggled. The topology leaves (Face_*/Edge_*) can
					// live at arbitrary depth below the topo actor (Solid/Shell groups), so a
					// plain parent lookup is no longer enough.
					for (::Ecs::Entity cur = entity; !cur.isNull(); cur = ::Ecs::ParentOf(*scene, cur)) {
						if (auto* handle = MOON::TopoShapeHandleOf(ActorOf(cur))) {
							handle->updateChildBuffer();
							break;
						}
					}
				}
			}
		}
		isProcessing = false;
	}
	void EntityTreeModel::processBatchAdd(const std::vector<::Ecs::Entity>& entities)
	{
		struct PendingAdd
		{
			::Ecs::Entity entity;
			QStandardItem* parent = nullptr;
		};

		for (const ::Ecs::Entity root : entities) {
			if (entityItem(root) != nullptr) {
				// Already in the tree. An add can arrive twice - a queued Add from makeDone plus
				// one from a rebuild the same frame - and a row per entity is the invariant the
				// whole panel is keyed by (the sketch showed up twice without this).
				continue;
			}
			{
				// The topology a shape is drawn through (Face_0, Edge_1, Solid, Shell, the
				// Faces/Edges/Vertices groups) is the renderer's, not the document's: one row per
				// face would bury the feature that made it. The three anchors a feature is drawn by
				// (AllFaces/AllEdges/AllVertices) stay, because that is where a shape's parts are
				// switched on and off from the tree.
				const std::string tag = EntityTag(root);
				if (tag == "TopoFace" || tag == "TopoEdge" || tag == "TopoVertex"
					|| tag == "TopoGroup" || tag == "Solid" || tag == "Shell") {
					continue;
				}
			}
			QStandardItem* rootParent = mInternal->sceneRoot;
			if (HasParent(root)) {
				// A parented entity belongs under its parent's row - a feature hangs under the
				// body it was made into. That filter used to drop the entity outright, so a
				// feature created after the last refresh never got a row at all (the parent's
				// row was there, but nothing re-read its children). It is added under the
				// parent's row when that row exists; otherwise it waits for the next refresh.
				::Ecs::TransformManager* transforms = Transforms();
				const ::Ecs::TransformManager::Instance i = InstanceOf(root);
				const ::Ecs::TransformManager::Instance parentInstance =
					(transforms != nullptr && i != 0) ? transforms->GetParent(i) : 0;
				QStandardItem* parentItem = parentInstance != 0
					? entityItem(transforms->GetEntity(parentInstance))
					: nullptr;
				if (parentItem == nullptr) {
					continue;
				}
				rootParent = parentItem;
			}
			std::vector<PendingAdd> stack;
			stack.push_back({ root, rootParent });
			while (!stack.empty()) {
				const PendingAdd current = stack.back();
				stack.pop_back();

				if (entityItem(current.entity) != nullptr) {
					// Already has a row (walked twice through two parents that both name it, or
					// added before this batch): one row per entity.
					continue;
				}
				QStandardItem* temp = m_itemPool.acquire();
				mInternal->entityToItem[current.entity] = temp;
				const std::string name = EntityName(current.entity);
				const std::string tag = EntityTag(current.entity);
				temp->setText(QString::fromStdString(name));
				if (mInternal->mIconMaps.find(tag) != mInternal->mIconMaps.end()) {
					temp->setIcon(mInternal->mIconMaps[tag]);
				}
				temp->setCheckable(true);
				temp->setCheckState(EntityIsActive(current.entity) ? Qt::Checked : Qt::Unchecked);
				temp->setData(QVariant::fromValue(current.entity.getId()), Qt::UserRole);
				// The feature this row stands for - asked by entity (feature/FeatureOps.h), so the
				// row keeps answering after the feature stops being an actor. Stamped while the
				// actor is alive: the sort below reads it back instead of following the pointer.
				if (Feature* feature = FeatureOps::FeatureOfEntity(current.entity)) {
					temp->setData(QVariant::fromValue(static_cast<void*>(feature)), kFeatureRole);
				}
				current.parent->appendRow(temp);

				const std::vector<::Ecs::Entity> childList = ChildrenOf(current.entity);
				// Reversed, so the first child is the one that comes out first: the stack
				// hands them out in the opposite order they were pushed in.
				for (auto it = childList.rbegin(); it != childList.rend(); ++it) {
					stack.push_back({ *it, temp });
				}
			}
		}
		// 统计
		m_stats.totalCreated += static_cast<int>(entities.size());
		m_stats.poolHitCount += static_cast<int>(entities.size());
		sortFeatureItems();
	}
	/** The features at the scene root are listed in the order they are built in, the
	 * order of the body - which is the chain, and what a document stores. That order
	 * is not the one the tree is filled in with: a refresh hands every actor over in
	 * one batch (see processPendingUpdates), so a feature could end up above the one
	 * it is built on, and reading a document showed the downstream feature first.
	 *
	 * Only the feature items are rearranged, and only among themselves: each one is
	 * put back into a slot that already held a feature, so a light or an imported
	 * model keeps the place it was created in. */
	void EntityTreeModel::sortFeatureItems()
	{
		if (mInternal == nullptr || mInternal->sceneRoot == nullptr) {
			return;
		}
		// Where a feature sits in the chain of its own body, by identity: a body is the
		// one list that has the order right, and every body's features hang under that
		// body's node - so this runs for the scene root and for each body node under it.
		//
		// The table is built from the bodies, not from the rows: a row can outlive the
		// actor it stands for (a scene that is replaced frees its actors before the tree
		// is rebuilt), and following such a row's pointer to ask its body is a read of
		// freed memory. The row's own pointer is only ever compared against this table.
		std::unordered_map<const Feature*, int> chainIndex;
		for (const FeatureBody* body : FeatureBody::All()) {
			if (body == nullptr) {
				continue;
			}
			const std::vector<Feature*>& chain = body->getFeatures();
			for (int i = 0; i < static_cast<int>(chain.size()); ++i) {
				if (chain[i] != nullptr) {
					chainIndex.emplace(chain[i], i);
				}
			}
		}
		const std::function<void(QStandardItem*)> sortUnder = [&](QStandardItem* root) {
		if (root == nullptr || root->rowCount() < 2) {
			return;
		}
		// "slots" would be the Qt keyword macro, hence the longer name.
		std::vector<int> featureSlots;
		std::vector<std::pair<int, QStandardItem*>> featureItems;
		for (int row = 0; row < root->rowCount(); ++row) {
			QStandardItem* item = root->child(row);
			if (item == nullptr) {
				continue;
			}
			// Read back what the row was made with, never the actor: a plain actor (an
			// imported model, a light) has no feature here and keeps its place.
			auto* feature = static_cast<Feature*>(item->data(kFeatureRole).value<void*>());
			if (feature == nullptr) {
				continue;
			}
			const auto known = chainIndex.find(feature);
			featureItems.emplace_back(
				// Not in a body's chain (one that was created but not committed yet,
				// say): after every feature that is.
				known != chainIndex.end() ? known->second : 1000000,
				item);
			featureSlots.push_back(row);
		}
		if (featureItems.size() < 2) {
			return;
		}
		std::stable_sort(
			featureItems.begin(), featureItems.end(),
			[](const std::pair<int, QStandardItem*>& a,
				const std::pair<int, QStandardItem*>& b) {
				return a.first < b.first;
			});
		bool inOrder = true;
		for (int i = 0; i < static_cast<int>(featureItems.size()); ++i) {
			if (root->child(featureSlots[i]) != featureItems[i].second) {
				inOrder = false;
				break;
			}
		}
		if (inOrder) {
			return;  // the common case: nothing to touch
		}
		// Every feature item is taken out - from the last slot up, so the rows below
		// keep their numbers on the way - and put back into those same slots in chain
		// order. takeRow() hands the items over instead of deleting them.
		for (int i = static_cast<int>(featureSlots.size()) - 1; i >= 0; --i) {
			root->takeRow(featureSlots[i]);
		}
		for (int i = 0; i < static_cast<int>(featureSlots.size()); ++i) {
			root->insertRow(featureSlots[i], featureItems[i].second);
		}
		// The features of each body hang under that body's node, so the same ordering is
		// applied one level down.
		for (int row = 0; row < root->rowCount(); ++row) {
			sortUnder(root->child(row));
		}
		};
		sortUnder(mInternal->sceneRoot);
	}
	void EntityTreeModel::processBatchRemove(const std::vector<::Ecs::Entity>& entities)
	{
		std::vector<QStandardItem*> rootItem;
		//remove entities
		for (::Ecs::Entity entity : entities) {
			auto it = mInternal->entityToItem.find(entity);
			if (it != mInternal->entityToItem.end()) {
				std::vector<QStandardItem*>stack;
				QStandardItem* curRootItem = it->second;
				rootItem.push_back(curRootItem);
				stack.push_back(curRootItem);
				while (!stack.empty()) {
					QStandardItem* item = stack.back();stack.pop_back();
					const ::Ecs::Entity rowEntity = getEntityFromItem(item);
					if (!rowEntity.isNull()) {
						mInternal->entityToItem.erase(rowEntity);
					}
					int rowCnt = item->rowCount();
					for (int i = 0;i < rowCnt;i++) {
						QStandardItem* child = item->child(i);
						stack.push_back(child);
					}
				}
			}
		}
		//remove QStandardItem
		for (int i = 0;i < rootItem.size();i++) {
			QStandardItem* curRootItem = rootItem[i];
			curRootItem->parent()->removeRow(curRootItem->row());
		}
		m_stats.totalRemoved += static_cast<int>(rootItem.size());
	}
	void EntityTreeModel::processBatchModify(const std::vector<::Ecs::Entity>& entities)
	{
		// 处理修改（名称、tag、激活状态等）
		for (::Ecs::Entity entity : entities) {
			auto it = mInternal->entityToItem.find(entity);
			if (it != mInternal->entityToItem.end()) {
				QStandardItem* item = it->second;

				// 更新名称
				//auto name = actor->GetName();
				//if (item->text() != QString::fromStdString(name)) {
				//	item->setText(QString::fromStdString(name));
				//}

				// 更新激活状态
				const bool active = EntityIsActive(entity);
				Qt::CheckState newState = active ? Qt::Checked : Qt::Unchecked;
				if (item->checkState() != newState) {
					item->setCheckState(newState);
				}

				// 更新图标（如果tag变化）
				//auto tag = actor->GetTag();
				//if (mInternal->mIconMaps.find(tag) != mInternal->mIconMaps.end()) {
				//	QIcon icon = mInternal->mIconMaps[tag];
				//	if (item->icon().cacheKey() != icon.cacheKey()) {
				//		item->setIcon(icon);
				//	}
				//}
			}
		}
	}
	QStandardItem* EntityTreeModel::createItemFromEntity(::Ecs::Entity entity)
	{
		if (entity.isNull()) return nullptr;

		QStandardItem* item = m_itemPool.acquire();

		const std::string tag = EntityTag(entity);
		item->setText(QString::fromStdString(EntityName(entity)));

		auto it = mInternal->mIconMaps.find(tag);
		if (it != mInternal->mIconMaps.end()) {
			item->setIcon(it->second);
		}

		item->setCheckable(true);
		item->setCheckState(EntityIsActive(entity) ? Qt::Checked : Qt::Unchecked);
		item->setData(QVariant::fromValue(entity.getId()), Qt::UserRole);
		// The editor object is only resolved here, while the actor is known to be alive,
		// and only its two CAD facts are kept: no pointer to it is stored on the row.
		// The feature is asked by entity (feature/FeatureOps.h), which is what a row can ask
		// after the feature itself stops being an actor.
		Core::ECS::Actor* actor = ActorOf(entity);
		Feature* feature = FeatureOps::FeatureOfEntity(entity);
		if (feature != nullptr) {
			item->setData(QVariant::fromValue(static_cast<void*>(feature)), kFeatureRole);
		}
		// Whether this row carries a name of its own (see flags()): the actor is alive
		// here, and the answer is kept on the item so that painting a row never has to
		// follow the pointer again - a row can outlive the actor it stands for.
		item->setData(
			feature != nullptr || tag == "Body",
			kRenamableRole
		);
		return item;
	}
	void EntityTreeModel::addEntityToTree(::Ecs::Entity entity, QStandardItem* parent)
	{
		if (entity.isNull()) return;

		QStandardItem* item = createItemFromEntity(entity);
		if (!item) return;

		mInternal->entityToItem[entity] = item;

		if (parent) {
			parent->appendRow(item);
		}
		else {
			// Under the row of its parent entity, or at the root when that row is not
			// there (its parent is not in the tree at all).
			QStandardItem* parentItem = nullptr;
			if (HasParent(entity)) {
				if (::Ecs::TransformManager* transforms = Transforms()) {
					const ::Ecs::TransformManager::Instance i = InstanceOf(entity);
					const ::Ecs::TransformManager::Instance parentInstance =
						transforms->GetParent(i);
					if (parentInstance != 0) {
						parentItem = entityItem(transforms->GetEntity(parentInstance));
					}
				}
			}
			(parentItem != nullptr ? parentItem : mInternal->sceneRoot)->appendRow(item);
		}
	}
	void EntityTreeModel::removeEntityFromTree(::Ecs::Entity entity)
	{
		if (entity.isNull()) return;

		auto it = mInternal->entityToItem.find(entity);
		if (it == mInternal->entityToItem.end()) return;

		QStandardItem* item = it->second;
		QStandardItem* parent = item->parent();

		if (parent) {
			parent->takeRow(item->row());
		}
		else {
			// 尝试从 sceneRoot 移除
			for (int i = 0; i < mInternal->sceneRoot->rowCount(); ++i) {
				if (mInternal->sceneRoot->child(i) == item) {
					mInternal->sceneRoot->takeRow(i);
					break;
				}
			}
		}

		mInternal->entityToItem.erase(it);
		m_itemPool.release(item);
	}
	void EntityTreeModel::updateEntityInTree(::Ecs::Entity entity)
	{
		if (entity.isNull()) return;

		auto it = mInternal->entityToItem.find(entity);
		if (it == mInternal->entityToItem.end()) return;

		QStandardItem* item = it->second;

		// 更新名称
		QString newName = QString::fromStdString(EntityName(entity));
		if (item->text() != newName) {
			item->setText(newName);
		}

		// 更新激活状态
		Qt::CheckState newState = EntityIsActive(entity) ? Qt::Checked : Qt::Unchecked;
		if (item->checkState() != newState) {
			item->setCheckState(newState);
		}

		// 更新图标
		const std::string tag = EntityTag(entity);
		auto iconIt = mInternal->mIconMaps.find(tag);
		if (iconIt != mInternal->mIconMaps.end()) {
			if (item->icon().cacheKey() != iconIt->second.cacheKey()) {
				item->setIcon(iconIt->second);
			}
		}
	}
	::Ecs::Entity EntityTreeModel::getEntityFromItem(QStandardItem* item) const
	{
		if (!item) return ::Ecs::Entity{};
		return ::Ecs::Entity::import(static_cast<int32_t>(item->data(Qt::UserRole).toUInt()));
	}
	void EntityTreeModel::updateEntityName(::Ecs::Entity p_entity)
	{
		if (mInternal == nullptr || p_entity.isNull()) {
			return;
		}
		const auto found = mInternal->entityToItem.find(p_entity);
		if (found == mInternal->entityToItem.end() || found->second == nullptr) {
			return;
		}
		// The name an item was made with is its text; renaming an actor does not tell the
		// item, so it is written over here.
		found->second->setText(QString::fromStdString(EntityName(p_entity)));
	}

	void EntityTreeModel::startRename(::Ecs::Entity p_entity)
	{
		if (mInternal == nullptr || p_entity.isNull() || mInternal->mTreeView == nullptr) {
			CORE_WARN(
				"[TreeView] cannot rename: model {0}, entity {1}, view {2}",
				mInternal != nullptr,
				!p_entity.isNull(),
				mInternal != nullptr && mInternal->mTreeView != nullptr);
			return;
		}
		QStandardItem* item = entityItem(p_entity);
		if (item == nullptr) {
			CORE_WARN(
				"[TreeView] cannot rename '{0}': it has no row in the tree",
				EntityName(p_entity));
			return;
		}
		const QModelIndex index = indexFromItem(item);
		if (!index.isValid()) {
			CORE_WARN(
				"[TreeView] cannot rename '{0}': its row is not an index",
				EntityName(p_entity));
			return;
		}
		CORE_INFO(
			"[TreeView] renaming '{0}': editable {1}, triggers {2}",
			EntityName(p_entity),
			(item->flags() & Qt::ItemIsEditable) != 0,
			static_cast<int>(mInternal->mTreeView->editTriggers()));
		// The editor is put on the row itself: what is typed there arrives in setData().
		mInternal->mTreeView->setCurrentIndex(index);
		mInternal->mTreeView->edit(index);
	}

	Qt::ItemFlags EntityTreeModel::flags(const QModelIndex& index) const
	{
		Qt::ItemFlags flags = QStandardItemModel::flags(index);
		if (!index.isValid()) {
			return flags;
		}
		const QStandardItem* item = itemFromIndex(index);
		// Whether the row can be edited in place is read off the item, where it was put
		// while the actor was alive (see createItemFromEntity). Qt asks this for every row
		// it paints, hovers or selects, and a row can outlive the actor it stands for - so
		// the actor is never looked at from here.
		if (item != nullptr && item->data(kRenamableRole).toBool()) {
			flags |= Qt::ItemIsEditable;
		}
		else {
			flags &= ~Qt::ItemIsEditable;
		}
		return flags;
	}

	bool EntityTreeModel::setData(const QModelIndex& index, const QVariant& value, int role)
	{
		if (role == Qt::EditRole && index.isValid()) {
			Core::ECS::Actor* actor = ActorOf(getEntityFromItem(itemFromIndex(index)));
			if (actor != nullptr) {
				const std::string wanted = value.toString().trimmed().toStdString();
				if (wanted.empty() || wanted == actor->GetName()) {
					return false;  // nothing to change: the row keeps its text
				}
				if (FeatureBody* body = FeatureBody::OfEntity(actor->GetEntity())) {
					// A body's name is what the tree shows it as and what a document
					// writes into its <Body> node, and it has to tell the bodies apart.
					for (FeatureBody* other : FeatureBody::All()) {
						if (other != nullptr && other != body && other->GetName() == wanted) {
							CORE_WARN(
								"[TreeView] '{0}' is already the name of another body; the "
								"name was not changed",
								wanted);
							return false;
						}
					}
					body->SetName(wanted);
				}
				else if (Feature* feature = FeatureOps::FeatureOfEntity(actor->GetEntity())) {
					// The name has to stay unique inside the body: the tree shows it, and a
					// document finds an actor by name when it puts back what the eye
					// switched off.
					if (FeatureBody* body = feature->getBody()) {
						for (Feature* other : body->getFeatures()) {
							if (other != nullptr && other != feature
								&& other->GetName() == wanted) {
								CORE_WARN(
									"[TreeView] '{0}' is already the name of another feature "
									"of this body; the name was not changed",
									wanted);
								return false;
							}
						}
					}
					// By entity (feature/FeatureOps.h), like the read side: the name is the
					// scene's row, so a feature that stops being an actor keeps working.
					FeatureOps::SetFeatureName(*feature, wanted);
				}
				else {
					return false;  // a row that has no name of its own
				}
			}
		}
		return QStandardItemModel::setData(index, value, role);
	}
	void EntityTreeModel::updateTopoShapeRecursive(Core::ECS::Actor* actor)
	{
		if (!actor) return;

		if (MOON::TopoShapeHandleOf(actor) != nullptr) {
			auto topoComp = MOON::TopoShapeHandleOf(actor);
			if (topoComp) {
				topoComp->updateChildBuffer();
			}
		}

		for (auto* child : actor->GetChildren()) {
			updateTopoShapeRecursive(child);
		}
	}
}
