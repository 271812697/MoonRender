#pragma once

#include "editor/UI/TaskPanel/ParamTaskDialog.h"
#include "TopoShape.h"

#include <QString>
#include <QVector>

class QVBoxLayout;
class QWidget;

namespace Part
{
	struct ShapeCheckResult;
	struct ShapeCheckOptions;
}

namespace MOON
{
	/** Check Shape as a TaskViewWidget task: the two SALOME options and a read-only,
	 * categorized result: one collapsible group per BRepCheck error, each containing a
	 * list with one row per incriminated sub-shape. TaskViewWidget owns OK/Apply/Cancel.
	 * Toggling an option or Apply reruns MoonGeomerty's Part::CheckShape; the geometry
	 * module remains TopoShape-only. */
	class CheckShapeTaskDialog final : public ParamTaskDialog
	{
		Q_OBJECT
	public:
		CheckShapeTaskDialog(
			QString p_objectName,
			Part::TopoShape p_shape,
			QWidget* p_parent = nullptr);
		~CheckShapeTaskDialog() override = default;

		QVariant getParamValue(const QString& p_propertyName) override;
		void setParamValue(const QString& p_propertyName, const QVariant& p_value) override;
		void clickOk() override;
		void clickApply() override;
		void clickCancel() override;
		QVector<int> ErrorSubShapeIndices() const { return m_errorSubShapeIndices; }

	signals:
		/** A shape row in either result tree was selected. The index is the 1-based
		 * TopExp::MapShapes index returned in ShapeCheckError::subShapeIndices.
		 * -1 means the result was rebuilt and any previous error highlight is stale. */
		void subShapeSelected(int p_subShapeIndex);
		/** The union of all incriminated sub-shapes in the latest result, as 1-based
		 * TopExp::MapShapes indices. The visualizer keeps all of them highlighted. */
		void errorSubShapesChanged(const QVector<int>& p_subShapeIndices);

	private:
		void RunCheck();
		void ClearResult();
		void PopulateResult(
			const Part::ShapeCheckResult& p_result,
			const Part::ShapeCheckOptions& p_options);

		QString m_objectName;
		Part::TopoShape m_shape;
		bool m_checkGeometryValue = false;
		bool m_exactValue = false;
		QVector<int> m_errorSubShapeIndices;
		QWidget* m_resultContainer = nullptr;
		QVBoxLayout* m_resultLayout = nullptr;
	};
}
