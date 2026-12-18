#include "editor/UI/TaskPanel/DatumLineTask.h"
#include "Widgets/SliderFloatProperty.h"
#include "Widgets/FVec3Property.h"
#include "feature/Feature.h"
#include "feature/DatumLineFeature.h"
#include "feature/FeatureOps.h"
#include "feature/FeatureType.h"
#include "core/FeatureEntity.h"
#include "core/component/CTopoShape.h"
#include "core/component/TopoShapePresentation.h"
#include "TopoShape.h"
#include "core/ViewTool.h"
#include "core/log.h"
#include "renderer/SceneView.h"
#include "editor/UI/TreeViewPanel/treesync.h"
#include <Core/Engine.h>
#include <Core/Global/ServiceLocator.h>
#include <Core/SceneSystem/SceneUtils.h>
#include "renderer/Context.h"
#include <Maths/FVector3.h>

namespace MOON
{
	class DatumLineTask::Internal
	{
	public:
		Internal(DatumLineTask* s, FeatureRef feature) : self(s)
		{
			if (feature) {
				line = FeatureOps::IsType(feature, "DatumLineFeature") ? feature : FeatureRef{};
			}
			else {
				line = FeatureOps::Create(
					"DatumLineFeature", "DatumLine", "DatumLine", 0);
				isCreatedFeature = true;
			}

			if (line) {
				// Remember the committed values so Cancel can restore an
				// already-existing datum line that was edited in this task.
				backupOrigin = FeatureOps::DatumLineOrigin(line);
				backupDirection = FeatureOps::DatumLineDirection(line);
				backupLength = FeatureOps::DatumLineLength(line);
			}
		}
		~Internal()
		{
		}

	private:
		friend DatumLineTask;
		DatumLineTask* self = nullptr;
		FeatureRef line;
		Maths::FVector3 backupOrigin;
		Maths::FVector3 backupDirection;
		float backupLength = 0.0f;
		bool isCreatedFeature = false;
	};

	DatumLineTask::DatumLineTask(QWidget* parent, FeatureRef feature)
		: ParamTaskDialog(parent), mInternal(new Internal(this, feature))
	{
		PropertyComponent* p = addGroupParam("Datum Line");
		FVec3Property* origin = new FVec3Property("Origin", p);
		addParam(origin);
		FVec3Property* direction = new FVec3Property("Direction", p);
		addParam(direction);
		SliderFloatProperty* length = new SliderFloatProperty("Length", p);
		length->setMinMax(0.1f, 1000.0f);
		length->setStep(0.1f);
		addParam(length);

		buildUi();
		updatePreview();
	}

	DatumLineTask::~DatumLineTask()
	{
		clearPreview();
		delete mInternal;
	}

	QVariant DatumLineTask::getParamValue(const QString& propertyName)
	{
		if (!mInternal->line) {
			return QVariant();
		}
		if (propertyName == "Datum Line:Origin") {
			return QVariant::fromValue(FeatureOps::DatumLineOrigin(mInternal->line));
		}
		if (propertyName == "Datum Line:Direction") {
			return QVariant::fromValue(FeatureOps::DatumLineDirection(mInternal->line));
		}
		if (propertyName == "Datum Line:Length") {
			return QVariant::fromValue(FeatureOps::DatumLineLength(mInternal->line));
		}
		return QVariant();
	}

	void DatumLineTask::setParamValue(const QString& propertyName, const QVariant& value)
	{
		if (!mInternal->line) {
			return;
		}
		bool needsPreview = false;
		if (propertyName == "Datum Line:Origin") {
			FeatureOps::SetDatumLineOrigin(
				mInternal->line, value.value<Maths::FVector3>());
			needsPreview = true;
		}
		else if (propertyName == "Datum Line:Direction") {
			FeatureOps::SetDatumLineDirection(
				mInternal->line, value.value<Maths::FVector3>());
			needsPreview = true;
		}
		else if (propertyName == "Datum Line:Length") {
			FeatureOps::SetDatumLineLength(mInternal->line, value.toFloat());
			needsPreview = true;
		}

		if (needsPreview && hasInitUi) {
			updatePreview();
		}
	}

	void DatumLineTask::updatePreview()
	{
		if (!mInternal->line) {
			return;
		}
		auto& view = GetService(Editor::Panels::SceneView);
		auto scene = view.GetScene();
		Core::Engine& engine = GetService(Editor::Core::Context).engine;
		// The preview is an entity drawn through a topology shape: the shape is the context's,
		// keyed by entity (stage C of docs/FeatureRebuild.md).
		::Ecs::Entity preview = scene->FindEntityByName("DatumLinePreview");
		if (preview.isNull()) {
			preview = engine.CreateEntity("DatumLinePreview", "TopoShape");
			scene->AddEntity(preview);
		}
		auto* topoComp = MOON::TopoShapePresentation::Instance().Ensure(
			engine, *scene, preview, "DatumLinePreview");
		if (topoComp == nullptr) {
			CORE_ERROR("[DatumLine] the preview shape could not be made");
			return;
		}
		// One-way: recompute the datum line on the geometry FIFO; its preview shape is
		// delivered to this entity asynchronously and its tessellation is a command too.
		FeatureEntity::PreviewFeature(mInternal->line, preview);
	}

	void DatumLineTask::clearPreview()
	{
		auto& view = GetService(Editor::Panels::SceneView);
		auto scene = view.GetScene();
		// By entity: the preview is an entity, and RemoveEntity takes its rows (and the shape,
		// through the scene's removed hook) with it.
		::Ecs::Entity const preview = scene->FindEntityByName("DatumLinePreview");
		if (!preview.isNull()) {
			GetTreeViewSync.Remove(preview);
			Core::SceneSystem::DestroyEntityTree(
				GetService(Editor::Core::Context).engine, *scene, preview);
		}
	}

	void DatumLineTask::clickOk()
	{
		if (!mInternal->line) {
			return;
		}
		FeatureOps::ExecuteAndMakeDoneAsync(mInternal->line);
		clearPreview();
	}

	void DatumLineTask::clickApply()
	{
		// Apply keeps the preview alive so the same task can be fine-tuned.
	}

	void DatumLineTask::clickCancel()
	{
		clearPreview();
		if (mInternal->isCreatedFeature) {
			FeatureEntity::Destroy(mInternal->line);
			mInternal->line = nullptr;
		}
		else if (mInternal->line) {
			// Restore the values the feature had when the task was opened.
			FeatureOps::SetDatumLineOrigin(mInternal->line, mInternal->backupOrigin);
			FeatureOps::SetDatumLineDirection(mInternal->line, mInternal->backupDirection);
			FeatureOps::SetDatumLineLength(mInternal->line, mInternal->backupLength);
			FeatureOps::ExecuteAsync(mInternal->line);
			FeatureOps::RefreshShapeDisplay(mInternal->line);
		}
	}
}
