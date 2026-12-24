#include "editor/Command/geometryCleanup/CheckShapeCommand.h"

#include "editor/GeometryCleanup/SelectedGeometry.h"
#include "editor/GeometryCleanup/CheckShapeHighlight.h"
#include "editor/UI/TaskPanel/CheckShapeTaskDialog.h"
#include "editor/UI/TaskPanel/TaskViewWidget.h"
#include "editor/Language.h"
#include "core/log.h"
#include "renderer/SceneView.h"
#include "Core/Global/ServiceLocator.h"

#include <Ecs/Scene.h>

#include <QAction>
#include <QMessageBox>
#include <QWidget>

#include <utility>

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

	CheckShapeCommand::CheckShapeCommand(QObject* p_parent)
		: Command(p_parent)
	{
		setAction(new QAction(this));
	}

	void CheckShapeCommand::execute()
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
					QStringLiteral("请先选择要检查的几何对象。"),
					QStringLiteral("Select a geometry object to check first."))
				: Language::Pick(
					QStringLiteral("请只选择一个几何对象再检查形状。"),
					QStringLiteral("Select exactly one geometry object to check.")));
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

		CORE_INFO("[GeometryCleanup] Check Shape requested for '{}' (CTopoShape revision {})",
			selection.entityName, selection.revision);
		auto& task = GetService(TaskViewWidget);
		if (task.hasTask()) {
			ShowWarning(owner, Language::Pick(
				QStringLiteral("请先完成或取消当前的任务面板。"),
				QStringLiteral("Finish or cancel the current task panel first.")));
			return;
		}
		auto* dialog = new CheckShapeTaskDialog(
			QString::fromStdString(selection.entityName), selection.shape);
		auto* highlighter = new GeometryCleanup::CheckShapeHighlight(
			*scene, selection.entity, selection.shape, selection.revision, dialog);
		QObject::connect(dialog, &CheckShapeTaskDialog::subShapeSelected,
			highlighter, &GeometryCleanup::CheckShapeHighlight::SelectSubShape);
		QObject::connect(dialog, &CheckShapeTaskDialog::errorSubShapesChanged,
			highlighter, &GeometryCleanup::CheckShapeHighlight::SetErrorSubShapes);
		highlighter->SetErrorSubShapes(dialog->ErrorSubShapeIndices());
		task.setTaskDialog(dialog);
	}
}
