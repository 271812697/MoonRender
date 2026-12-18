#include "editor/Command/menubar/exportFile.h"
#include "editor/Language.h"
#include "renderer/SceneView.h"
#include "Core/Global/ServiceLocator.h"
#include "Ecs/Scene.h"
#include "core/component/CTopoShape.h"
#include "core/geometry/GeometryService.h"
#include "TopoShape.h"
#include "core/log.h"
#include <QtWidgets/QFileDialog>
#include <QCoreApplication>
namespace MOON {
	//-----------------------------------------------------------------------------
	ExportFileCommand::ExportFileCommand(QObject* parentObject)
		: Command(parentObject)
	{
		auto openfile=new QAction(this);
		setAction(openfile);
		openfile->setObjectName(QString::fromUtf8("actionFileOpen"));
		MOON::Language::SetLabel(openfile, QStringLiteral("\u5bfc\u51fa"), QStringLiteral("&Export"));
		openfile->setStatusTip("Export");
		// Ctrl+S belongs to Save (see SaveFileCommand); export is a different action.
		openfile->setShortcut(QCoreApplication::translate("pqFileMenuBuilder", "Ctrl+E", nullptr));
		QIcon icon9;
		icon9.addFile(QString::fromUtf8(":/widgets/icons/pqOpen.svg"), QSize(), QIcon::Normal, QIcon::Off);
		openfile->setIcon(icon9);
	}

	void ExportFileCommand::execute()
	{
		QString selectedFilter;
		QString fileName = QFileDialog::getSaveFileName(nullptr,
			tr("Export File"),
			QDir::homePath(),
			tr("STL File (*.stl);;STEP File (*.step)"), // 格式分开写
			&selectedFilter);
		if (fileName.isEmpty())
			return;
		auto& viewer = GetService(Editor::Panels::SceneView);
		if (!viewer.HasSelectedEntity())
			return;

		// What gets exported is the topology shape of the selected entity, which is a row of
		// its component store - the editor object behind the entity is not needed for it.
		auto* scene = viewer.GetScene();
		auto* topoComponent = scene != nullptr
			? MOON::TopoShapeHandleOf(*scene, viewer.GetSelectedEntity())
			: nullptr;
		if (topoComponent == nullptr)
			return;

		Part::TopoShape topoShape = topoComponent->GetShapeCopy();

		// ======================
		// 关键：自动识别后缀
		// ======================
		QString ext = QFileInfo(fileName).suffix().toLower();
		if (ext.isEmpty()) {
			// 用户没写后缀 → 根据选择的过滤器自动补全
			if (selectedFilter.contains("*.stl"))
				fileName += ".stl";
			else if (selectedFilter.contains("*.step"))
				fileName += ".step";
		}

		// 重新获取后缀
		ext = QFileInfo(fileName).suffix().toLower();
		// ======================
		// 根据后缀导出不同格式
		// ======================
		bool exportable = false;
		MOON::Geometry::ShapeExportFormat format
			= MOON::Geometry::ShapeExportFormat::Stl;
		if (ext == "stl") {
			exportable = true;
			format = MOON::Geometry::ShapeExportFormat::Stl;
		}
		else if (ext == "step" || ext == "stp") {
			exportable = true;
			format = MOON::Geometry::ShapeExportFormat::Step;
		}
		if (exportable) {
			// The export writers traverse the OCCT shape, so they run on the geometry backend.
			GeometryService::Get().ExportShape(
				topoShape.getShape(), fileName.toStdString(), format);
			CORE_INFO("Export queued for {0}", fileName.toStdString());
		}
		else {
			CORE_INFO("Exported file {0}", fileName.toStdString());
		}
	}
}

