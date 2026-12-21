#pragma once

#include "editor/UI/TaskPanel/ParamTaskDialog.h"

#include <TopoDS_Shape.hxx>

namespace MOON
{
	enum class EMeshTaskKind
	{
		Volume,
		Surface,
		Curve
	};

	/** The selection snapshot a mesh command hands to its task panel: the combined input shape
	 * in world coordinates, how many selected objects fed it, and its bounding-box diagonal. */
	struct MeshTaskRequest
	{
		EMeshTaskKind kind = EMeshTaskKind::Volume;
		TopoDS_Shape input;
		int targetCount = 0;
		double boundingDiagonal = 0.0;
	};

	/** Task panel for the Ribbon's 体网格 / 面网格 / 线网格 commands. The user edits the Gmsh
	 * options here; OK (确定) and Apply (应用) run the mesher with the current values and add the
	 * generated grid to the scene through toolInterface/GeneratedMeshPresentation. */
	class MeshTaskDialog : public ParamTaskDialog
	{
		Q_OBJECT
	public:
		explicit MeshTaskDialog(MeshTaskRequest p_request, QWidget* p_parent = nullptr);
		~MeshTaskDialog() override;

		QVariant getParamValue(const QString& propertyName) override;
		void setParamValue(const QString& propertyName, const QVariant& value) override;
		void clickOk() override;
		void clickApply() override;
		void clickCancel() override;

	private:
		void Generate();

		class Internal;
		Internal* mInternal = nullptr;
	};
}
