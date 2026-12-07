#pragma once
#include <QtWidgets/QTreeView>
#include <QModelIndex>
#include <QStandardItem>

#include <Ecs/Entity.h>

namespace Core::ECS {
	class Actor;
}
namespace MOON {
	class TreeViewPanel;
	class Feature;
	
	/** The scene tree. It is keyed by entity, like the rest of the editor: an entity is an id
	 * with a generation, so a row that outlives the actor it was made for can never answer for
	 * a later actor that reused the id. What a row shows (name, tag, active) is read from the
	 * world's managers; the CAD features are the one thing that still has to be resolved back
	 * to its editor object, and only where the feature system is what is being asked (the
	 * context menu, rename, deleting a feature chain). */
	class TreeViewPanel : public QTreeView
	{
		Q_OBJECT
	public:
		enum OperationType
		{
			Add,
			Remove,
			Update
		};
		struct Operation
		{
			OperationType type;
			std::vector<::Ecs::Entity> entities;
		};
		TreeViewPanel(QWidget* parent);
		~TreeViewPanel();
		void updateTreeViewSketcherRoot();
		void addEntitiesToTree(const std::vector<::Ecs::Entity>& p_entities);
		void removeEntitiesFromTree(const std::vector<::Ecs::Entity>& p_entities);
		void updateEntitiesInTree(const std::vector<Operation>&operations);
	signals:
		void setSelectEntity(::Ecs::Entity entity);
		void itemHovered(::Ecs::Entity entity);   // 悬浮
		void itemLeave(::Ecs::Entity entity);
		void selectFeature(void* feature);
	public slots:
		void updateTreeViewSceneRoot();
		// 外部调用：根据 Entity 高亮 TreeView 项
		void highlightByEntity(::Ecs::Entity p_entity);
		// 清空高亮
		void clearHighlight();	
		void clearLastHoverIndex();
	public:
		QModelIndex m_highlightIndex; // 用来保存当前高亮index

	protected:
		
		void mousePressEvent(QMouseEvent* event) override;
		void mouseMoveEvent(QMouseEvent* event) override;

	private:
		/** The menu an item offers: deleting the actor it stands for. */
		void onContextMenu(const QPoint& p_pos);
		/** True when the item may be deleted: a feature, or an actor that belongs to
		 * no feature. The nodes under a feature - its render anchors, the solid and
		 * shell groups and the face/edge leaves - are how the feature is displayed,
		 * and the menu keeps the entry turned off for them. */
		bool canDeleteActor(Core::ECS::Actor* p_actor) const;
		void deleteActor(Core::ECS::Actor* p_actor);
		/** Deletes a feature together with every feature built on top of it. */
		void deleteFeatureChain(Feature* p_feature);
		/** Takes what was selected out of the selection and the property panel when
		 * the actors behind it are gone. */
		void refreshSelectionAfterRemoval();
		class TreeViewPanelInternal;
		TreeViewPanelInternal* mInternal;
	};
}
