#pragma once
#include <QToolBar>

namespace MOON
{
	/** The Mesh ribbon page: volume / surface / line meshing of the current selection. */
	class MeshToolbar : public QToolBar
	{
		Q_OBJECT
	public:
		MeshToolbar(const QString& title, QWidget* parent = nullptr);
		MeshToolbar(QWidget* parentObject = nullptr);
		~MeshToolbar() override;
	private:
		class MeshToolbarInternal;
		MeshToolbarInternal* mInternal = nullptr;
		void constructor();
	};
}
