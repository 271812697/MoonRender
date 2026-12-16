#include "editor/UI/TaskPanel/DatumLineTask.h"
#include "Widgets/SliderFloatProperty.h"
#include "Widgets/FVec3Property.h"
#include "feature/Feature.h"
#include "feature/FeatureData.h"
#include "feature/FeatureOps.h"
#include "feature/FeatureType.h"
#include "core/EcsContext.h"
#include "core/component/CTopoShape.h"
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
	namespace
	{
		/** The parameters of a datum line, read and written where they live.
		 *
		 * The feature has no class of its own any more (feature/FeatureOpsDatumLine.cpp): the
		 * row carries the parameters, and this is what the panel uses instead of the accessors
		 * that used to be on the class. The names and defaults are the ones the class had. */
		struct DatumLineParams
		{
			static FeatureData* Row(Feature* p_feature)
			{
				return p_feature != nullptr ? p_feature->Data() : nullptr;
			}
			static Maths::FVector3 Origin(Feature* f)
			{
				FeatureData* d = Row(f);
				return d != nullptr ? d->Vector("origin", Maths::FVector3(0.0f, 0.0f, 0.0f))
					: Maths::FVector3(0.0f, 0.0f, 0.0f);
			}
			static void SetOrigin(Feature* f, const Maths::FVector3& v)
			{
				if (FeatureData* d = Row(f)) {
					d->SetVector("origin", v);
				}
			}
			static Maths::FVector3 Direction(Feature* f)
			{
				FeatureData* d = Row(f);
				return d != nullptr
					? d->Vector("direction", Maths::FVector3(0.0f, 0.0f, 1.0f))
					: Maths::FVector3(0.0f, 0.0f, 1.0f);
			}
			static void SetDirection(Feature* f, const Maths::FVector3& v)
			{
				if (FeatureData* d = Row(f)) {
					d->SetVector("direction", v);
				}
			}
			static float Length(Feature* f)
			{
				FeatureData* d = Row(f);
				return static_cast<float>(d != nullptr ? d->Number("length", 10.0) : 10.0);
			}
			static void SetLength(Feature* f, float v)
			{
				if (FeatureData* d = Row(f)) {
					d->SetNumber("length", static_cast<double>(v));
				}
			}
		};

		/// True when a feature is a datum line (its type is in its row).
		bool IsDatumLine(Feature* p_feature)
		{
			return p_feature != nullptr && FeatureOps::IsType(*p_feature, "DatumLineFeature");
		}
	}

	class DatumLineTask::Internal
	{
	public:
		Internal(DatumLineTask* s, Feature* feature) : self(s)
		{
			if (feature) {
				line = IsDatumLine(feature) ? feature : nullptr;
			}
			else {
				line = FeatureOps::Create(
					"DatumLineFeature", "DatumLine", "DatumLine", 0);
				isCreatedFeature = true;
			}

			if (line) {
				// Remember the committed values so Cancel can restore an
				// already-existing datum line that was edited in this task.
				backupOrigin = DatumLineParams::Origin(line);
				backupDirection = DatumLineParams::Direction(line);
				backupLength = DatumLineParams::Length(line);
			}
		}
		~Internal()
		{
		}

	private:
		friend DatumLineTask;
		DatumLineTask* self = nullptr;
		Feature* line = nullptr;
		Maths::FVector3 backupOrigin;
		Maths::FVector3 backupDirection;
		float backupLength = 0.0f;
		bool isCreatedFeature = false;
	};

	DatumLineTask::DatumLineTask(QWidget* parent, Feature* feature)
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
			return QVariant::fromValue(DatumLineParams::Origin(mInternal->line));
		}
		if (propertyName == "Datum Line:Direction") {
			return QVariant::fromValue(DatumLineParams::Direction(mInternal->line));
		}
		if (propertyName == "Datum Line:Length") {
			return QVariant::fromValue(DatumLineParams::Length(mInternal->line));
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
			DatumLineParams::SetOrigin(mInternal->line, value.value<Maths::FVector3>());
			needsPreview = true;
		}
		else if (propertyName == "Datum Line:Direction") {
			DatumLineParams::SetDirection(mInternal->line, value.value<Maths::FVector3>());
			needsPreview = true;
		}
		else if (propertyName == "Datum Line:Length") {
			DatumLineParams::SetLength(mInternal->line, value.toFloat());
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
		// Through the operation table (feature/FeatureOps.h): the class that used to build the
		// segment is gone, so a bare execute() would be the Feature3D default and build nothing.
		if (!FeatureOps::Execute(*mInternal->line)) {
			CORE_ERROR("Datum line preview failed");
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
		auto* topoComp = MOON::EcsContext::Instance().EnsureTopoShape(
			engine, *scene, preview, "DatumLinePreview");
		if (topoComp == nullptr) {
			CORE_ERROR("[DatumLine] the preview shape could not be made");
			return;
		}
		Part::TopoShape& topo = topoComp->GetTopoShape();
		topo.setShape(FeatureOps::FeatureShape(*mInternal->line).getShape());
		topoComp->discretizationShape();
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
		FeatureOps::Execute(*mInternal->line);
		mInternal->line->makeDone();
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
			mInternal->line->RemoveFromScene();
			delete mInternal->line;
		}
		else if (mInternal->line) {
			// Restore the values the feature had when the task was opened.
			DatumLineParams::SetOrigin(mInternal->line, mInternal->backupOrigin);
			DatumLineParams::SetDirection(mInternal->line, mInternal->backupDirection);
			DatumLineParams::SetLength(mInternal->line, mInternal->backupLength);
			FeatureOps::Execute(*mInternal->line);
			FeatureOps::RefreshShapeDisplay(*mInternal->line);
		}
	}
}
