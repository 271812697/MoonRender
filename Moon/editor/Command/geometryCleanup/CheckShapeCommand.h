#pragma once

#include "editor/Command/command.h"

namespace MOON
{
	/** Ribbon entry for Check Shape. Resolves the selected Entity's CTopoShape snapshot and
	 * opens the report dialog; the B-Rep check itself stays in MoonGeomerty. */
	class CheckShapeCommand final : public Command
	{
	public:
		explicit CheckShapeCommand(QObject* p_parent);
		void execute() override;
	};
}
