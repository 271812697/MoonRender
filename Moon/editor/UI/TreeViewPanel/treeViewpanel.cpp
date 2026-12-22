#pragma once
#include "treeViewpanel.h"
#include "core/EcsContext.h"
#include "core/FeatureEntity.h"
#include "core/component/TopoShapePresentation.h"
#include "toolInterface/GeneratedMeshPresentation.h"
#include "editor/Language.h"
#include "editor/UI/TreeViewPanel/EntityTreeModel.h"
#include "editor/UI/TreeViewPanel/EntityTreeStyle.h"
#include "editor/UI/PropertyPanel/PropertyWidget.h"
#include "Core/Global/ServiceLocator.h"
#include <Core/Engine.h>
#include <Core/SceneSystem/SceneUtils.h>
#include "Core/SceneSystem/SceneManager.h"
#include "Sketcher/SketcherObj.h"
#include "Sketcher/SketcherObjManager.h"
#include "renderer/Context.h"
#include "feature/Feature.h"
#include "feature/FeatureOps.h"
#include "feature/FeatureBody.h"
#include "feature/MoonDocument.h"
#include "editor/UI/TaskPanel/TaskViewWidget.h"
#include "editor/UI/TreeViewPanel/treesync.h"
#include "core/SelectionManager.h"
#include "core/JobSystem.h"
#include "core/log.h"
#include "renderer/SceneView.h"
#include <Ecs/Scene.h>
#include <Ecs/EntityInfoOps.h>
#include <QFileSystemModel>
#include <QAbstractItemModel>
#include <QHeaderView>
#include <QMouseEvent>
#include <QMenu>
#include <QInputDialog>
#include <QLineEdit>
#include <algorithm>
#include <string>
#include <vector>

namespace MOON {
	namespace
	{
		/** The body that was copied last, as the text a document would write: it is kept
		 * as text so that a copy cannot dangle when the body it came from is deleted. */
		std::string g_copiedBody;
	}

	static bool isEntityCheckAble(const std::string& name) {
		if (name == "HeadLight" || name == "PointLight1" || name == "PointLight2" || name == "PointLight3" || name == "PointLight4") {
			return false;
		}
		return true;
	}
	namespace
	{
		/** The editor-facing name of an entity, read from the scene's info manager: the tree
		 * asks "may this row be picked" by name, and there is no editor object to ask
		 * (stage C of docs/FeatureRebuild.md).
		 *
		 * Read off the context's scene manager rather than the scene view: this is called
		 * from the mouse handlers of a panel that exists before any viewport does. */
		std::string EntityNameOf(::Ecs::Entity p_entity)
		{
			if (p_entity.isNull()) {
				return {};
			}
			auto* scene = GetService(Editor::Core::Context).sceneManager.GetCurrentScene();
			return scene != nullptr ? ::Ecs::NameOf(*scene, p_entity) : std::string();
		}

		/** The parent entity, read from the transform hierarchy (stage C of
		 * docs/FeatureRebuild.md): the chain the menu walks does not need the editor objects. */
		::Ecs::Entity ParentOf(::Ecs::Entity p_entity)
		{
			if (p_entity.isNull()) {
				return {};
			}
			auto* scene = GetService(Editor::Core::Context).sceneManager.GetCurrentScene();
			if (scene == nullptr) {
				return {};
			}
			::Ecs::TransformManager& transforms = scene->GetManagers().GetTransformManager();
			const ::Ecs::TransformManager::Instance instance = transforms.GetInstance(p_entity);
			if (instance == 0) {
				return {};
			}
			const ::Ecs::TransformManager::Instance parent = transforms.GetParent(instance);
			return parent != 0 ? transforms.GetEntity(parent) : ::Ecs::Entity{};
		}

		/** What the row under the cursor stands for: the entity the tree stamped on it. */
		::Ecs::Entity EntityOf(const QModelIndex& p_index)
		{
			if (!p_index.isValid()) {
				return ::Ecs::Entity{};
			}
			return ::Ecs::Entity::import(
				static_cast<int32_t>(p_index.data(Qt::UserRole).toUInt()));
		}
	}
	class HighlightDelegate : public QStyledItemDelegate
	{
	public:
		explicit HighlightDelegate(TreeViewPanel* panel, QObject* parent = nullptr)
			: QStyledItemDelegate(parent), m_panel(panel) {
		}

		void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
		{
			QStyleOptionViewItem opt = option;

			if (index == m_panel->m_highlightIndex) {
				opt.state |= QStyle::State_MouseOver;
			}

			QStyledItemDelegate::paint(painter, opt, index);
		}

	private:
		TreeViewPanel* m_panel;
	};
	class TreeViewPanel::TreeViewPanelInternal {
	public:
		TreeViewPanelInternal(TreeViewPanel* tree) :mSelf(tree) {
			mModel = new EntityTreeModel(mSelf);
		}
		~TreeViewPanelInternal() {
		}
	private:
		friend TreeViewPanel;
		EntityTreeModel* mModel = nullptr;
		TreeViewPanel* mSelf = nullptr;
		QModelIndex m_lastIndex;  // 记录上一次悬浮项
	};
	TreeViewPanel::TreeViewPanel(QWidget* parent) :QTreeView(parent), mInternal(new TreeViewPanelInternal(this))
	{
		RegService(TreeViewPanel, *this);
		QSizePolicy sizePolicy8(QSizePolicy::Preferred, QSizePolicy::Expanding);
		sizePolicy8.setHorizontalStretch(0);
		sizePolicy8.setVerticalStretch(0);
		sizePolicy8.setWidthForHeight(true);
		sizePolicy8.setHeightForWidth(this->sizePolicy().hasHeightForWidth());
		this->setSizePolicy(sizePolicy8);
		this->setModel(mInternal->mModel);
		//this->setItemDelegate(new EntityTreeViewStyleDelegate(this));
		this->header()->hide();
		this->setStyleSheet(R"(
    QTreeView::indicator:checked {
        image: url(:/entityTree/icons/pqEyeball.svg);
    }
    QTreeView::indicator:unchecked {
        image: url(:/entityTree/icons/pqEyeballClosed.svg);
    }
    QTreeView::item {
        height: 20px;
        padding-left: 4px;
    }
    QTreeView::item:hover {
        background-color: #cfe2f5;   /* 悬浮浅蓝，可自己改颜色 */
        color: #202020;
    }
    QTreeView::item:selected {
        background-color: #7ab2e8;   /* 选中颜色 */
        color: white;
    }
    QTreeView::branch {
        background: transparent;
    }
    QTreeView::branch:has-siblings:!adjoins-item,
    QTreeView::branch:has-siblings:adjoins-item,
    QTreeView::branch:!has-children:!has-siblings:adjoins-item {
        border-image: none;
    }
    QTreeView::branch:has-children:!has-siblings:closed,
    QTreeView::branch:closed:has-children:has-siblings {
        border-image: none;
        image: url(:/widgets/icons/arrow_right.svg);
    }
    QTreeView::branch:open:has-children:!has-siblings,
    QTreeView::branch:open:has-children:has-siblings {
        border-image: none;
        image: url(:/widgets/icons/arrow_down.svg);
    }
)");
		setMouseTracking(true);
		setFocusPolicy(Qt::StrongFocus);   // 获得焦点
		viewport()->setAttribute(Qt::WA_Hover); // 关键：让视图识别hov
		setItemDelegate(new HighlightDelegate(this, this));
		setSelectionBehavior(QAbstractItemView::SelectRows);
		setSelectionMode(QAbstractItemView::SingleSelection);

		// 👇 这一句是关键！禁止点行触发勾选
			// Editing is not started by the view's own triggers: a double click on a
			// feature is how its task panel is opened again, and a click must stay a
			// click. The rename in the menu opens the editor on the row itself
			// programmatically (see EntityTreeModel::startRename), which the triggers do
			// not take part in.
			setEditTriggers(QAbstractItemView::NoEditTriggers);

		setContextMenuPolicy(Qt::CustomContextMenu);
		connect(this, &QTreeView::customContextMenuRequested, this, &TreeViewPanel::onContextMenu);

		connect(this, &QTreeView::doubleClicked, this, [this](const QModelIndex& index)
			{
				if (!index.isValid()) return;
				// Only a feature has something to open: the row's entity is resolved back to
				// the feature by entity (feature/FeatureOps.h), and the task panel takes it
				// from there.
				if (Feature* feature = FeatureOps::FeatureOfEntity(EntityOf(index))) {
					emit selectFeature(feature);
				}
			});
	}
	TreeViewPanel::~TreeViewPanel()
	{
		delete mInternal;
	}

	void TreeViewPanel::updateTreeViewSketcherRoot()
	{
		//System::JobSystem::DelayExecute([this](JobDispatchArgs) {
			mInternal->mModel->onSketcherChange();
			//});
	}

	void TreeViewPanel::addEntitiesToTree(const std::vector<::Ecs::Entity>& p_entities)
	{
		//System::JobSystem::DelayExecute([this,actor](JobDispatchArgs) {
			mInternal->mModel->beginBatchOperation();
			mInternal->mModel->notifyEntitiesCreated(p_entities);
			mInternal->mModel->endBatchOperation();			
		//});
	}

	void TreeViewPanel::removeEntitiesFromTree(const std::vector<::Ecs::Entity>& p_entities)
	{
		//System::JobSystem::DelayExecute([this, actor](JobDispatchArgs) {
			mInternal->mModel->beginBatchOperation();
			mInternal->mModel->notifyEntitiesRemoved(p_entities);
			mInternal->mModel->endBatchOperation();
			//});
	}

	void TreeViewPanel::updateEntitiesInTree(const std::vector<Operation>& operations)
	{
		//System::JobSystem::DelayExecute([this, operations](JobDispatchArgs) {

			mInternal->mModel->beginBatchOperation();
			for (int i = 0;i < operations.size();i++) {
				if (operations[i].entities.size() > 0) {
					if (operations[i].type == OperationType::Add) {
						mInternal->mModel->notifyEntitiesCreated(operations[i].entities);
					}
					else if (operations[i].type == OperationType::Remove) {
						mInternal->mModel->notifyEntitiesRemoved(operations[i].entities);
					}
					else if (operations[i].type== OperationType::Update) {
						mInternal->mModel->notifyEntitiesModified(operations[i].entities);
					}
				}
			}
			mInternal->mModel->endBatchOperation();

			//});
	}

	void TreeViewPanel::updateTreeViewSceneRoot() {
		//System::JobSystem::DelayExecute([this](JobDispatchArgs) {
			mInternal->mModel->onSceneRootChange();
		//});
	}

	void TreeViewPanel::highlightByEntity(::Ecs::Entity p_entity)
	{
		if (p_entity.isNull()) {
			clearHighlight();
			return;
		}

		auto model = qobject_cast<MOON::EntityTreeModel*>(this->model());
		if (!model) return;
		auto item=model->entityItem(p_entity);
		if (item) {
			QModelIndex idx = item->index();
			if (idx != m_highlightIndex) {
				// 清空旧的
				QModelIndex old = m_highlightIndex;
				m_highlightIndex = idx;
				if (old.isValid()) update(old);
				if (idx.isValid()) update(idx);

				this->expand(idx.parent());//逐级展开折叠的父节点
				this->scrollTo(idx, QAbstractItemView::PositionAtCenter);//滚动至屏幕中间
			}
		}
	}

	void TreeViewPanel::clearHighlight()
	{
		if (m_highlightIndex.isValid()) {
			QModelIndex old = m_highlightIndex;
			m_highlightIndex = QModelIndex();
			update(old);
		}
	}

	void TreeViewPanel::clearLastHoverIndex()
	{
		mInternal->m_lastIndex = QModelIndex();
	}

	void TreeViewPanel::mousePressEvent(QMouseEvent* event)
	{
		QPoint mousePos = event->pos();
		QTreeView::mousePressEvent(event);
		QModelIndex index = indexAt(mousePos);
		if (!index.isValid()) return;
		QRect itemRect = visualRect(index);
		// 获取item在视图中的矩形
		if (!itemRect.contains(mousePos)) {
			return;
		}
		QStyleOptionViewItem option = viewOptions();
		option.rect = itemRect;
		option.index = index;
		QRect textRect = style()->subElementRect(QStyle::SE_ItemViewItemText, &option, this);
		QPoint posInItem = mousePos;
		if (textRect.contains(posInItem)) {
			const ::Ecs::Entity entity = EntityOf(index);
			if (!entity.isNull()) {
				if (isEntityCheckAble(EntityNameOf(entity))) {
				   GetService(PropertyWidget).setSelectedEntity(entity);
                   emit setSelectEntity(entity);
				}
			}
			else
			{
				//SketcherObj* sketcher = static_cast<SketcherObj*>(index.data(Qt::UserRole+1).value<void*>());
				//SketcherObjManager::instance().setCurrentActiveSketcherObj(sketcher);
			}
		}
	}
	void TreeViewPanel::mouseMoveEvent(QMouseEvent* event)
	{
		// 获取鼠标下的项
		QModelIndex index = indexAt(event->pos());
		if (index != mInternal->m_lastIndex) {	
			// 如果离开上一项 → 发送离开信号
			if (mInternal->m_lastIndex.isValid()) {
				emit itemLeave(EntityOf(mInternal->m_lastIndex));
			}
			// 如果进入新项 → 发送悬浮信号
			if (index.isValid()) {
				emit itemHovered(EntityOf(index));
			}
			mInternal->m_lastIndex = index;
		}
		QTreeView::mouseMoveEvent(event);
	}
	void TreeViewPanel::onContextMenu(const QPoint& p_pos)
	{
		const QModelIndex index = indexAt(p_pos);
		if (!index.isValid()) {
			return;
		}
		// The row names an entity; everything the menu edits is that entity's rows or the
		// feature/body that carries it (stage C of docs/FeatureRebuild.md: no editor object).
		const ::Ecs::Entity clicked = EntityOf(index);

		// The feature the clicked row belongs to: a feature's own row carries it, and a
		// row below it (a face, an edge, a render anchor) reaches it through its parents.
		// Renaming from any of them renames that feature, which is what is meant by it.
		// All of it by entity (feature/FeatureOps.h), not by "is this actor a feature".
		Feature* named = FeatureOps::FeatureOfEntity(EntityOf(index));
		for (::Ecs::Entity parent = ParentOf(clicked);
			!parent.isNull() && named == nullptr;
			parent = ParentOf(parent)) {
			named = FeatureOps::FeatureOfEntity(parent);
		}
		FeatureBody* clickedBody = FeatureBody::OfEntity(clicked);
		QMenu menu(this);
		QAction* remove = menu.addAction(QString());
		remove->setEnabled(canDeleteEntity(clicked));
		// A feature and a body both carry a name of their own - it is what the tree shows
		// and what a document writes down - so either can be renamed here.
		QAction* rename = menu.addAction(QString());
		rename->setEnabled(named != nullptr || clickedBody != nullptr);
		// A body can be copied and pasted: the copy is a body of its own, with every
		// feature of the one it came from built again and its links landing on the copies
		// (see MoonDocument::copyBody / pasteBody).
		QAction* copyBody = menu.addAction(QString());
		copyBody->setEnabled(clickedBody != nullptr);
		QAction* pasteBody = menu.addAction(QString());
		pasteBody->setEnabled(!g_copiedBody.empty());
		// A body node gets the one thing a body has that the tree can switch: whether new
		// features are made into it. The entry is a check box, so the menu says which body
		// is active and one click makes another one active (FreeCAD's "active body").
		QAction* makeActive = nullptr;
		if (clickedBody != nullptr) {
			makeActive = menu.addAction(QString());
			MOON::Language::SetLabel(makeActive, QStringLiteral("设为活动实体"), QStringLiteral("Active Body"));
			makeActive->setCheckable(true);
			makeActive->setChecked(clickedBody == FeatureBody::Active());
			menu.addSeparator();
		}
		// The order of the chain is what a feature is stacked on, so a feature that was
		// appended after something it should have come before is moved up or down here
		// (see FeatureBody::moveFeature - a move that would put a feature above what it
		// is built from is refused, and says why).
		Feature* feature = FeatureOps::FeatureOfEntity(EntityOf(index));
		// The chain a feature is moved in is the one of its own body, not of whatever
		// body happens to be active.
		FeatureBody* body = feature != nullptr && feature->getBody() != nullptr
			? feature->getBody()
			: FeatureBody::Active();
		const std::vector<Feature*>& chain = body->getFeatures();
		int chainIndex = -1;
		for (int i = 0; i < static_cast<int>(chain.size()); ++i) {
			if (chain[i] == feature) {
				chainIndex = i;
				break;
			}
		}
		QAction* moveUp = menu.addAction(QString());
		QAction* moveDown = menu.addAction(QString());
		// The context menu follows the UI language like the rest of the chrome.
		MOON::Language::SetLabel(remove, QStringLiteral("删除"), QStringLiteral("Delete"));
		MOON::Language::SetLabel(rename, QStringLiteral("重命名"), QStringLiteral("Rename"));
		MOON::Language::SetLabel(copyBody, QStringLiteral("复制"), QStringLiteral("Copy"));
		MOON::Language::SetLabel(pasteBody, QStringLiteral("粘贴"), QStringLiteral("Paste"));
		MOON::Language::SetLabel(moveUp, QStringLiteral("上移"), QStringLiteral("Move Up"));
		MOON::Language::SetLabel(moveDown, QStringLiteral("下移"), QStringLiteral("Move Down"));

		moveUp->setEnabled(chainIndex > 0);
		moveDown->setEnabled(chainIndex >= 0
			&& chainIndex + 1 < static_cast<int>(chain.size()));

		QAction* chosen = menu.exec(viewport()->mapToGlobal(p_pos));
		if (chosen == nullptr) {
			return;
		}
		if (chosen == makeActive && clickedBody != nullptr) {
			FeatureBody::SetActive(clickedBody);
			CORE_INFO(
				"[Body] '{0}' is the body new features go into now",
				clickedBody->GetName());
			return;
		}
		if (chosen == rename) {
			// The name is typed on the row itself rather than in a dialog: the row turns
			// into an editor and what is written there is applied by the model (see
			// EntityTreeModel::startRename and setData). A row below a feature renames
			// that feature, a body row renames the body.
			//
			// The row is named by its entity - a feature is an entity and its rows, not the
			// actor a row might be drawn through (see EntityTreeModel::setData).
			::Ecs::Entity renameTarget;
			if (named != nullptr) {
				renameTarget = FeatureEntity::EntityOf(*named);
			}
			else if (clickedBody != nullptr && !clickedBody->GetEntity().isNull()) {
				renameTarget = clickedBody->GetEntity();
			}
			if (!renameTarget.isNull() && mInternal->mModel != nullptr) {
				mInternal->mModel->startRename(renameTarget);
			}
			return;
		}
		if (chosen == copyBody && clickedBody != nullptr) {
			g_copiedBody.clear();
			if (MoonDocument::copyBody(clickedBody, g_copiedBody)) {
				CORE_INFO(
					"[Body] '{0}' is copied: paste it to make a body of its own",
					clickedBody->GetName());
			}
			else {
				CORE_WARN("[Body] '{0}' could not be copied", clickedBody->GetName());
			}
			return;
		}
		if (chosen == pasteBody && !g_copiedBody.empty()) {
			if (MoonDocument::pasteBody(g_copiedBody) != nullptr) {
				GetTreeViewSync.Refresh();
			}
			return;
		}
		if (chosen == remove && !clicked.isNull()) {
			deleteEntity(clicked);
			return;
		}
		if (feature == nullptr || chainIndex < 0) {
			return;
		}
		if (chosen == moveUp) {
			body->moveFeature(feature, chainIndex - 1);
		}
		else if (chosen == moveDown) {
			body->moveFeature(feature, chainIndex + 1);
		}
	}
	bool TreeViewPanel::canDeleteEntity(::Ecs::Entity p_entity) const
	{
		if (p_entity.isNull()) {
			// The items of a sketch - its curves and its constraints - stand for the
			// sketch object rather than for an entity.
			return false;
		}
		if (FeatureBody::OfEntity(p_entity) != nullptr) {
			// A body is the chain itself: deleting the node would leave its features
			// without the body that rebuilds them, so it is not something this menu
			// removes (its features can be deleted one by one instead).
			return false;
		}
		if (FeatureOps::FeatureOfEntity(p_entity) != nullptr) {
			return true;
		}
		// A light, a camera, a post process stack or a reflection probe is part of how
		// the scene is set up rather than part of the model the tree edits, so those
		// actors are not something this menu deletes. Asked by entity, through the managers
		// that hold the data (stage S6 of docs/FeatureRebuild.md): a camera and a reflection
		// probe are rows there now, and the light/post process rows are what the components
		// will become.
		if (Ecs::Scene* scene = GetService(Editor::Panels::SceneView).GetScene()) {
			const ::Ecs::Entity entity = p_entity;
			if (scene->GetManagers().GetLightManager().HasComponent(entity)
				|| scene->GetManagers().GetCameraManager().HasComponent(entity)
				|| scene->GetManagers().GetPostProcessManager().HasComponent(entity)
				|| scene->GetManagers().GetReflectionProbeManager().HasComponent(entity)) {
				return false;
			}
		}
		// Anything that hangs under a feature is part of it: the render anchors, the
		// solid/shell groups and the face/edge leaves are how the feature is drawn and
		// picked, so deleting one of them on its own would leave the feature looking
		// for something that is no longer there.
		for (::Ecs::Entity parent = ParentOf(p_entity);
			!parent.isNull();
			parent = ParentOf(parent)) {
			if (FeatureOps::FeatureOfEntity(parent) != nullptr) {
				return false;
			}
		}
		return true;
	}
	void TreeViewPanel::deleteEntity(::Ecs::Entity p_entity)
	{
		if (p_entity.isNull()) {
			return;
		}
		const ::Ecs::Entity entity = p_entity;
		if (Feature* feature = FeatureOps::FeatureOfEntity(entity)) {
			deleteFeatureChain(feature);
			return;
		}
		// An ordinary actor - a light, an imported model - has nothing built on it, so it goes on
		// its own. What hangs under it goes with it. All of it by entity (stage C of
		// docs/FeatureRebuild.md): the engine destroys the rows and the id, and the scene only
		// loses the membership, so nothing here has to hold the editor object.
		auto scene = GetService(Editor::Panels::SceneView).GetScene();
		GetTreeViewSync.Remove(entity);
		if (scene != nullptr) {
			const std::string tag = Ecs::TagOf(*scene, entity);
			const bool hasPresentation = tag == "TopoShape";
			if (GeneratedMeshPresentation::IsMeshEntityTag(tag)) {
				// The generated mesh entity owns a runtime Model (not a resource manager entry):
				// free it before the renderable row disappears with the entity.
				GeneratedMeshPresentation::DestroyMeshModel(*scene, entity);
			}
			Core::SceneSystem::DestroyEntityTree(
				GetService(Editor::Core::Context).engine, *scene, entity);
			if (hasPresentation) {
				TopoShapePresentation::Instance().Release(entity);
				// Persistent non-feature shape entities live only in TopoShapeManager; deleting
				// them from the tree must drop that Moon-side row as well.
				EcsContext::Instance().GetTopoShapeManager().Remove(entity);
			}
		}
		refreshSelectionAfterRemoval();
	}
	void TreeViewPanel::deleteFeatureChain(Feature* p_feature)
	{
		// The body this chain belongs to, taken before anything is deleted: the features
		// of the chain go away below, and a feature that is gone cannot be asked for its
		// body any more.
		FeatureBody* body = p_feature != nullptr && p_feature->getBody() != nullptr
			? p_feature->getBody()
			: FeatureBody::Active();
		// The body is a chain: every feature listed after this one was built on it,
		// directly or through the ones in between, so it goes with it.
		const auto fromFeatureOnwards = [p_feature, body]() {
			std::vector<Feature*> chain;
			bool reached = false;
			for (Feature* feature : body->getFeatures()) {
				if (feature == p_feature) {
					reached = true;
				}
				if (reached) {
					chain.push_back(feature);
				}
			}
			return chain;
			};

		std::vector<Feature*> victims = fromFeatureOnwards();
		if (victims.empty()) {
			return;
		}
		// A panel holds the feature it edits while it is open, and cancelling the panel
		// of a feature that was never committed deletes that feature - so the chain is
		// read again afterwards.
		auto& taskPanel = GetService(TaskViewWidget);
		Feature* editing = taskPanel.editingFeature();
		if (editing != nullptr
			&& std::find(victims.begin(), victims.end(), editing) != victims.end()) {
			taskPanel.clickCancel();
			victims = fromFeatureOnwards();
			if (victims.empty()) {
				return;
			}
		}
		for (Feature* feature : victims) {
			// The drawing tools and the sketch panel reach a sketch through the
			// manager, which would be left with a pointer to something that is gone.
			if (MOON::FeatureOps::IsType(*feature, "SketcherFeature")) {
				SketcherObjManager::instance().removeSketcherFeature(feature);
			}
		}
		for (Feature* feature : victims) {
			FeatureEntity::RemoveFromScene(*feature);
		}
		// From the top of the chain down, so a feature never outlives the one it was
		// built on.
		for (int i = static_cast<int>(victims.size()) - 1; i >= 0; --i) {
			delete victims[i];
		}
		// What is left below was hidden when the features above it were built, so the
		// new top of the chain takes their place: without this the body would simply
		// disappear from the viewport with the features that just went.
		const std::vector<Feature*>& remaining = body->getFeatures();
		if (!remaining.empty()) {
			Feature* tip = remaining.back();
			for (Feature* feature : remaining) {
				const bool visible = feature == tip;
				if (FeatureEntity::IsActive(*feature) != visible) {
					FeatureEntity::SetActive(*feature, visible);
					GetTreeViewSync.Update(FeatureEntity::EntityOf(*feature));
				}
			}
		}
		refreshSelectionAfterRemoval();
	}
	void TreeViewPanel::refreshSelectionAfterRemoval()
	{
		auto scene = GetService(Editor::Panels::SceneView).GetScene();
		if (scene == nullptr) {
			return;
		}
		// Everything that was selected and is not in the scene any more has to leave
		// the selection and the property panel as well, or they keep naming entities
		// that were removed.
		bool lostSomething = false;
		for (const SelectID& id : SelectionManager::instance().getSelect()) {
			if (!scene->HasEntity(id.entity)) {
				lostSomething = true;
				break;
			}
		}
		if (lostSomething) {
			SelectionManager::instance().clearSelect();
			GetService(PropertyWidget).setSelectedEntity(::Ecs::Entity{});
			clearHighlight();
		}
	}
}
