// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include <BRepCheck_Status.hxx>

#include <string>
#include <vector>

namespace Part
{
	class TopoShape;

	/** Options of Part::CheckShape. Mirrors SALOME GEOM's CheckShape options:
	 * checkGeometry maps to BRepCheck_Analyzer's GeomControls; exact also enables the
	 * geometry controls and BRepCheck_Analyzer's exact edge-tolerance checks. */
	struct ShapeCheckOptions
	{
		bool checkGeometry = false;
		bool exact = false;
	};

	/** One BRepCheck error and the sub-shapes that carry it. SubShapeIndices are 1-based
	 * indices in the TopExp::MapShapes(shape) order of the checked TopoShape. */
	struct ShapeCheckError
	{
		BRepCheck_Status status = BRepCheck_NoError;
		std::vector<int> subShapeIndices;
	};

	/** Result of Part::CheckShape. When fatalError is empty the analyzer ran and valid tells
	 * whether BRepCheck_Analyzer::IsValid() passed; errors is grouped by BRepCheck status.
	 * A null input shape or an exception from OCC returns valid=false with fatalError set. */
	struct ShapeCheckResult
	{
		bool valid = false;
		std::vector<ShapeCheckError> errors;
		std::string fatalError;
	};

	/** Check one committed shape. The check is read-only and uses the same
	 * BRepCheck_Analyzer configuration as SALOME GEOM's CheckShape. */
	ShapeCheckResult CheckShape(
		const TopoShape& shape,
		const ShapeCheckOptions& options = {});

	/** English display name for a BRepCheck status (same wording as SALOME where available). */
	std::string ShapeCheckStatusName(BRepCheck_Status status);
}
