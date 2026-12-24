#pragma once

#include <QToolBar>

namespace MOON
{
	/** The Geometry Cleanup ribbon page: pre-meshing inspection and cleanup commands.
	 * The first command is Check Shape. Its geometry implementation is MoonGeomerty's
	 * TopoShape-only Part::CheckShape; ECS/Entity/CTopoShape resolution stays here in the
	 * command layer. */
	class GeometryCleanupToolbar : public QToolBar
	{
		Q_OBJECT
	public:
		explicit GeometryCleanupToolbar(const QString& title, QWidget* parent = nullptr);
		explicit GeometryCleanupToolbar(QWidget* parentObject = nullptr);
		~GeometryCleanupToolbar() override;

	private:
		class Internal;
		Internal* mInternal = nullptr;
		void constructor();
	};
}
