#include "treesync.h"

#include "treeViewpanel.h"

#include "Core/Global/ServiceLocator.h"
#include "core/log.h"

namespace MOON
{
	TreeViewSync& TreeViewSync::Instance()
	{
		static TreeViewSync sync;
		return sync;
	}

	void TreeViewSync::Add(::Ecs::Entity p_entity)
	{
		std::lock_guard<std::mutex> lock(m_mutex);
		if (!p_entity.isNull())
		{
			m_added.push_back(p_entity);
		}
	}

	void TreeViewSync::Remove(::Ecs::Entity p_entity)
	{
		std::lock_guard<std::mutex> lock(m_mutex);
		if (!p_entity.isNull())
		{
			m_removed.push_back(p_entity);
		}
	}

	void TreeViewSync::Update(::Ecs::Entity p_entity)
	{
		std::lock_guard<std::mutex> lock(m_mutex);
		if (!p_entity.isNull())
		{
			m_modified.push_back(p_entity);
		}
	}

	void TreeViewSync::Refresh()
	{
		std::lock_guard<std::mutex> lock(m_mutex);
		m_refresh = true;
	}

	bool TreeViewSync::IsPending() const
	{
		std::lock_guard<std::mutex> lock(m_mutex);
		return !m_added.empty() || !m_removed.empty() || !m_modified.empty() || m_refresh;
	}

	bool TreeViewSync::Flush()
	{
		std::vector<::Ecs::Entity> added;
		std::vector<::Ecs::Entity> removed;
		std::vector<::Ecs::Entity> modified;
		bool refresh = false;
		{
			std::lock_guard<std::mutex> lock(m_mutex);
			const bool hasOperations
				= !m_added.empty() || !m_removed.empty() || !m_modified.empty();
			refresh = m_refresh;
			if (!hasOperations && !refresh)
			{
				return false;
			}
			if (hasOperations)
			{
				added.swap(m_added);
				removed.swap(m_removed);
				modified.swap(m_modified);
				// A refresh asked for while operations are flushed stays for the next flush.
			}
			else
			{
				m_refresh = false;
			}
		}

		// Nothing is ever provided before the editor has built its panels, and an actor can
		// ask for a row from a job thread during start-up: the request is dropped instead of
		// being kept against a tree that may never come.
		if (!::Core::Global::ServiceLocator::IsProvided<TreeViewPanel>())
		{
			std::lock_guard<std::mutex> lock(m_mutex);
			m_added.clear();
			m_removed.clear();
			m_modified.clear();
			m_refresh = false;
			return false;
		}

		const bool hasOperations = !added.empty() || !removed.empty() || !modified.empty();
		if (hasOperations)
		{
			std::vector<TreeViewPanel::Operation> operations;
			operations.push_back(TreeViewPanel::Operation(TreeViewPanel::OperationType::Add, added));
			operations.push_back(TreeViewPanel::Operation(TreeViewPanel::OperationType::Remove, removed));
			operations.push_back(TreeViewPanel::Operation(TreeViewPanel::OperationType::Update, modified));
			GetTreeView.updateEntitiesInTree(operations);
			return true;
		}

		CORE_INFO("[Viewer] refreshing the tree view");
		GetTreeView.updateTreeViewSceneRoot();
		CORE_INFO("[Viewer] tree view refreshed");
		return true;
	}
}
