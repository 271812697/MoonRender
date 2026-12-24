#include "editor/Toolbar/geometryCleanupToolbar.h"

#include "editor/Toolbar/RibbonGroup.h"
#include "editor/Language.h"
#include "editor/Command/geometryCleanup/CheckShapeCommand.h"

#include <QAction>
#include <QWidget>

namespace MOON
{
	class GeometryCleanupToolbar::Internal
	{
	public:
		explicit Internal(GeometryCleanupToolbar* p_toolbar)
			: self(p_toolbar)
		{
			setup();
		}

		void setup()
		{
			checkShapeCommand = new CheckShapeCommand(self);
			checkShapeCommand->setIcon(QStringLiteral(":/widgets/icons/model32/GeometryCheck.svg"));

			self->setMovable(false);
			self->setFloatable(false);
			self->setIconSize(QSize(22, 22));

			auto* group = new RibbonGroup(QStringLiteral("几何检查"), self);
			group->addAction(checkShapeCommand->action());
			group->setGrid(1, 1);
			group->setDrawSeparator(false);
			QAction* groupAction = self->addWidget(group);
			Language::SetLabel(groupAction, QStringLiteral("几何检查"), QStringLiteral("Inspection"));

			retranslateUi();
		}

		void retranslateUi()
		{
			Language::SetLabel(checkShapeCommand->action(),
				QStringLiteral("检查形状"), QStringLiteral("Check Shape"));
		}

	private:
		GeometryCleanupToolbar* self = nullptr;
		CheckShapeCommand* checkShapeCommand = nullptr;
	};

	GeometryCleanupToolbar::GeometryCleanupToolbar(const QString& title, QWidget* parent)
		: QToolBar(title, parent)
	{
		constructor();
	}

	GeometryCleanupToolbar::GeometryCleanupToolbar(QWidget* parentObject)
		: QToolBar(parentObject)
	{
		constructor();
	}

	GeometryCleanupToolbar::~GeometryCleanupToolbar()
	{
		if (mInternal != nullptr) {
			delete mInternal;
			mInternal = nullptr;
		}
	}

	void GeometryCleanupToolbar::constructor()
	{
		mInternal = new Internal(this);
	}
}
