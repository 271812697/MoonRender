#include "editor/GeometryCleanup/CheckShapeHighlight.h"

#include "editor/View/sceneview/immediateoverlayregistry.h"
#include "core/EcsContext.h"
#include "core/log.h"
#include "core/component/TopoShapeManager.h"
#include "core/component/TopoShapeView.h"
#include "Interactive/Im3DRenderer.h"

#include <Ecs/Scene.h>
#include <Ecs/TransformManager.h>

#include <TopExp.hxx>
#include <TopExp_Explorer.hxx>
#include <TopTools_IndexedMapOfShape.hxx>

#include <mutex>
#include <unordered_set>
#include <utility>
#include <vector>

namespace MOON::GeometryCleanup
{
	namespace
	{
		using TopoShapeView = Core::ECS::Components::TopoShapeView;
		using Mesh = TopoShapeView::SubShapeMesh;

		void CollectSubShapes(
			const TopoDS_Shape& p_shape,
			TopAbs_ShapeEnum p_type,
			TopTools_IndexedMapOfShape& p_map)
		{
			if (p_shape.IsNull()) {
				return;
			}
			if (p_shape.ShapeType() == p_type) {
				p_map.Add(p_shape);
			}
			for (TopExp_Explorer explorer(p_shape, p_type); explorer.More(); explorer.Next()) {
				p_map.Add(explorer.Current());
			}
		}

		void AppendTriangles(const Mesh& p_mesh, std::vector<Eigen::Vector3f>& p_out)
		{
			for (std::size_t i = 0; i + 2 < p_mesh.indices.size(); i += 3) {
				const std::uint32_t a = p_mesh.indices[i];
				const std::uint32_t b = p_mesh.indices[i + 1];
				const std::uint32_t c = p_mesh.indices[i + 2];
				if (a >= p_mesh.vertices.size()
					|| b >= p_mesh.vertices.size()
					|| c >= p_mesh.vertices.size()) {
					continue;
				}
				p_out.push_back(p_mesh.vertices[a]);
				p_out.push_back(p_mesh.vertices[b]);
				p_out.push_back(p_mesh.vertices[c]);
			}
		}

		void AppendLines(const Mesh& p_mesh, std::vector<Eigen::Vector3f>& p_out)
		{
			for (std::size_t i = 0; i + 1 < p_mesh.indices.size(); i += 2) {
				const std::uint32_t a = p_mesh.indices[i];
				const std::uint32_t b = p_mesh.indices[i + 1];
				if (a >= p_mesh.vertices.size() || b >= p_mesh.vertices.size()) {
					continue;
				}
				p_out.push_back(p_mesh.vertices[a]);
				p_out.push_back(p_mesh.vertices[b]);
			}
		}

		void AppendPoints(const Mesh& p_mesh, std::vector<Eigen::Vector3f>& p_out)
		{
			for (const std::uint32_t index : p_mesh.indices) {
				if (index < p_mesh.vertices.size()) {
					p_out.push_back(p_mesh.vertices[index]);
				}
			}
		}

		void AppendShapes(
			TopoShapeView& p_view,
			const TopTools_IndexedMapOfShape& p_shapes,
			const TopTools_IndexedMapOfShape* p_exclude,
			TopAbs_ShapeEnum p_type,
			std::vector<Eigen::Vector3f>& p_out)
		{
			TopoShapeView::SubShapeMesh mesh;
			for (int i = 1; i <= p_shapes.Extent(); ++i) {
				const TopoDS_Shape& shape = p_shapes(i);
				if (p_exclude != nullptr && p_exclude->FindIndex(shape) > 0) {
					continue;
				}
				if (!p_view.GetSubShapeMesh(shape, mesh)) {
					continue;
				}
				if (p_type == TopAbs_FACE) {
					AppendTriangles(mesh, p_out);
				}
				else if (p_type == TopAbs_EDGE) {
					AppendLines(mesh, p_out);
				}
				else if (p_type == TopAbs_VERTEX) {
					AppendPoints(mesh, p_out);
				}
			}
		}
	}

	struct CheckShapeHighlight::Data
	{
		Ecs::Scene* scene = nullptr;
		::Ecs::Entity entity;
		Part::TopoShape shape;
		std::uint64_t revision = 0;
		int overlayId = 0;
		std::mutex mutex;
		QVector<int> errorIndices;
		int selectedIndex = -1;
		// All incriminated sub-shapes of the latest check result, drawn in the base colour.
		std::vector<Eigen::Vector3f> allTriangleVertices;
		std::vector<Eigen::Vector3f> allLineVertices;
		std::vector<Eigen::Vector3f> allPointVertices;
		// The sub-shape whose tree item is selected, drawn in the selected colour. Its
		// geometry is the same mesh data; only the colour differs in Draw().
		std::vector<Eigen::Vector3f> selectedTriangleVertices;
		std::vector<Eigen::Vector3f> selectedLineVertices;
		std::vector<Eigen::Vector3f> selectedPointVertices;
	};

	CheckShapeHighlight::CheckShapeHighlight(
		Ecs::Scene& p_scene,
		::Ecs::Entity p_entity,
		const Part::TopoShape& p_shape,
		std::uint64_t p_revision,
		QObject* p_parent)
		: QObject(p_parent)
		, m_data(std::make_unique<Data>())
	{
		m_data->scene = &p_scene;
		m_data->entity = p_entity;
		m_data->shape = p_shape;
		m_data->revision = p_revision;
		m_data->overlayId
			= ImmediateOverlayRegistry::Instance().Add([this]() { Draw(); });
	}

	CheckShapeHighlight::~CheckShapeHighlight()
	{
		if (m_data && m_data->overlayId != 0) {
			ImmediateOverlayRegistry::Instance().Remove(m_data->overlayId);
		}
	}

	void CheckShapeHighlight::Clear()
	{
		if (!m_data) {
			return;
		}
		std::lock_guard<std::mutex> lock(m_data->mutex);
		m_data->allTriangleVertices.clear();
		m_data->allLineVertices.clear();
		m_data->allPointVertices.clear();
		m_data->selectedTriangleVertices.clear();
		m_data->selectedLineVertices.clear();
		m_data->selectedPointVertices.clear();
		m_data->errorIndices.clear();
		m_data->selectedIndex = -1;
	}

	void CheckShapeHighlight::SetErrorSubShapes(const QVector<int>& p_subShapeIndices)
	{
		if (!m_data) {
			return;
		}
		{
			std::lock_guard<std::mutex> lock(m_data->mutex);
			m_data->errorIndices = p_subShapeIndices;
			m_data->selectedIndex = -1;
		}
		RebuildGeometry();
	}

	void CheckShapeHighlight::SelectSubShape(int p_subShapeIndex)
	{
		if (!m_data) {
			return;
		}
		{
			std::lock_guard<std::mutex> lock(m_data->mutex);
			m_data->selectedIndex = p_subShapeIndex < 0 ? -1 : p_subShapeIndex;
		}
		RebuildGeometry();
	}

	void CheckShapeHighlight::RebuildGeometry()
	{
		if (!m_data) {
			return;
		}
		Data& data = *m_data;
		QVector<int> errorIndices;
		int selectedIndex = -1;
		{
			std::lock_guard<std::mutex> lock(data.mutex);
			errorIndices = data.errorIndices;
			selectedIndex = data.selectedIndex;
		}
		std::vector<Eigen::Vector3f> allTriangles;
		std::vector<Eigen::Vector3f> allLines;
		std::vector<Eigen::Vector3f> allPoints;
		std::vector<Eigen::Vector3f> selectedTriangles;
		std::vector<Eigen::Vector3f> selectedLines;
		std::vector<Eigen::Vector3f> selectedPoints;
		if (data.scene != nullptr) {
			const CTopoShape* component
				= EcsContext::Instance().GetTopoShapeManager().Find(data.entity);
			if (component != nullptr && component->GetRevision() == data.revision) {
				if (TopoShapeView* view = TopoShapeHandleOf(*data.scene, data.entity)) {
					TopTools_IndexedMapOfShape subShapes;
					TopExp::MapShapes(data.shape.getShape(), subShapes);
					const auto collect = [&](int p_index,
						TopTools_IndexedMapOfShape& p_faces,
						TopTools_IndexedMapOfShape& p_edges,
						TopTools_IndexedMapOfShape& p_vertices)
					{
						if (p_index <= 0 || p_index > subShapes.Extent()) {
							return;
						}
						const TopoDS_Shape& target = subShapes.FindKey(p_index);
						CollectSubShapes(target, TopAbs_FACE, p_faces);
						CollectSubShapes(target, TopAbs_EDGE, p_edges);
						CollectSubShapes(target, TopAbs_VERTEX, p_vertices);
					};
					TopTools_IndexedMapOfShape allFaces, allEdges, allVertices;
					for (const int index : errorIndices) {
						collect(index, allFaces, allEdges, allVertices);
					}
					TopTools_IndexedMapOfShape selectedFaces, selectedEdges, selectedVertices;
					collect(selectedIndex, selectedFaces, selectedEdges, selectedVertices);

					// The maps deduplicate by OCC shape identity. Every face / edge / vertex
					// appears once even when several error types or several tree items
					// include it (for example a face and its boundary edge). The selected
					// shape is removed from the base set and drawn once in the selected
					// colour, so only its colour differs and its alpha is not stacked.
					AppendShapes(*view, allFaces, &selectedFaces, TopAbs_FACE, allTriangles);
					AppendShapes(*view, allEdges, &selectedEdges, TopAbs_EDGE, allLines);
					AppendShapes(*view, allVertices, &selectedVertices, TopAbs_VERTEX, allPoints);
					AppendShapes(*view, selectedFaces, nullptr, TopAbs_FACE, selectedTriangles);
					AppendShapes(*view, selectedEdges, nullptr, TopAbs_EDGE, selectedLines);
					AppendShapes(*view, selectedVertices, nullptr, TopAbs_VERTEX, selectedPoints);
				}
			}
		}
		std::lock_guard<std::mutex> lock(data.mutex);
		data.allTriangleVertices = std::move(allTriangles);
		data.allLineVertices = std::move(allLines);
		data.allPointVertices = std::move(allPoints);
		data.selectedTriangleVertices = std::move(selectedTriangles);
		data.selectedLineVertices = std::move(selectedLines);
		data.selectedPointVertices = std::move(selectedPoints);
	}

	void CheckShapeHighlight::Draw()
	{
		if (!m_data) {
			return;
		}
		Data& data = *m_data;
		if (data.scene == nullptr) {
			return;
		}
		std::vector<Eigen::Vector3f> allTriangles, allLines, allPoints;
		std::vector<Eigen::Vector3f> selectedTriangles, selectedLines, selectedPoints;
		{
			std::lock_guard<std::mutex> lock(data.mutex);
			if (data.allTriangleVertices.empty()
				&& data.allLineVertices.empty()
				&& data.allPointVertices.empty()
				&& data.selectedTriangleVertices.empty()
				&& data.selectedLineVertices.empty()
				&& data.selectedPointVertices.empty()) {
				return;
			}
			allTriangles = data.allTriangleVertices;
			allLines = data.allLineVertices;
			allPoints = data.allPointVertices;
			selectedTriangles = data.selectedTriangleVertices;
			selectedLines = data.selectedLineVertices;
			selectedPoints = data.selectedPointVertices;
		}
		// Do not draw an overlay for an old snapshot after the CTopoShape was replaced.
		const CTopoShape* component
			= EcsContext::Instance().GetTopoShapeManager().Find(data.entity);
		if (component == nullptr || component->GetRevision() != data.revision) {
			Clear();
			return;
		}

		Maths::FMatrix4 world = Maths::FMatrix4::Identity;
		const ::Ecs::TransformManager& transforms
			= data.scene->GetManagers().GetTransformManager();
		const ::Ecs::TransformManager::Instance instance = transforms.GetInstance(data.entity);
		if (instance != 0) {
			world = transforms.GetWorldMatrix(instance);
		}
		const auto toWorld = [&world](const Eigen::Vector3f& p) {
			const Maths::FVector3 w = Maths::FMatrix4::MulPoint(
				world, Maths::FVector3{ p.x(), p.y(), p.z() });
			return Eigen::Vector3f(w.x, w.y, w.z);
		};
		const auto transform = [&toWorld](
			const std::vector<Eigen::Vector3f>& p_input)
		{
			std::vector<Eigen::Vector3f> output;
			output.reserve(p_input.size());
			for (const Eigen::Vector3f& p : p_input) {
				output.push_back(toWorld(p));
			}
			return output;
		};

		auto& renderer = ImRenderer::instance();
		const auto drawSet = [&](const std::vector<Eigen::Vector3f>& p_triangles,
			const std::vector<Eigen::Vector3f>& p_lines,
			const std::vector<Eigen::Vector3f>& p_points,
			const Eigen::Vector4<uint8_t>& p_faceColor,
			const Eigen::Vector4<uint8_t>& p_lineColor)
		{
			if (!p_triangles.empty()) {
				renderer.drawTriangleList(transform(p_triangles), 1.0f, p_faceColor);
			}
			if (!p_lines.empty()) {
				renderer.drawLineList(transform(p_lines), 4.0f, p_lineColor);
			}
			if (!p_points.empty()) {
				renderer.drawPointList(transform(p_points), 14.0f, p_lineColor);
			}
		};

		// All erroneous shapes share the amber base colour. The selected item is drawn
		// again on top in red with identical width/size/alpha: only its colour differs.
		drawSet(allTriangles, allLines, allPoints,
			Eigen::Vector4<uint8_t>(255, 171, 40, 90),
			Eigen::Vector4<uint8_t>(255, 171, 40, 255));
		drawSet(selectedTriangles, selectedLines, selectedPoints,
			Eigen::Vector4<uint8_t>(255, 48, 64, 90),
			Eigen::Vector4<uint8_t>(255, 48, 64, 255));
	}
}
