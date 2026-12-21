#include "editor/UI/TaskPanel/MeshTaskDialog.h"

#include "editor/Language.h"
#include "core/log.h"
#include "toolInterface/GeneratedMeshPresentation.h"
#include "GmshMesher.h"
#include "renderer/Context.h"
#include "renderer/SceneView.h"
#include "Core/Engine.h"
#include "Core/Global/ServiceLocator.h"
#include "Ecs/Scene.h"
#include "Widgets/BoolProperty.h"
#include "Widgets/EnumProperty.h"
#include "Widgets/SliderFloatProperty.h"
#include "Widgets/SliderIntProperty.h"

#include <QApplication>
#include <QCursor>
#include <QLabel>
#include <QMessageBox>
#include <QStringList>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <string>
#include <utility>

namespace MOON
{
	namespace
	{
		constexpr int kAlgorithm2DValues[] = { 1, 2, 5, 6 };
		constexpr int kAlgorithm3DValues[] = { 1, 10 };

		QList<QString> Algorithm2DOptions()
		{
			return { QStringLiteral("MeshAdapt"), QStringLiteral("Automatic"),
				QStringLiteral("Delaunay"), QStringLiteral("Frontal-Delaunay") };
		}

		QList<QString> Algorithm3DOptions()
		{
			return { QStringLiteral("Delaunay"), QStringLiteral("HXT") };
		}

		QString MeshTitle()
		{
			return Language::Pick(QStringLiteral("网格"), QStringLiteral("Mesh"));
		}

		void ShowWarning(QWidget* p_owner, const QString& p_message)
		{
			QMessageBox::warning(p_owner, MeshTitle(), p_message);
		}

		class WaitCursor
		{
		public:
			WaitCursor()
			{
				QApplication::setOverrideCursor(Qt::WaitCursor);
			}
			~WaitCursor()
			{
				QApplication::restoreOverrideCursor();
			}
			WaitCursor(const WaitCursor&) = delete;
			WaitCursor& operator=(const WaitCursor&) = delete;
		};

		std::string MeshBaseName(EMeshTaskKind p_kind)
		{
			switch (p_kind) {
			case EMeshTaskKind::Volume:
				return Language::Pick(
					QStringLiteral("体网格"), QStringLiteral("Volume Mesh")).toStdString();
			case EMeshTaskKind::Surface:
				return Language::Pick(
					QStringLiteral("面网格"), QStringLiteral("Surface Mesh")).toStdString();
			default:
				return Language::Pick(
					QStringLiteral("线网格"), QStringLiteral("Line Mesh")).toStdString();
			}
		}

		QString MeshKindLabel(EMeshTaskKind p_kind)
		{
			switch (p_kind) {
			case EMeshTaskKind::Volume:
				return Language::Pick(QStringLiteral("体网格"), QStringLiteral("Volume Mesh"));
			case EMeshTaskKind::Surface:
				return Language::Pick(QStringLiteral("面网格"), QStringLiteral("Surface Mesh"));
			default:
				return Language::Pick(QStringLiteral("线网格"), QStringLiteral("Line Mesh"));
			}
		}

		/** "体网格 1", "体网格 2"... against the scene's current names. */
		std::string UniqueMeshName(::Ecs::Scene& p_scene, const std::string& p_base)
		{
			for (int i = 1; ; ++i) {
				const std::string name = p_base + " " + std::to_string(i);
				if (p_scene.FindEntityByName(name).isNull()) {
					return name;
				}
			}
		}
	}

	class MeshTaskDialog::Internal
	{
	public:
		explicit Internal(MeshTaskRequest p_request)
			: kind(p_request.kind)
			, input(std::move(p_request.input))
			, targetCount(p_request.targetCount)
			, diagonal(p_request.boundingDiagonal)
		{
			// About 16 elements along the bounding-box diagonal is the previous command default.
			maxElementSize = diagonal / 16.0;
			minElementSize = 0.0;
		}

		EMeshTaskKind kind = EMeshTaskKind::Volume;
		TopoDS_Shape input;
		int targetCount = 0;
		double diagonal = 0.0;

		double maxElementSize = 0.0;
		double minElementSize = 0.0;
		int curvatureElementsPerCircle = 12;
		int orderIndex = 0;          // 0 = linear, 1 = quadratic
		int algorithm2DIndex = 3;    // Frontal-Delaunay
		int algorithm3DIndex = 0;    // Delaunay
		bool optimize = true;
		int smoothingSteps = 1;
		bool verbose = false;
	};

	MeshTaskDialog::MeshTaskDialog(MeshTaskRequest p_request, QWidget* p_parent)
		: ParamTaskDialog(p_parent)
		, mInternal(new Internal(std::move(p_request)))
	{
		auto* info = new QLabel(this);
		info->setWordWrap(true);
		const QString kind = MeshKindLabel(mInternal->kind);
		Language::SetText(info,
			QStringLiteral("网格类型：%1   目标：%2 个\n最大单元尺寸默认取包围盒对角线 / 16，可在下方调整。")
				.arg(kind).arg(mInternal->targetCount),
			QStringLiteral("Mesh type: %1   Targets: %2\nMaximum size defaults to the bounding-box diagonal / 16; adjust below.")
				.arg(kind).arg(mInternal->targetCount));
		mainLayout()->addWidget(info);

		const double diagonal = std::max(mInternal->diagonal, 1.0e-6);
		const double maxLow = std::max(diagonal / 1000.0, 1.0e-9);
		const double maxHigh = std::max(diagonal * 2.0, maxLow * 10.0);
		const double minHigh = std::max(diagonal * 0.5, maxLow * 10.0);

		PropertyComponent* sizeGroup = addGroupParam(QStringLiteral("Mesh Size"));
		auto* maxProperty = new SliderFloatProperty(QStringLiteral("Max element size"), sizeGroup,
			static_cast<float>(maxLow), static_cast<float>(maxHigh));
		addParam(maxProperty);
		auto* minProperty = new SliderFloatProperty(QStringLiteral("Min element size"), sizeGroup,
			0.0f, static_cast<float>(minHigh));
		addParam(minProperty);
		auto* curvatureProperty = new SliderIntProperty(QStringLiteral("Curvature elements per circle"), sizeGroup);
		curvatureProperty->setMinMax(0, 64);
		curvatureProperty->setIncrement(1);
		addParam(curvatureProperty);
		auto* orderProperty = new EnumProperty(QStringLiteral("Element order"), sizeGroup);
		orderProperty->setInitIndex(mInternal->orderIndex);
		addParam(orderProperty);

		PropertyComponent* algorithmGroup = addGroupParam(QStringLiteral("Mesh Algorithm"));
		if (mInternal->kind != EMeshTaskKind::Curve) {
			auto* algorithm2D = new EnumProperty(QStringLiteral("2D algorithm"), algorithmGroup);
			algorithm2D->setInitIndex(mInternal->algorithm2DIndex);
			addParam(algorithm2D);
		}
		if (mInternal->kind == EMeshTaskKind::Volume) {
			auto* algorithm3D = new EnumProperty(QStringLiteral("3D algorithm"), algorithmGroup);
			algorithm3D->setInitIndex(mInternal->algorithm3DIndex);
			addParam(algorithm3D);
		}
		auto* optimizeProperty = new BoolProperty(QStringLiteral("Optimize"), algorithmGroup);
		addParam(optimizeProperty);
		auto* smoothingProperty = new SliderIntProperty(QStringLiteral("Smoothing steps"), algorithmGroup);
		smoothingProperty->setMinMax(0, 10);
		smoothingProperty->setIncrement(1);
		addParam(smoothingProperty);
		auto* verboseProperty = new BoolProperty(QStringLiteral("Verbose log"), algorithmGroup);
		addParam(verboseProperty);

		buildUi();
		// setStep() only reaches the editor widget once buildUi() has created it.
		maxProperty->setStep(static_cast<float>(std::max((maxHigh - maxLow) / 200.0, 1.0e-6)));
		minProperty->setStep(static_cast<float>(std::max(minHigh / 200.0, 1.0e-6)));
	}

	MeshTaskDialog::~MeshTaskDialog()
	{
		delete mInternal;
	}

	QVariant MeshTaskDialog::getParamValue(const QString& propertyName)
	{
		if (propertyName == QStringLiteral("Mesh Size:Max element size")) {
			return mInternal->maxElementSize;
		}
		if (propertyName == QStringLiteral("Mesh Size:Min element size")) {
			return mInternal->minElementSize;
		}
		if (propertyName == QStringLiteral("Mesh Size:Curvature elements per circle")) {
			return mInternal->curvatureElementsPerCircle;
		}
		if (propertyName == QStringLiteral("Mesh Size:Element order")) {
			return QVariant::fromValue(QList<QString>{
				QStringLiteral("Linear"), QStringLiteral("Quadratic") });
		}
		if (propertyName == QStringLiteral("Mesh Algorithm:2D algorithm")) {
			return QVariant::fromValue(Algorithm2DOptions());
		}
		if (propertyName == QStringLiteral("Mesh Algorithm:3D algorithm")) {
			return QVariant::fromValue(Algorithm3DOptions());
		}
		if (propertyName == QStringLiteral("Mesh Algorithm:Optimize")) {
			return mInternal->optimize;
		}
		if (propertyName == QStringLiteral("Mesh Algorithm:Smoothing steps")) {
			return mInternal->smoothingSteps;
		}
		if (propertyName == QStringLiteral("Mesh Algorithm:Verbose log")) {
			return mInternal->verbose;
		}
		return QVariant();
	}

	void MeshTaskDialog::setParamValue(const QString& propertyName, const QVariant& value)
	{
		if (propertyName == QStringLiteral("Mesh Size:Max element size")) {
			mInternal->maxElementSize = value.toDouble();
		}
		else if (propertyName == QStringLiteral("Mesh Size:Min element size")) {
			mInternal->minElementSize = value.toDouble();
		}
		else if (propertyName == QStringLiteral("Mesh Size:Curvature elements per circle")) {
			mInternal->curvatureElementsPerCircle = value.toInt();
		}
		else if (propertyName == QStringLiteral("Mesh Size:Element order")) {
			mInternal->orderIndex = std::clamp(value.toInt(), 0, 1);
		}
		else if (propertyName == QStringLiteral("Mesh Algorithm:2D algorithm")) {
			mInternal->algorithm2DIndex = std::clamp(value.toInt(), 0, 3);
		}
		else if (propertyName == QStringLiteral("Mesh Algorithm:3D algorithm")) {
			mInternal->algorithm3DIndex = std::clamp(value.toInt(), 0, 1);
		}
		else if (propertyName == QStringLiteral("Mesh Algorithm:Optimize")) {
			mInternal->optimize = value.toBool();
		}
		else if (propertyName == QStringLiteral("Mesh Algorithm:Smoothing steps")) {
			mInternal->smoothingSteps = value.toInt();
		}
		else if (propertyName == QStringLiteral("Mesh Algorithm:Verbose log")) {
			mInternal->verbose = value.toBool();
		}
	}

	void MeshTaskDialog::clickOk()
	{
		Generate();
	}

	void MeshTaskDialog::clickApply()
	{
		Generate();
	}

	void MeshTaskDialog::clickCancel()
	{
	}

	void MeshTaskDialog::Generate()
	{
		if (!::Core::Global::ServiceLocator::IsProvided<Editor::Panels::SceneView>()) {
			ShowWarning(this, Language::Pick(
				QStringLiteral("当前没有可用的场景。"), QStringLiteral("There is no active scene.")));
			return;
		}
		::Ecs::Scene* scene = GetService(Editor::Panels::SceneView).GetScene();
		if (scene == nullptr) {
			ShowWarning(this, Language::Pick(
				QStringLiteral("当前没有可用的场景。"), QStringLiteral("There is no active scene.")));
			return;
		}

		Mesh::GmshMeshOptions options;
		options.maxElementSize = mInternal->maxElementSize;
		options.minElementSize = mInternal->minElementSize;
		options.curvatureElementsPerCircle = mInternal->curvatureElementsPerCircle;
		options.order = mInternal->orderIndex == 1 ? 2 : 1;
		options.algorithm2D = kAlgorithm2DValues[std::clamp(mInternal->algorithm2DIndex, 0, 3)];
		options.algorithm3D = kAlgorithm3DValues[std::clamp(mInternal->algorithm3DIndex, 0, 1)];
		options.optimize = mInternal->optimize;
		options.smoothingSteps = mInternal->smoothingSteps;
		options.verbose = mInternal->verbose;

		WaitCursor waitCursor;
		const std::string entityName = UniqueMeshName(*scene, MeshBaseName(mInternal->kind));
		::Core::Engine& engine = GetService(Editor::Core::Context).engine;

		if (mInternal->kind == EMeshTaskKind::Volume) {
			const Mesh::GmshMeshResult result =
				Mesh::GmshMesher::GenerateTetrahedral(mInternal->input, options);
			if (!result.success) {
				ShowWarning(this, Language::Pick(
					QStringLiteral("体网格生成失败：\n"), QStringLiteral("Volume meshing failed:\n"))
					+ QString::fromStdString(result.error));
				return;
			}
			const ::Ecs::Entity entity = GeneratedMeshPresentation::CreateVolumeEntity(
				engine, *scene, entityName, result);
			if (entity.isNull()) {
				ShowWarning(this, Language::Pick(
					QStringLiteral("体网格已生成，但创建场景对象失败（材质资源缺失？）。"),
					QStringLiteral("The volume mesh was generated, but its scene entity could not be created (missing material?).")));
				return;
			}
			CORE_INFO("[Mesh] volume '{}': {} nodes, {} tetrahedra (max {}, min {}, order {}, 2D {}, 3D {}, optimize {}, smoothing {})",
				entityName, result.mesh.nodeCount(), result.mesh.tetrahedronCount(),
				options.maxElementSize, options.minElementSize, options.order,
				options.algorithm2D, options.algorithm3D, options.optimize, options.smoothingSteps);
		}
		else if (mInternal->kind == EMeshTaskKind::Surface) {
			const Mesh::GmshSurfaceMeshResult result =
				Mesh::GmshMesher::GenerateSurface(mInternal->input, options);
			if (!result.success) {
				ShowWarning(this, Language::Pick(
					QStringLiteral("面网格生成失败：\n"), QStringLiteral("Surface meshing failed:\n"))
					+ QString::fromStdString(result.error));
				return;
			}
			const ::Ecs::Entity entity = GeneratedMeshPresentation::CreateSurfaceEntity(
				engine, *scene, entityName, result);
			if (entity.isNull()) {
				ShowWarning(this, Language::Pick(
					QStringLiteral("面网格已生成，但创建场景对象失败（材质资源缺失？）。"),
					QStringLiteral("The surface mesh was generated, but its scene entity could not be created (missing material?).")));
				return;
			}
			CORE_INFO("[Mesh] surface '{}': {} nodes, {} triangles (max {}, min {}, order {}, 2D {}, optimize {}, smoothing {})",
				entityName, result.mesh.nodeCount(), result.mesh.triangleCount(),
				options.maxElementSize, options.minElementSize, options.order,
				options.algorithm2D, options.optimize, options.smoothingSteps);
		}
		else {
			const Mesh::GmshCurveMeshResult result =
				Mesh::GmshMesher::GenerateCurve(mInternal->input, options);
			if (!result.success) {
				ShowWarning(this, Language::Pick(
					QStringLiteral("线网格生成失败：\n"), QStringLiteral("Line meshing failed:\n"))
					+ QString::fromStdString(result.error));
				return;
			}
			const ::Ecs::Entity entity = GeneratedMeshPresentation::CreateCurveEntity(
				engine, *scene, entityName, result);
			if (entity.isNull()) {
				ShowWarning(this, Language::Pick(
					QStringLiteral("线网格已生成，但创建场景对象失败（材质资源缺失？）。"),
					QStringLiteral("The line mesh was generated, but its scene entity could not be created (missing material?).")));
				return;
			}
			CORE_INFO("[Mesh] line '{}': {} nodes, {} segments (max {}, min {}, order {}, optimize {}, smoothing {})",
				entityName, result.mesh.nodeCount(), result.mesh.segmentCount(),
				options.maxElementSize, options.minElementSize, options.order,
				options.optimize, options.smoothingSteps);
		}
	}
}
