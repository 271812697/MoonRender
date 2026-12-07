#pragma once
#include <QStandardItemModel>

#include <Ecs/Entity.h>

namespace Core::ECS {
	class Actor;
}
namespace Core::SceneSystem {
	class Scene;
}
namespace MOON
{
	class TreeViewPanel;
	/** The rows of the scene tree.
	 *
	 * A row stands for an entity, and that is what the model is keyed by (see the map of
	 * rows). What the row shows - the name, the icon of its tag, the eye - is read from the
	 * world's managers while the row is made, and the answer is stamped on the item, so
	 * painting a row never follows a pointer into an object that may already be gone. The
	 * one thing a row still keeps as a pointer is the feature it stands for, and only ever
	 * to *compare* it against the live chain while sorting (kFeatureRole).
	 */
	class EntityTreeModel : public QStandardItemModel
	{
		Q_OBJECT
	public:
		EntityTreeModel(TreeViewPanel* parent);
		~EntityTreeModel();

		// 🔥 批量操作接口
		void beginBatchOperation();
		void endBatchOperation();

		// 🔥 对象池接口
		QStandardItem* acquireItem();
		void releaseItem(QStandardItem* item);

		// 🔥 外部通知接口
		void notifyEntitiesCreated(const std::vector<::Ecs::Entity>& entities);
		void notifyEntitiesRemoved(const std::vector<::Ecs::Entity>& entities);
		void notifyEntitiesModified(const std::vector<::Ecs::Entity>& entities);

		// 🔥 增量更新（单个）
		void notifyEntityCreated(::Ecs::Entity entity);
		void notifyEntityRemoved(::Ecs::Entity entity);
		/** Shows a new name for an entity that was renamed: the item of the tree keeps the
		 * name it was made with, so it is written over here. */
		void updateEntityName(::Ecs::Entity p_entity);
		/** Puts the row of an entity into edit mode, so its name is typed where it is shown
		 * instead of in a dialog (the model applies it in setData). */
		void startRename(::Ecs::Entity p_entity);
		/** Applies a name typed on a row: the rows that stand for a feature or a body
		 * carry a name of their own, and that name goes to the actor (or the body).
		 * A name that is empty or already taken is refused, and the row keeps its text. */
		bool setData(
			const QModelIndex& index,
			const QVariant& value,
			int role = Qt::EditRole) override;
		/** Whether a row can be edited in place. It is asked on every edit instead of
		 * being written on the item when it is made: a body's row is created by the scene
		 * (which tells the tree about the actor right away) before the body itself is
		 * registered, so at that moment it could not know it is editable. */
		Qt::ItemFlags flags(const QModelIndex& index) const override;
		/** Where a row keeps "this one can be renamed". It is written when the row is made
		 * - from the actor, which is alive there - and read back while the tree paints:
		 * asking the actor then is not safe, because a row can outlive it. */
		static constexpr int kRenamableRole = Qt::UserRole + 5;
		/** Where a row keeps the feature it stands for (nullptr for a plain actor: an
		 * imported model, a light, a body). Written when the row is made and read back
		 * while the features are sorted - a row can outlive its actor, so the sort only
		 * ever compares this pointer against the live chain and never follows it. */
		static constexpr int kFeatureRole = Qt::UserRole + 6;
		QStandardItem* sceneRoot();
		QStandardItem* entityItem(::Ecs::Entity p_entity);
	
		void onSketcherChange();
		void onSceneRootChange();

	private slots:
		void onCheckStageChange(QStandardItem* item);
		void processPendingUpdates();
    private:
        struct PendingOperation {
            enum Type { Add, Remove, Modify };
            Type type;
            std::vector<::Ecs::Entity> entities;  // 批量操作
        };

        class ItemPool {
        private:
            std::vector<QStandardItem*> m_pool;
           // std::mutex m_mutex;

            // 🔥 重置 Item 状态
            void resetItem(QStandardItem* item) {
                if (!item) return;

                // 清空所有数据
                item->setText(QString());
                item->setIcon(QIcon());
                item->setData(QVariant(), Qt::UserRole);
                item->setData(QVariant(), Qt::UserRole + 1);
               item->setData(QVariant(), EntityTreeModel::kRenamableRole);
               item->setData(QVariant(), EntityTreeModel::kFeatureRole);
                item->setCheckState(Qt::Unchecked);
                item->setCheckable(false);
                item->setEditable(false);
                item->setToolTip(QString());
                item->setWhatsThis(QString());
                item->setStatusTip(QString());
                item->setAccessibleText(QString());
                item->setAccessibleDescription(QString());
            }

        public:
            ItemPool(int initialSize = 200) {
                m_pool.reserve(initialSize);
                for (int i = 0; i < initialSize; ++i) {
                    m_pool.push_back(new QStandardItem());
                }
            }

            ~ItemPool() {
                //std::lock_guard<std::mutex> lock(m_mutex);
                for (auto* item : m_pool) {
                    delete item;
                }
                m_pool.clear();
            }

            QStandardItem* acquire() {
               // std::lock_guard<std::mutex> lock(m_mutex);

                if (m_pool.empty()) {
                    for (int i = 0; i < 50; ++i) {
                        m_pool.push_back(new QStandardItem());
                    }
                }

                QStandardItem* item = m_pool.back();
                m_pool.pop_back();

                // 🔥 重置后再给出去
                resetItem(item);
                item->setCheckable(true);  // 默认可勾选

                return item;
            }

            void release(QStandardItem* item) {
                //we should never use this
                //if (!item) return;

                ////std::lock_guard<std::mutex> lock(m_mutex);

                //// 🔥 重置后回收
                //resetItem(item);
                //m_pool.push_back(item);
            }

            void clear() {
                //std::lock_guard<std::mutex> lock(m_mutex);
                for (auto* item : m_pool) {
                    delete item;
                }
                m_pool.clear();
            }

            size_t size() const {
               // std::lock_guard<std::mutex> lock(m_mutex);
                return m_pool.size();
            }
        };
        void processBatchAdd(const std::vector<::Ecs::Entity>& entities);
        void processBatchRemove(const std::vector<::Ecs::Entity>& entities);
        void processBatchModify(const std::vector<::Ecs::Entity>& entities);
        /** Puts the items that stand for features in the order the features are built
         * in - the order of the body, which is the chain - instead of the order they
         * happened to be added to the tree in (see the definition). */
        void sortFeatureItems();
        QStandardItem* createItemFromEntity(::Ecs::Entity entity);
        void addEntityToTree(::Ecs::Entity entity, QStandardItem* parent = nullptr);
        void removeEntityFromTree(::Ecs::Entity entity);
        void updateEntityInTree(::Ecs::Entity entity);

        // 辅助函数
        ::Ecs::Entity getEntityFromItem(QStandardItem* item) const;
        void updateTopoShapeRecursive(Core::ECS::Actor* actor);
       

        //struct Internal;
        //std::unique_ptr<Internal> m_internal;

        // 🔥 新成员变量
        ItemPool m_itemPool;
        std::vector<PendingOperation> m_pendingOps;
        QTimer* m_pendingTimer = nullptr;
        bool m_batchMode = false;
        bool m_isProcessing = false;
        int m_batchCounter = 0;

        // 性能统计（可选）
        struct Statistics {
            std::atomic<int> totalCreated{ 0 };
            std::atomic<int> totalRemoved{ 0 };
            std::atomic<int> poolHitCount{ 0 };
            std::atomic<int> poolMissCount{ 0 };
        } m_stats;
	private:
		class EntityTreeModelInternal;
		EntityTreeModelInternal* mInternal = nullptr;
	};
}
