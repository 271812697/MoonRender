#pragma once

#include "editor/Command/command.h"

namespace MOON
{
	/** Ribbon entry that opens a 2D QGraphicsScene viewer of the selected TopoDS_Shape's
	 * B-Rep hierarchy (Solid -> Shell -> Face -> Wire -> Edge -> Vertex). */
	class TopologyStructureCommand final : public Command
	{
	public:
		explicit TopologyStructureCommand(QObject* p_parent);
		void execute() override;
	};
}
