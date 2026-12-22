#include "editor/Toolbar/meshToolbar.h"

#include "editor/Toolbar/RibbonGroup.h"
#include "editor/Language.h"
#include "editor/Command/command.h"
#include "editor/UI/TaskPanel/MeshTaskDialog.h"
#include "editor/UI/TaskPanel/TaskViewWidget.h"
#include "core/SelectionManager.h"
#include "core/ViewTool.h"
#include "core/component/TopoShapeView.h"
#include "feature/Feature.h"
#include "feature/FeatureBody.h"
#include "feature/FeatureOps.h"
#include "renderer/SceneView.h"
#include "Core/Global/ServiceLocator.h"

#include <Bnd_Box.hxx>
#include <BRepBndLib.hxx>
#include <BRep_Builder.hxx>
#include <TopoDS_Compound.hxx>
#include <TopoDS_Shape.hxx>

#include <Ecs/EntityInfoOps.h>
#include <Ecs/Scene.h>

#include <QMessageBox>

#include <cmath>
#include <cstddef>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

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

		bool ParseIndexAfterPrefix(const std::string& p_name, const char* p_prefix, int& p_index)
		{
			const std::string prefix(p_prefix);
			if (p_name.size() <= prefix.size() || p_name.compare(0, prefix.size(), prefix) != 0) {
				return false;
			}
			const std::string suffix = p_name.substr(prefix.size());
			try {
				std::size_t consumed = 0;
				const int index = std::stoi(suffix, &consumed);
				if (consumed != suffix.size() || index < 0) {
					return false;
				}
				p_index = index;
				return true;
			}
			catch (...) {
				return false;
			}
		}

		/** Resolves "Face_3" / "Edge_2" / "Solid_0" against the owning feature's WORLD shape
		 * (the same transform the viewport shows). Falls back to the shape reader's direct
		 * CTopoShape row for entities that have no feature. */
		TopoDS_Shape ResolveSubShape(
			::Ecs::Scene& p_scene,
			::Ecs::Entity p_entity,
			TopAbs_ShapeEnum p_type,
			int p_index)
		{
			Feature* feature = nullptr;
			std::string reference;
			if (ViewTool::GetEntityBasedFeature(p_entity, feature, reference) && feature != nullptr) {
				const Part::TopoShape world = feature->getWorldTopoShape();
				const Part::TopoShape sub = world.getSubTopoShape(p_type, p_index + 1);
				if (!sub.isNull()) {
					return sub.getShape();
				}
			}
			for (::Ecs::Entity cur = p_entity; !cur.isNull(); cur = ::Ecs::ParentOf(p_scene, cur)) {
				auto* handle = MOON::TopoShapeHandleOf(p_scene, cur);
				if (handle == nullptr) {
					continue;
				}
				Part::TopoShape sub;
				if (p_type == TopAbs_FACE) {
					sub = handle->GetTopoFace(p_index);
				}
				else if (p_type == TopAbs_EDGE) {
					sub = handle->GetTopoEdge(p_index);
				}
				else if (p_type == TopAbs_SOLID) {
					sub = handle->GetTopoShape().getSubTopoShape(TopAbs_SOLID, p_index + 1);
				}
				if (!sub.isNull()) {
					return sub.getShape();
				}
			}
			return {};
		}

		/** A selected feature row, body row or Solid_k topology group stands for a whole solid;
		 * its feature shape is already in world coordinates. */
		TopoDS_Shape ResolveWholeSolid(
			::Ecs::Scene& p_scene,
			::Ecs::Entity p_entity,
			const std::string& p_name)
		{
			if (Feature* feature = FeatureOps::FeatureOfEntity(p_entity)) {
				const Part::TopoShape world = feature->getWorldTopoShape();
				if (!world.isNull()) {
					return world.getShape();
				}
			}
			if (FeatureBody* body = FeatureBody::OfEntity(p_entity)) {
				const std::vector<Feature*>& features = body->getFeatures();
				if (!features.empty()) {
					const Part::TopoShape world = features.back()->getWorldTopoShape();
					if (!world.isNull()) {
						return world.getShape();
					}
				}
			}
			int index = 0;
			if (ParseIndexAfterPrefix(p_name, "Solid_", index)) {
				return ResolveSubShape(p_scene, p_entity, TopAbs_SOLID, index);
			}
			return {};
		}

		/** Maps one selected entity to a shape the requested command can mesh. Higher-dimensional
		 * selections are allowed to feed lower-dimensional commands: a solid yields its boundary
		 * faces / edges, and a face yields its boundary edges (Gmsh meshes the boundary curves of
		 * an imported face for generate(1)). */
		bool ExtractShapeForCommand(
			::Ecs::Scene& p_scene,
			::Ecs::Entity p_entity,
			EMeshTaskKind p_kind,
			TopoDS_Shape& p_out)
		{
			const std::string name = ::Ecs::NameOf(p_scene, p_entity);
			int index = 0;
			if (ParseIndexAfterPrefix(name, "Face_", index)) {
				if (p_kind == EMeshTaskKind::Volume) {
					return false;
				}
				p_out = ResolveSubShape(p_scene, p_entity, TopAbs_FACE, index);
				return !p_out.IsNull();
			}
			if (ParseIndexAfterPrefix(name, "Edge_", index)) {
				if (p_kind != EMeshTaskKind::Curve) {
					return false;
				}
				p_out = ResolveSubShape(p_scene, p_entity, TopAbs_EDGE, index);
				return !p_out.IsNull();
			}
			if (ParseIndexAfterPrefix(name, "Solid_", index)) {
				p_out = ResolveSubShape(p_scene, p_entity, TopAbs_SOLID, index);
				return !p_out.IsNull();
			}
			p_out = ResolveWholeSolid(p_scene, p_entity, name);
			return !p_out.IsNull();
		}

		TopoDS_Shape CombineShapes(const std::vector<TopoDS_Shape>& p_shapes)
		{
			if (p_shapes.size() == 1) {
				return p_shapes.front();
			}
			TopoDS_Compound compound;
			BRep_Builder builder;
			builder.MakeCompound(compound);
			for (const TopoDS_Shape& shape : p_shapes) {
				builder.Add(compound, shape);
			}
			return compound;
		}

		/** The bounding-box diagonal is the unit the task panel derives its default element
		 * size (diagonal / 16) and its slider ranges from. */
		double BoundingDiagonal(const TopoDS_Shape& p_shape)
		{
			Bnd_Box box;
			BRepBndLib::Add(p_shape, box);
			if (box.IsVoid()) {
				return 0.0;
			}
			double xmin = 0.0, ymin = 0.0, zmin = 0.0;
			double xmax = 0.0, ymax = 0.0, zmax = 0.0;
			box.Get(xmin, ymin, zmin, xmax, ymax, zmax);
			const double dx = xmax - xmin;
			const double dy = ymax - ymin;
			const double dz = zmax - zmin;
			return std::sqrt(dx * dx + dy * dy + dz * dz);
		}

		QString MeshTitle()
		{
			return Language::Pick(QStringLiteral("网格"), QStringLiteral("Mesh"));
		}

		void ShowWarning(QWidget* p_owner, const QString& p_message)
		{
			QMessageBox::warning(p_owner, MeshTitle(), p_message);
		}

		QString MissingSelectionMessage(EMeshTaskKind p_kind)
		{
			switch (p_kind) {
			case EMeshTaskKind::Volume:
				return Language::Pick(
					QStringLiteral("请先选择实体（solid）。"),
					QStringLiteral("Select a solid first."));
			case EMeshTaskKind::Surface:
				return Language::Pick(
					QStringLiteral("请先选择面，或选择实体后生成其全部面的网格。"),
					QStringLiteral("Select a face, or select a solid to mesh all of its faces."));
			default:
				return Language::Pick(
					QStringLiteral("请先选择边，或选择面/实体后生成其边界线的网格。"),
					QStringLiteral("Select an edge, or select a face/solid to mesh its boundary edges."));
			}
		}

		class MeshCommand final : public Command
		{
		public:
			MeshCommand(QObject* p_parent, EMeshTaskKind p_kind)
				: Command(p_parent), m_kind(p_kind)
			{
				setAction(new QAction(this));
			}

			void execute() override
			{
				QWidget* owner = qobject_cast<QWidget*>(parent());
				::Ecs::Scene* scene = CurrentScene();
				if (scene == nullptr) {
					ShowWarning(owner, Language::Pick(
						QStringLiteral("当前没有可用的场景。"),
						QStringLiteral("There is no active scene.")));
					return;
				}

				std::vector<TopoDS_Shape> shapes;
				for (const SelectID& id : SelectionManager::instance().getSelect()) {
					if (id.entity.isNull() || !scene->HasEntity(id.entity)) {
						continue;
					}
					TopoDS_Shape shape;
					if (ExtractShapeForCommand(*scene, id.entity, m_kind, shape)) {
						shapes.push_back(std::move(shape));
					}
				}
				if (shapes.empty()) {
					ShowWarning(owner, MissingSelectionMessage(m_kind));
					return;
				}

				const TopoDS_Shape input = CombineShapes(shapes);
				const double diagonal = BoundingDiagonal(input);
				if (!(diagonal > 0.0) || !std::isfinite(diagonal)) {
					ShowWarning(owner, Language::Pick(
						QStringLiteral("无法确定网格尺寸：几何的包围盒为空。"),
						QStringLiteral("Cannot choose a mesh size: the geometry has an empty bounding box.")));
					return;
				}

				auto& task = GetService(TaskViewWidget);
				if (task.hasTask()) {
					ShowWarning(owner, Language::Pick(
						QStringLiteral("请先完成或取消当前的任务面板。"),
						QStringLiteral("Finish or cancel the current task panel first.")));
					return;
				}

				MeshTaskRequest request;
				request.kind = m_kind;
				request.input = input;
				request.targetCount = static_cast<int>(shapes.size());
				request.boundingDiagonal = diagonal;
				task.setTaskDialog(new MeshTaskDialog(std::move(request)));
			}

		private:
			EMeshTaskKind m_kind;
		};
	}

	class MeshToolbar::MeshToolbarInternal
	{
	public:
		explicit MeshToolbarInternal(MeshToolbar* p_toolbar) : self(p_toolbar)
		{
			setup();
		}

		void setup()
		{
			volumeCommand = new MeshCommand(self, EMeshTaskKind::Volume);
			volumeCommand->setIcon(QStringLiteral(":/widgets/icons/model32/Mesh_Volume.svg"));
			surfaceCommand = new MeshCommand(self, EMeshTaskKind::Surface);
			surfaceCommand->setIcon(QStringLiteral(":/widgets/icons/model32/Mesh_Surface.svg"));
			curveCommand = new MeshCommand(self, EMeshTaskKind::Curve);
			curveCommand->setIcon(QStringLiteral(":/widgets/icons/model32/Mesh_Curve.svg"));

			self->setMovable(false);
			self->setFloatable(false);
			self->setIconSize(QSize(22, 22));

			auto* group = new RibbonGroup(QStringLiteral("网格划分"), self);
			for (MeshCommand* command : { volumeCommand, surfaceCommand, curveCommand }) {
				group->addAction(command->action());
			}
			group->setGrid(3, 1);
			group->setDrawSeparator(false);
			QAction* groupAction = self->addWidget(group);
			setLabel(groupAction, QStringLiteral("网格划分"), QStringLiteral("Meshing"));

			retranslateUi();
		}

		void setLabel(QAction* p_action, const QString& p_chinese, const QString& p_english)
		{
			Language::SetLabel(p_action, p_chinese, p_english);
		}

		void retranslateUi()
		{
			setLabel(volumeCommand->action(), QStringLiteral("体网格"), QStringLiteral("Volume Mesh"));
			setLabel(surfaceCommand->action(), QStringLiteral("面网格"), QStringLiteral("Surface Mesh"));
			setLabel(curveCommand->action(), QStringLiteral("线网格"), QStringLiteral("Line Mesh"));
		}

	private:
		MeshToolbar* self = nullptr;
		MeshCommand* volumeCommand = nullptr;
		MeshCommand* surfaceCommand = nullptr;
		MeshCommand* curveCommand = nullptr;
	};

	MeshToolbar::MeshToolbar(const QString& title, QWidget* parent)
		: QToolBar(title, parent)
	{
		constructor();
	}

	MeshToolbar::MeshToolbar(QWidget* parentObject) : QToolBar(parentObject)
	{
		constructor();
	}

	MeshToolbar::~MeshToolbar()
	{
		if (mInternal != nullptr) {
			delete mInternal;
			mInternal = nullptr;
		}
	}

	void MeshToolbar::constructor()
	{
		mInternal = new MeshToolbarInternal(this);
	}
}
