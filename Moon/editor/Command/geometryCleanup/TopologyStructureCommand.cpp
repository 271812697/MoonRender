#include "editor/Command/geometryCleanup/TopologyStructureCommand.h"

#include "editor/GeometryCleanup/SelectedGeometry.h"
#include "editor/Language.h"
#include "editor/UI/TopologyStructureDialog.h"
#include "core/log.h"
#include "renderer/SceneView.h"
#include "Core/Global/ServiceLocator.h"

#include <Ecs/Scene.h>

#include <QAction>
#include <QMessageBox>
#include <QWidget>

namespace MOON
{
	namespace
	{
		::Ecs::Scene* CurrentScene()
		{
			if (!::Core::Global::ServiceLocator::IsProvided<Editor::Panels::SceneView>()) {
				return nullptr;
			}
			return GetService(Editor::Panels::SceneView).GetScene();
		}

		void ShowWarning(QWidget* p_owner, const QString& p_message)
		{
			QMessageBox::warning(p_owner,
				Language::Pick(QStringLiteral("几何清理"), QStringLiteral("Geometry Cleanup")),
				p_message);
		}
	}

	TopologyStructureCommand::TopologyStructureCommand(QObject* p_parent)
		: Command(p_parent)
	{
		setAction(new QAction(this));
	}

	void TopologyStructureCommand::execute()
	{
		QWidget* owner = qobject_cast<QWidget*>(parent());
		::Ecs::Scene* scene = CurrentScene();
		if (scene == nullptr) {
			ShowWarning(owner, Language::Pick(
				QStringLiteral("当前没有可用的场景。"), QStringLiteral("There is no active scene.")));
			return;
		}
		GeometryCleanup::SelectedGeometry selection
			= GeometryCleanup::ResolveSelectedGeometry(*scene);
		if (selection.status == GeometryCleanup::ESelectedGeometryStatus::WrongSelectionCount) {
			ShowWarning(owner, selection.selectedCount == 0
				? Language::Pick(
					QStringLiteral("请先选择要查看结构的几何对象。"),
					QStringLiteral("Select a geometry object to inspect first."))
				: Language::Pick(
					QStringLiteral("请只选择一个几何对象再查看结构。"),
					QStringLiteral("Select exactly one geometry object to inspect.")));
			return;
		}
		if (selection.status == GeometryCleanup::ESelectedGeometryStatus::NoShapeComponent) {
			ShowWarning(owner, Language::Pick(
				QStringLiteral("所选对象没有 CTopoShape 几何组件。"),
				QStringLiteral("The selected object has no CTopoShape component.")));
			return;
		}
		if (selection.status == GeometryCleanup::ESelectedGeometryStatus::EmptyShape) {
			ShowWarning(owner, Language::Pick(
				QStringLiteral("所选对象的几何形状为空。"),
				QStringLiteral("The selected object has an empty geometry shape.")));
			return;
		}

		const std::string displayName = selection.selectedEntityName.empty()
			? selection.entityName : selection.selectedEntityName;
		CORE_INFO("[GeometryCleanup] Topology structure requested for '{}' (CTopoShape revision {})",
			displayName, selection.revision);
		auto* dialog = new TopologyStructureDialog(
			QString::fromStdString(displayName), selection.displayShape, owner);
		dialog->setAttribute(Qt::WA_DeleteOnClose);
		dialog->show();
		dialog->raise();
	}
}
