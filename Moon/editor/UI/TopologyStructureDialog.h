#pragma once

#include "GeometryStructure.h"
#include "TopoShape.h"

#include <QDialog>
#include <QString>

class QGraphicsScene;
class QGraphicsView;
class QLabel;
class QShowEvent;

namespace MOON
{
	/** 2D QGraphicsScene graph of a TopoDS_Shape's B-Rep hierarchy. Sub-shapes are unique
	 * nodes arranged by type (Solid -> Shell -> Face -> Wire -> Edge -> Vertex); links
	 * show the containment relations. Read-only; no scene/ECS or geometry changes. */
	class TopologyStructureDialog final : public QDialog
	{
		Q_OBJECT
	public:
		TopologyStructureDialog(
			QString p_objectName,
			Part::TopoShape p_shape,
			QWidget* p_parent = nullptr);
		~TopologyStructureDialog() override;

	protected:
		void showEvent(QShowEvent* p_event) override;

	private:
		void BuildScene();
		void FitAll();
		void UpdateDetail();

		QString m_objectName;
		Part::TopoShape m_shape;
		Part::ShapeStructure m_structure;
		QGraphicsScene* m_scene = nullptr;
		QGraphicsView* m_view = nullptr;
		QLabel* m_summary = nullptr;
		QLabel* m_propType = nullptr;
		QLabel* m_propIndex = nullptr;
		QLabel* m_propOccurrence = nullptr;
		QLabel* m_propParent = nullptr;
		QLabel* m_propChildCount = nullptr;
		QLabel* m_propChildren = nullptr;
		QLabel* m_propertyHint = nullptr;
		QLabel* m_propOrientation = nullptr;
		QLabel* m_propClosed = nullptr;
		QLabel* m_propDegenerated = nullptr;
		QLabel* m_propSameRange = nullptr;
		QLabel* m_propSameParameter = nullptr;
		bool m_didInitialFit = false;
	};
}
