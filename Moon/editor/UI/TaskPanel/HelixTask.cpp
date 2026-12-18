#include "editor/UI/TaskPanel/HelixTask.h"
#include "core/FeatureEntity.h"

#include "editor/UI/PropertyPanel/Collapsiblegroupboxwidget.h"
#include "feature/FeatureLinks.h"
#include "feature/FeatureOps.h"
#include "feature/Feature.h"
#include "feature/FeatureBody.h"
#include "feature/Feature.h"
#include "Sketcher/SketcherObjManager.h"
#include "core/SelectionManager.h"
#include "core/ViewTool.h"
#include "Core/Global/ServiceLocator.h"
#include "core/component/CTopoShape.h"
#include "core/log.h"
#include "editor/UI/TreeViewPanel/treeViewpanel.h"
#include "Widgets/BoolProperty.h"
#include "Widgets/EnumProperty.h"
#include "Widgets/SliderFloatProperty.h"
#include "renderer/SceneView.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QToolButton>
#include <QVBoxLayout>

#include <string>
#include <vector>

namespace MOON
{
	namespace
	{
		/** The feature an entity of the selection stands for, and the sub-shape reference
		 * it was picked as. A feature picked in the tree (a datum line, say) *is* the
		 * feature - there is no reference - while an edge picked in the viewport is a
		 * leaf below one, which is what ViewTool::GetEntityBasedFeature resolves. */
		FeatureRef FeatureOfSelectedEntity(::Ecs::Entity p_entity, std::string& p_reference)
		{
			p_reference.clear();
			// By entity (feature/FeatureOps.h): a row in the tree or a picked leaf is an entity,
			// and a feature is that entity - not the actor the row happens to be drawn through.
			if (FeatureRef feature = FeatureOps::FeatureOfEntity(p_entity)) {
				return feature;
			}
			FeatureRef feature;
			if (ViewTool::GetEntityBasedFeature(p_entity, feature, p_reference)) {
				return feature;
			}
			return FeatureRef{};
		}
	}

	class HelixTask::Internal
	{
	public:
		Internal(HelixTask* p_self, int p_addSubType, FeatureRef p_feature)
			: self(p_self)
		{
			if (p_feature) {
				helix = FeatureOps::IsType(p_feature, "HelixFeature") ? p_feature : FeatureRef{};
			}
			else {
				helix = FeatureOps::Create("HelixFeature", "Helix", "Helix", p_addSubType);
				isCreatedFeature = true;
				FeatureBody::Active()->setBaseFeatureFor(helix);
				FeatureRef selectedSketch
					= FeatureOps::AsSketch(ViewTool::getSelectedFeature());
				const FeatureRef lastSketch
					= SketcherObjManager::instance().GetLastSketcherFeature();
				MOON::SetProfile(helix,
					selectedSketch ? selectedSketch : lastSketch);
				self->setFeature(helix);
			}
			if (helix == nullptr) {
				return;
			}
			backupMode = FeatureOps::HelixModeOf(helix);
			backupAxisMode = FeatureOps::HelixAxisModeOf(helix);
			backupPitch = FeatureOps::HelixPitch(helix);
			backupHeight = FeatureOps::HelixHeight(helix);
			backupTurns = FeatureOps::HelixTurns(helix);
			backupAngle = FeatureOps::HelixAngle(helix);
			backupGrowth = FeatureOps::HelixGrowth(helix);
			backupLeftHanded = FeatureOps::HelixLeftHanded(helix);
			backupReversed = FeatureOps::HelixReversed(helix);
			backupAxisFeature = FeatureOps::HelixAxisFeature(helix);
			backupReferences = FeatureOps::SubValues(helix);
			backupReferenceNames = FeatureOps::ReferenceNames(helix);
			backupProfile = GetProfile(helix);
		}

		~Internal()
		{
		}

		int modeRow() const
		{
			const std::vector<HelixMode>& modes = HelixModes();
			for (int i = 0; i < static_cast<int>(modes.size()); ++i) {
				if (modes[i] == FeatureOps::HelixModeOf(helix)) {
					return i;
				}
			}
			return 0;
		}

		int axisRow() const
		{
			const std::vector<HelixAxisMode>& modes = HelixAxisModes();
			for (int i = 0; i < static_cast<int>(modes.size()); ++i) {
				if (modes[i] == FeatureOps::HelixAxisModeOf(helix)) {
					return i;
				}
			}
			return 1;  // the vertical sketch axis, the default
		}

		QString profileText() const
		{
			if (GetProfile(helix) == nullptr) {
				return QObject::tr("none - pick the profile sketch");
			}
				return QString::fromStdString(
					FeatureOps::FeatureName(GetProfile(helix)));
		}

		QString axisText() const
		{
			if (FeatureOps::HelixAxisModeOf(helix) != HelixAxisMode::Reference) {
				return QObject::tr("%1, through the origin of the sketch")
					.arg(QString::fromStdString(
						HelixAxisModeLabel(FeatureOps::HelixAxisModeOf(helix))));
			}
			FeatureRef axis = FeatureOps::HelixAxisFeature(helix);
			if (axis == nullptr) {
				return QObject::tr("none picked yet - pick a datum line or an edge");
			}
			return QObject::tr("the picked line: %1")
				.arg(QString::fromStdString(FeatureOps::FeatureName(axis)));
		}

		friend HelixTask;
		HelixTask* self = nullptr;
		FeatureRef helix;
		bool isCreatedFeature = false;
		EnumProperty* modeProperty = nullptr;
		EnumProperty* axisProperty = nullptr;
		QLabel* profileLabel = nullptr;
		QLabel* axisLabel = nullptr;

		HelixMode backupMode = HelixMode::PitchHeightAngle;
		HelixAxisMode backupAxisMode = HelixAxisMode::Vertical;
		double backupPitch = 10.0;
		double backupHeight = 30.0;
		double backupTurns = 3.0;
		double backupAngle = 0.0;
		double backupGrowth = 0.0;
		bool backupLeftHanded = false;
		bool backupReversed = false;
		FeatureRef backupAxisFeature;
		std::vector<std::string> backupReferences;
		std::vector<std::vector<std::string>> backupReferenceNames;
		FeatureRef backupProfile;
	};

	HelixTask::HelixTask(QWidget* parent, int p_addSubType, FeatureRef p_feature)
		: ParamTaskDialog(parent)
		, ShapeHelper(p_feature)
		, mInternal(new Internal(this, p_addSubType, p_feature))
	{
		PropertyComponent* helix = addGroupParam("Helix");
		// The axis comes first, the way it does in FreeCAD's own helix panel: which line
		// the coil winds around is what everything else is measured against.
		mInternal->axisProperty = new EnumProperty("Axis", helix);
		addParam(mInternal->axisProperty);
		mInternal->modeProperty = new EnumProperty("Mode", helix);
		addParam(mInternal->modeProperty);
		// The ranges are wide enough for a bolt-sized helix and for a spring on a large
		// part; the mode decides which of them are the ones being given.
		auto* pitch = new SliderFloatProperty("Pitch", helix, 0.01f, 1000.0f);
		pitch->setStep(0.1f);
		addParam(pitch);
		auto* height = new SliderFloatProperty("Height", helix, 0.0f, 5000.0f);
		height->setStep(0.1f);
		addParam(height);
		auto* turns = new SliderFloatProperty("Turns", helix, 0.01f, 500.0f);
		turns->setStep(0.01f);
		addParam(turns);
		auto* angle = new SliderFloatProperty("Angle", helix, -89.0f, 89.0f);
		angle->setStep(0.5f);
		addParam(angle);
		auto* growth = new SliderFloatProperty("Growth", helix, -1000.0f, 1000.0f);
		growth->setStep(0.1f);
		addParam(growth);
		auto* leftHanded = new BoolProperty("LeftHanded", helix);
		addParam(leftHanded);
		auto* reversed = new BoolProperty("Reversed", helix);
		addParam(reversed);

		if (mInternal->helix != nullptr) {
			// The combo box has to start on what the helix holds: the property only hands
			// out the list of choices, and its editor is built by buildUi().
			mInternal->modeProperty->setInitIndex(mInternal->modeRow());
			mInternal->axisProperty->setInitIndex(mInternal->axisRow());
		}

		buildUi();

		if (mInternal->helix == nullptr) {
			return;
		}
		FeatureRef feature = mInternal->helix;
		pitch->updateWidgetValue(static_cast<float>(FeatureOps::HelixPitch(feature)));
		height->updateWidgetValue(static_cast<float>(FeatureOps::HelixHeight(feature)));
		turns->updateWidgetValue(static_cast<float>(FeatureOps::HelixTurns(feature)));
		angle->updateWidgetValue(static_cast<float>(FeatureOps::HelixAngle(feature)));
		growth->updateWidgetValue(static_cast<float>(FeatureOps::HelixGrowth(feature)));
		leftHanded->updateWidgetValue(FeatureOps::HelixLeftHanded(feature));
		reversed->updateWidgetValue(FeatureOps::HelixReversed(feature));

		// What a helix is made of: the profile, and the axis it winds around.
		auto* references = new QWidget(this);
		auto* referencesLayout = new QVBoxLayout(references);
		referencesLayout->setContentsMargins(0, 0, 0, 0);
		referencesLayout->setSpacing(2);

		auto* profileRow = new QHBoxLayout();
		profileRow->setContentsMargins(0, 0, 0, 0);
		auto* profileButton = new QToolButton(references);
		profileButton->setText(tr("Set Profile from Selection"));
		mInternal->profileLabel = new QLabel(references);
		mInternal->profileLabel->setStyleSheet("color: #c8ccd0;");
		profileRow->addWidget(profileButton);
		profileRow->addWidget(mInternal->profileLabel, 1);
		referencesLayout->addLayout(profileRow);

		auto* axisRow = new QHBoxLayout();
		axisRow->setContentsMargins(0, 0, 0, 0);
		auto* axisButton = new QToolButton(references);
		axisButton->setText(tr("Set Axis from Selection"));
		auto* clearAxisButton = new QToolButton(references);
		clearAxisButton->setText(tr("Clear"));
		axisRow->addWidget(axisButton);
		axisRow->addWidget(clearAxisButton);
		axisRow->addStretch();
		referencesLayout->addLayout(axisRow);

		mInternal->axisLabel = new QLabel(references);
		mInternal->axisLabel->setStyleSheet("color: #c8ccd0;");
		referencesLayout->addWidget(mInternal->axisLabel);
		auto* hint = new QLabel(references);
		hint->setWordWrap(true);
		hint->setStyleSheet("color: #a8a8a8;");
		hint->setText(tr(
			"The profile is the sketch that gets swept; the axis is a datum line or an "
			"edge of the body (pick it and press the button). With no axis the helix "
			"winds around the sketch's own vertical axis, through the origin of the "
			"sketch - an axis lying *in* the profile's plane, which is what the profile "
			"has to wind around."));
		referencesLayout->addWidget(hint);

		const auto groupIndex = groupToIndex.find("Helix");
		if (groupIndex != groupToIndex.end()) {
			m_comps[groupIndex->second].first->addSubWidget(references);
		}

		connect(profileButton, &QToolButton::clicked, this, [this]() {
			applyPickedProfile();
		});
		connect(axisButton, &QToolButton::clicked, this, [this]() {
			applyPickedAxis();
		});
		connect(clearAxisButton, &QToolButton::clicked, this, [this]() {
			clearAxis();
		});

		if (mInternal->isCreatedFeature && !ViewTool::GetLatestSelectedEntity().isNull()
			&& FeatureOps::HelixAxisFeature(feature) == nullptr) {
			// A datum line (or an edge of the body) picked before the panel was opened is
			// the axis, so opening Additive Helix right after picking one needs no second
			// click - and a sketch picked the same way stays the profile.
			FeatureOps::SetHelixAxisMode(feature, HelixAxisMode::Reference);
			applyPickedAxis();
			if (FeatureOps::HelixAxisFeature(feature) == nullptr) {
				// Nothing usable was selected after all: back to the sketch's own axis,
				// which is what the panel shows as its default.
				FeatureOps::SetHelixAxisMode(feature, HelixAxisMode::Vertical);
			}
		}
		refreshReferenceRows();
		updatePreview();
	}

	HelixTask::~HelixTask()
	{
		delete mInternal;
	}

	QVariant HelixTask::getParamValue(const QString& propertyName)
	{
		if (mInternal->helix == nullptr) {
			return QVariant();
		}
		FeatureRef helix = mInternal->helix;
		if (propertyName == "Helix:Axis") {
			QList<QString> labels;
			for (HelixAxisMode axis : HelixAxisModes()) {
				labels.push_back(HelixAxisModeLabel(axis));
			}
			return QVariant::fromValue(labels);
		}
		if (propertyName == "Helix:Mode") {
			QList<QString> labels;
			for (HelixMode mode : HelixModes()) {
				labels.push_back(HelixModeLabel(mode));
			}
			return QVariant::fromValue(labels);
		}
		if (propertyName == "Helix:Pitch") {
			return QVariant::fromValue(static_cast<float>(FeatureOps::HelixPitch(helix)));
		}
		if (propertyName == "Helix:Height") {
			return QVariant::fromValue(static_cast<float>(FeatureOps::HelixHeight(helix)));
		}
		if (propertyName == "Helix:Turns") {
			return QVariant::fromValue(static_cast<float>(FeatureOps::HelixTurns(helix)));
		}
		if (propertyName == "Helix:Angle") {
			return QVariant::fromValue(static_cast<float>(FeatureOps::HelixAngle(helix)));
		}
		if (propertyName == "Helix:Growth") {
			return QVariant::fromValue(static_cast<float>(FeatureOps::HelixGrowth(helix)));
		}
		if (propertyName == "Helix:LeftHanded") {
			return QVariant::fromValue(FeatureOps::HelixLeftHanded(helix));
		}
		if (propertyName == "Helix:Reversed") {
			return QVariant::fromValue(FeatureOps::HelixReversed(helix));
		}
		return QVariant();
	}

	void HelixTask::setParamValue(const QString& propertyName, const QVariant& value)
	{
		if (mInternal->helix == nullptr) {
			return;
		}
		FeatureRef helix = mInternal->helix;
		bool changed = false;
		if (propertyName == "Helix:Axis") {
			const std::vector<HelixAxisMode>& axes = HelixAxisModes();
			const int row = value.toInt();
			if (row >= 0 && row < static_cast<int>(axes.size())) {
				FeatureOps::SetHelixAxisMode(helix, axes[row]);
				changed = true;
			}
		}
		else
		if (propertyName == "Helix:Mode") {
			const std::vector<HelixMode>& modes = HelixModes();
			const int row = value.toInt();
			if (row >= 0 && row < static_cast<int>(modes.size())) {
				FeatureOps::SetHelixMode(helix, modes[row]);
				changed = true;
			}
		}
		else if (propertyName == "Helix:Pitch") {
			FeatureOps::SetHelixPitch(helix, value.toFloat());
			changed = true;
		}
		else if (propertyName == "Helix:Height") {
			FeatureOps::SetHelixHeight(helix, value.toFloat());
			changed = true;
		}
		else if (propertyName == "Helix:Turns") {
			FeatureOps::SetHelixTurns(helix, value.toFloat());
			changed = true;
		}
		else if (propertyName == "Helix:Angle") {
			FeatureOps::SetHelixAngle(helix, value.toFloat());
			changed = true;
		}
		else if (propertyName == "Helix:Growth") {
			FeatureOps::SetHelixGrowth(helix, value.toFloat());
			changed = true;
		}
		else if (propertyName == "Helix:LeftHanded") {
			FeatureOps::SetHelixLeftHanded(helix, value.toBool());
			changed = true;
		}
		else if (propertyName == "Helix:Reversed") {
			FeatureOps::SetHelixReversed(helix, value.toBool());
			changed = true;
		}
		if (changed && hasInitUi) {
			updatePreview();
		}
	}

	void HelixTask::clickOk()
	{
		generateFinalShape();
	}

	void HelixTask::clickApply()
	{
		// Apply keeps the preview alive so the same task can be fine-tuned.
	}

	void HelixTask::clickCancel()
	{
		clearPreviewShape();
		if (mInternal->helix == nullptr) {
			return;
		}
		if (mInternal->isCreatedFeature) {
			// The feature model is owned by the backend FeatureStore; Destroy sends the
			// DestroyFeature command after detaching the scene/body rows.
			FeatureEntity::Destroy(mInternal->helix);
			mInternal->helix = nullptr;
			setFeature(nullptr);
			return;
		}
		// An existing helix goes back to what it was when the panel opened.
		FeatureRef helix = mInternal->helix;
		FeatureOps::SetHelixMode(helix, mInternal->backupMode);
		FeatureOps::SetHelixAxisMode(helix, mInternal->backupAxisMode);
		FeatureOps::SetHelixPitch(helix, mInternal->backupPitch);
		FeatureOps::SetHelixHeight(helix, mInternal->backupHeight);
		FeatureOps::SetHelixTurns(helix, mInternal->backupTurns);
		FeatureOps::SetHelixAngle(helix, mInternal->backupAngle);
		FeatureOps::SetHelixGrowth(helix, mInternal->backupGrowth);
		FeatureOps::SetHelixLeftHanded(helix, mInternal->backupLeftHanded);
		FeatureOps::SetHelixReversed(helix, mInternal->backupReversed);
		FeatureOps::SetHelixAxisFeature(helix, mInternal->backupAxisFeature);
		FeatureOps::SetSubValues(helix, mInternal->backupReferences);
		FeatureOps::SetReferenceNames(helix, mInternal->backupReferenceNames);
		FeatureOps::SetProfile(helix, mInternal->backupProfile);
		FeatureOps::ExecuteAsync(helix);
		FeatureOps::RefreshShapeDisplay(helix);
	}

	void HelixTask::onSelectEdge(const PickReference& p_edge)
	{
		(void)p_edge;
		// An edge of the body is the axis the helix winds around.
		applyPickedAxis();
	}

	void HelixTask::onSelectFace(const PickReference& p_face)
	{
		(void)p_face;
		CORE_INFO(
			"[Helix] {0}: the profile comes from a sketch; select the profile sketch in "
			"the tree and press 'Set Profile from Selection'",
			mInternal->helix != nullptr ? FeatureOps::FeatureName(mInternal->helix) : "Helix");
	}

	void HelixTask::applyPickedProfile()
	{
		if (mInternal->helix == nullptr) {
			return;
		}
		FeatureRef sketch
			= FeatureOps::AsSketch(ViewTool::getSelectedFeature());
		if (!sketch) {
			CORE_WARN(
				"[Helix] {0}: select the profile sketch in the tree first",
				FeatureOps::FeatureName(mInternal->helix));
			return;
		}
		MOON::SetProfile(mInternal->helix, sketch);
		refreshReferenceRows();
		updatePreview();
	}

	void HelixTask::applyPickedAxis()
	{
		if (mInternal->helix == nullptr) {
			return;
		}
		FeatureRef helix = mInternal->helix;
		if (FeatureOps::HelixAxisModeOf(helix) != HelixAxisMode::Reference) {
			// Only this choice looks at a picked line (see HelixFeature::resolveAxis):
			// saying so is better than taking the pick and quietly not using it.
			CORE_WARN(
				"[Helix] {0}: the axis is '{1}' - choose 'Pick a reference (datum line or "
				"edge)' in Axis first, or the picked line is ignored",
				FeatureOps::FeatureName(helix),
				HelixAxisModeLabel(FeatureOps::HelixAxisModeOf(helix)));
			return;
		}
		Ecs::Scene* scene = GetSceneView.GetScene();
		if (scene == nullptr) {
			return;
		}
		FeatureRef axis;
		std::string reference;
		for (const SelectID& id : SelectionManager::instance().getSelect()) {
			if (!scene->HasEntity(id.entity)) {
				continue;
			}
			std::string picked;
			FeatureRef feature = FeatureOfSelectedEntity(id.entity, picked);
			if (!feature || feature == mInternal->helix
				|| feature == GetProfile(helix)) {
				continue;
			}
			axis = feature;
			// A pick of an edge keeps the reference it was picked as, so the axis is
			// read again on every recompute; a pick of a whole object (a datum line)
			// needs none.
			if (picked.rfind("Edge_", 0) == 0) {
				reference = picked;
			}
			break;
		}
		if (!axis) {
			CORE_WARN(
				"[Helix] {0}: select the axis first - a datum line, or an edge of the "
				"body",
				FeatureOps::FeatureName(helix));
			return;
		}
		FeatureOps::SetHelixAxisFeature(helix, axis);
		FeatureOps::SetSubValues(helix, reference.empty() ? std::vector<std::string>()
		                                     : std::vector<std::string>{ reference });
		FeatureOps::SetReferenceNames(helix, std::vector<std::vector<std::string>>(
			reference.empty() ? 0 : 1));
		refreshReferenceRows();
		updatePreview();
	}

	void HelixTask::clearAxis()
	{
		if (mInternal->helix == nullptr) {
			return;
		}
		FeatureOps::SetHelixAxisFeature(mInternal->helix, nullptr);
		// With the picked line gone the axis is one of the sketch's own again: clearing
		// leaves the helix on the in-plane one rather than on a reference that is not
		// there any more.
		FeatureOps::SetHelixAxisMode(mInternal->helix, HelixAxisMode::Vertical);
		FeatureOps::SetSubValues(mInternal->helix, {});
		FeatureOps::SetReferenceNames(mInternal->helix, {});
		refreshReferenceRows();
		updatePreview();
	}

	void HelixTask::refreshReferenceRows()
	{
		if (mInternal->helix == nullptr) {
			return;
		}
		if (mInternal->profileLabel != nullptr) {
			mInternal->profileLabel->setText(
				tr("Profile: %1").arg(mInternal->profileText()));
		}
		if (mInternal->axisLabel != nullptr) {
			mInternal->axisLabel->setText(tr("Axis: %1").arg(mInternal->axisText()));
		}
	}

	void HelixTask::updatePreview()
	{
		if (mInternal->helix == nullptr) {
			return;
		}
		previewShape();
	}
}
