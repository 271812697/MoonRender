#pragma once

#include "TopoShape.h"

#include <Ecs/Entity.h>

#include <QObject>
#include <QVector>

#include <cstdint>
#include <memory>

namespace Ecs
{
	class Scene;
}

namespace MOON::GeometryCleanup
{
	/** External visualization of a CheckShape result row. It reads the already
	 * discretized sub-shape mesh through TopoShapeView's generic mesh query and draws
	 * a red overlay via ImRenderer; TopoShapeView itself carries no inspection state. */
	class CheckShapeHighlight final : public QObject
	{
		Q_OBJECT
	public:
		CheckShapeHighlight(
			Ecs::Scene& p_scene,
			::Ecs::Entity p_entity,
			const Part::TopoShape& p_shape,
			std::uint64_t p_revision,
			QObject* p_parent = nullptr);
		~CheckShapeHighlight() override;

	public slots:
		/** All incriminated sub-shapes of the latest result; they stay highlighted together. */
		void SetErrorSubShapes(const QVector<int>& p_subShapeIndices);
		void SelectSubShape(int p_subShapeIndex);
		void Clear();

	private:
		struct Data;
		void RebuildGeometry();
		void Draw();

		std::unique_ptr<Data> m_data;
	};
}
