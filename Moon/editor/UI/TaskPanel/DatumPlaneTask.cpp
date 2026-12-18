#include "editor/UI/TaskPanel/DatumPlaneTask.h"
#include "core/FeatureEntity.h"

#include "editor/UI/PropertyPanel/Collapsiblegroupboxwidget.h"
#include "feature/Feature.h"
#include "feature/FeatureOps.h"
#include "core/component/CTopoShape.h"
#include "core/ViewTool.h"
#include "core/log.h"
#include "Widgets/BoolProperty.h"
#include "Widgets/EnumProperty.h"
#include "Widgets/FVec3Property.h"
#include "Widgets/SliderFloatProperty.h"

#include <QLabel>
#include <QListWidget>
#include <QToolButton>
#include <QHBoxLayout>
#include <QVBoxLayout>

#include <algorithm>
#include <string>
#include <vector>

namespace MOON
{
	class DatumPlaneTask::Internal
	{
	public:
		Internal(DatumPlaneTask* p_self, FeatureRef p_feature)
			: self(p_self)
		{
			if (p_feature) {
				plane = FeatureOps::IsType(p_feature, "DatumPlaneFeature")
					? p_feature : FeatureRef{};
			}
			else {
				plane = FeatureOps::Create(
					"DatumPlaneFeature", "DatumPlane", "DatumPlane", 0);
				isCreatedFeature = true;
				// A new plane starts on the shape the user has selected, so the
				// panel opens on the body they were working on.
				FeatureRef base;
				std::vector<std::string> references;
				if (ViewTool::getSelectedBasedFeature(base, references) && base != nullptr) {
					FeatureOps::SetBaseFeature(plane, base);
				}
				// The preview and the commit go through the shape helper, so it has
				// to know the feature this panel created.
				self->setFeature(plane);
			}
			if (plane == nullptr) {
				return;
			}

			backupMode = FeatureOps::DatumPlaneMapModeOf(plane);
			backupReferences = FeatureOps::SubValues(plane);
			backupReferenceNames = FeatureOps::ReferenceNames(plane);
			backupOffset = FeatureOps::DatumPlaneOffset(plane);
			backupRotation = FeatureOps::DatumPlaneRotation(plane);
			backupAutomaticSize = FeatureOps::DatumPlaneAutomaticSize(plane);
			backupLength = FeatureOps::DatumPlaneLength(plane);
			backupWidth = FeatureOps::DatumPlaneWidth(plane);
			backupOrigin = FeatureOps::DatumPlaneOrigin(plane);
			backupNormal = FeatureOps::DatumPlaneNormal(plane);
			backupXAxis = FeatureOps::DatumPlaneXAxis(plane);
		}

		~Internal()
		{
		}

		/** The row of the mode in the list the panel shows. */
		int modeRow() const
		{
			const std::vector<DatumPlaneMapMode>& modes
				= DatumPlaneMapModes();
			for (int i = 0; i < static_cast<int>(modes.size()); ++i) {
				if (modes[i] == FeatureOps::DatumPlaneMapModeOf(plane)) {
					return i;
				}
			}
			return 0;
		}

		/** What the current mode expects the user to pick, in one line. */
		QString supportHint() const
		{
			switch (FeatureOps::DatumPlaneMapModeOf(plane)) {
			case DatumPlaneMapMode::Deactivated:
				return QObject::tr("Nothing to pick: the offset places the plane.");
			case DatumPlaneMapMode::ObjectXY:
			case DatumPlaneMapMode::ObjectXZ:
			case DatumPlaneMapMode::ObjectYZ:
				return QObject::tr("Parallel to a global plane, through the body.");
			case DatumPlaneMapMode::FlatFace:
				return QObject::tr("Pick one flat face.");
			case DatumPlaneMapMode::ThreePoints:
				return QObject::tr("Pick three points or vertices (an edge counts as two).");
			case DatumPlaneMapMode::NormalToEdge:
				return QObject::tr("Pick one edge, and a vertex to stand at.");
			}
			return QString();
		}

		friend DatumPlaneTask;
		DatumPlaneTask* self = nullptr;
		FeatureRef plane;
		bool isCreatedFeature = false;
		QListWidget* supportList = nullptr;
		QLabel* supportHintLabel = nullptr;
		EnumProperty* modeProperty = nullptr;

		DatumPlaneMapMode backupMode = DatumPlaneMapMode::ObjectXY;
		std::vector<std::string> backupReferences;
		std::vector<std::vector<std::string>> backupReferenceNames;
		Maths::FVector3 backupOffset{ 0.0f, 0.0f, 0.0f };
		float backupRotation = 0.0f;
		bool backupAutomaticSize = true;
		float backupLength = 40.0f;
		float backupWidth = 40.0f;
		Maths::FVector3 backupOrigin{ 0.0f, 0.0f, 0.0f };
		Maths::FVector3 backupNormal{ 0.0f, 0.0f, 1.0f };
		Maths::FVector3 backupXAxis{ 1.0f, 0.0f, 0.0f };
	};

	DatumPlaneTask::DatumPlaneTask(QWidget* parent, FeatureRef feature)
		: ParamTaskDialog(parent), ShapeHelper(feature), mInternal(new Internal(this, feature))
	{
		// The plane is a reference, so it is drawn transparent and on top of the
		// body instead of hiding it.
		mPreviewOption.isTransparent = false;
		mPreviewOption.isBlend = true;
		mPreviewOption.useDomainColor = false;
		mPreviewOption.r = 0.25f;
		mPreviewOption.g = 0.55f;
		mPreviewOption.b = 1.0f;
		mPreviewOption.a = 0.55f;

		PropertyComponent* attachment = addGroupParam("Attachment");
		mInternal->modeProperty = new EnumProperty("Map Mode", attachment);
		addParam(mInternal->modeProperty);
		if (mInternal->plane != nullptr) {
			// The mode the plane already has is the one the combo box has to start
			// on: the property hands out the list, not the selection, and its editor
			// is built by buildUi() below.
			mInternal->modeProperty->setInitIndex(mInternal->modeRow());
		}

		PropertyComponent* offsetGroup = addGroupParam("Attachment Offset");
		addParam(new FVec3Property("Offset", offsetGroup));
		auto* rotation = new SliderFloatProperty("Rotation", offsetGroup, -180.0f, 180.0f);
		rotation->setStep(0.5f);
		addParam(rotation);

		PropertyComponent* sizeGroup = addGroupParam("Size");
		addParam(new BoolProperty(
			"Automatic Size", sizeGroup, BoolProperty::Style::InviwoRect));
		auto* length = new SliderFloatProperty("Length", sizeGroup, 0.1f, 1000.0f);
		length->setStep(0.1f);
		addParam(length);
		auto* width = new SliderFloatProperty("Width", sizeGroup, 0.1f, 1000.0f);
		width->setStep(0.1f);
		addParam(width);

		buildUi();

		if (mInternal->plane == nullptr) {
			return;
		}

		// The support rows live under the mode inside the attachment group, the way
		// the sketch panel nests its own lists.
		auto* supportRow = new QWidget(this);
		auto* supportLayout = new QVBoxLayout(supportRow);
		supportLayout->setContentsMargins(0, 0, 0, 0);
		supportLayout->setSpacing(2);
		auto* buttons = new QHBoxLayout();
		buttons->setContentsMargins(0, 0, 0, 0);
		auto* addButton = new QToolButton(supportRow);
		addButton->setText(tr("Add from Selection"));
		auto* removeButton = new QToolButton(supportRow);
		removeButton->setText(tr("Remove"));
		buttons->addWidget(addButton);
		buttons->addWidget(removeButton);
		buttons->addStretch();
		supportLayout->addLayout(buttons);
		mInternal->supportList = new QListWidget(supportRow);
		mInternal->supportList->setMinimumHeight(60);
		mInternal->supportList->setStyleSheet(
			"QListWidget { background: transparent; border: none; outline: 0; }"
			"QListWidget::item { height: 20px; padding-left: 2px; }"
			"QListWidget::item:selected { background-color: #7ab2e8; color: white; }"
		);
		supportLayout->addWidget(mInternal->supportList);
		mInternal->supportHintLabel = new QLabel(supportRow);
		mInternal->supportHintLabel->setWordWrap(true);
		mInternal->supportHintLabel->setStyleSheet("color: #a8a8a8;");
		supportLayout->addWidget(mInternal->supportHintLabel);

		const auto groupIndex = groupToIndex.find("Attachment");
		if (groupIndex != groupToIndex.end()) {
			m_comps[groupIndex->second].first->addSubWidget(supportRow);
		}

		connect(addButton, &QToolButton::clicked, this, [this]() {
			applyPickedReference();
		});
		connect(removeButton, &QToolButton::clicked, this, [this]() {
			if (mInternal->plane == nullptr || mInternal->supportList == nullptr) {
				return;
			}
			const int row = mInternal->supportList->currentRow();
			std::vector<std::string> references = FeatureOps::SubValues(mInternal->plane);
			std::vector<std::vector<std::string>> names
				= FeatureOps::ReferenceNames(mInternal->plane);
			if (row < 0 || row >= static_cast<int>(references.size())) {
				return;
			}
			references.erase(references.begin() + row);
			if (row < static_cast<int>(names.size())) {
				names.erase(names.begin() + row);
			}
			FeatureOps::SetSubValues(mInternal->plane, references);
			FeatureOps::SetReferenceNames(mInternal->plane, names);
			refreshSupportList();
			updatePreview();
		});

		refreshSupportList();
		updatePreview();
	}

	DatumPlaneTask::~DatumPlaneTask()
	{
		delete mInternal;
	}

	QVariant DatumPlaneTask::getParamValue(const QString& propertyName)
	{
		if (mInternal->plane == nullptr) {
			return QVariant();
		}
		FeatureRef plane = mInternal->plane;
		if (propertyName == "Attachment:Map Mode") {
			QList<QString> labels;
			for (DatumPlaneMapMode mode : DatumPlaneMapModes()) {
				labels.push_back(DatumPlaneMapModeLabel(mode));
			}
			return QVariant::fromValue(labels);
		}
		if (propertyName == "Attachment Offset:Offset") {
			return QVariant::fromValue(FeatureOps::DatumPlaneOffset(plane));
		}
		if (propertyName == "Attachment Offset:Rotation") {
			return QVariant::fromValue(FeatureOps::DatumPlaneRotation(plane));
		}
		if (propertyName == "Size:Automatic Size") {
			return QVariant::fromValue(FeatureOps::DatumPlaneAutomaticSize(plane));
		}
		if (propertyName == "Size:Length") {
			return QVariant::fromValue(FeatureOps::DatumPlaneLength(plane));
		}
		if (propertyName == "Size:Width") {
			return QVariant::fromValue(FeatureOps::DatumPlaneWidth(plane));
		}
		return QVariant();
	}

	void DatumPlaneTask::setParamValue(const QString& propertyName, const QVariant& value)
	{
		if (mInternal->plane == nullptr) {
			return;
		}
		FeatureRef plane = mInternal->plane;
		bool changed = false;
		if (propertyName == "Attachment:Map Mode") {
			const std::vector<DatumPlaneMapMode>& modes
				= DatumPlaneMapModes();
			const int row = value.toInt();
			if (row >= 0 && row < static_cast<int>(modes.size())) {
				FeatureOps::SetDatumPlaneMapMode(plane, modes[row]);
				// A mode that reads fewer references than the last one keeps the
				// ones it can use, so switching back and forth is not destructive.
				const int wanted = DatumPlaneRequiredReferenceCount(modes[row]);
				std::vector<std::string> references = FeatureOps::SubValues(plane);
				std::vector<std::vector<std::string>> names = FeatureOps::ReferenceNames(plane);
				if (wanted == 0) {
					references.clear();
					names.clear();
				}
				else if (static_cast<int>(references.size()) > wanted) {
					references.resize(wanted);
					if (static_cast<int>(names.size()) > wanted) {
						names.resize(wanted);
					}
				}
				FeatureOps::SetSubValues(plane, references);
				FeatureOps::SetReferenceNames(plane, names);
				refreshSupportList();
				changed = true;
			}
		}
		else if (propertyName == "Attachment Offset:Offset") {
			FeatureOps::SetDatumPlaneOffset(plane, value.value<Maths::FVector3>());
			changed = true;
		}
		else if (propertyName == "Attachment Offset:Rotation") {
			FeatureOps::SetDatumPlaneRotation(plane, value.toFloat());
			changed = true;
		}
		else if (propertyName == "Size:Automatic Size") {
			FeatureOps::SetDatumPlaneAutomaticSize(plane, value.value<bool>());
			changed = true;
		}
		else if (propertyName == "Size:Length") {
			FeatureOps::SetDatumPlaneLength(plane, value.toFloat());
			changed = true;
		}
		else if (propertyName == "Size:Width") {
			FeatureOps::SetDatumPlaneWidth(plane, value.toFloat());
			changed = true;
		}
		if (changed && hasInitUi) {
			updatePreview();
		}
	}

	void DatumPlaneTask::clickOk()
	{
		if (mInternal->plane == nullptr) {
			return;
		}
		// A datum is not the tip of the body: the body stays visible and the plane
		// is added next to it, which is why this does not go through the "final
		// shape" of the modelling panels (that one hides everything below).
		FeatureOps::ExecuteAndMakeDoneAsync(mInternal->plane);
		clearPreviewShape();
	}

	void DatumPlaneTask::clickApply()
	{
		// Apply keeps the preview alive so the same panel can be fine-tuned.
	}

	void DatumPlaneTask::clickCancel()
	{
		clearPreviewShape();
		if (mInternal->plane == nullptr) {
			return;
		}
		if (mInternal->isCreatedFeature) {
			// The feature model is owned by the backend FeatureStore; Destroy sends the
			// DestroyFeature command after detaching the scene/body rows.
			FeatureEntity::Destroy(mInternal->plane);
			mInternal->plane = nullptr;
			setFeature(nullptr);
			return;
		}
		// An existing plane goes back to what it was when the panel opened.
		FeatureRef plane = mInternal->plane;
		FeatureOps::SetDatumPlaneMapMode(plane, mInternal->backupMode);
		FeatureOps::SetSubValues(plane, mInternal->backupReferences);
		FeatureOps::SetReferenceNames(plane, mInternal->backupReferenceNames);
		FeatureOps::SetDatumPlaneOffset(plane, mInternal->backupOffset);
		FeatureOps::SetDatumPlaneRotation(plane, mInternal->backupRotation);
		FeatureOps::SetDatumPlaneAutomaticSize(plane, mInternal->backupAutomaticSize);
		FeatureOps::SetDatumPlaneLength(plane, mInternal->backupLength);
		FeatureOps::SetDatumPlaneWidth(plane, mInternal->backupWidth);
		FeatureOps::SetDatumPlaneOrigin(plane, mInternal->backupOrigin);
		FeatureOps::SetDatumPlaneNormal(plane, mInternal->backupNormal);
		FeatureOps::SetDatumPlaneXAxis(plane, mInternal->backupXAxis);
		FeatureOps::ExecuteAsync(plane);
		FeatureOps::RefreshShapeDisplay(plane);
	}

	void DatumPlaneTask::onSelectEdge(const PickReference& p_edge)
	{
		(void)p_edge;
		applyPickedReference();
	}

	void DatumPlaneTask::onSelectFace(const PickReference& p_face)
	{
		(void)p_face;
		applyPickedReference();
	}

	void DatumPlaneTask::onSelectVertex(const PickReference& p_vertex)
	{
		(void)p_vertex;
		applyPickedReference();
	}

	void DatumPlaneTask::applyPickedReference()
	{
		if (mInternal->plane == nullptr) {
			return;
		}
		FeatureRef plane = mInternal->plane;
		const int wanted
			= DatumPlaneRequiredReferenceCount(FeatureOps::DatumPlaneMapModeOf(plane));
		if (wanted == 0) {
			CORE_INFO(
				"[DatumPlane] {0}: '{1}' takes no support",
				FeatureOps::FeatureName(plane),
				DatumPlaneMapModeName(FeatureOps::DatumPlaneMapModeOf(plane)));
			return;
		}

		FeatureRef base;
		std::vector<std::string> picked;
		if (!ViewTool::getSelectedBasedFeature(base, picked) || base == nullptr
			|| picked.empty()) {
			CORE_WARN(
				"[DatumPlane] {0}: select the sub-shape to attach to first",
				FeatureOps::FeatureName(plane));
			return;
		}

		std::vector<std::string> references = FeatureOps::SubValues(plane);
		std::vector<std::vector<std::string>> names = FeatureOps::ReferenceNames(plane);
		if (wanted == 1) {
			// One reference: the pick replaces whatever was there, so the panel
			// always shows the face or the edge the plane is really on. The
			// selection is a set, so a single pick - the normal way to attach - is
			// the only case whose order means anything; with several selected the
			// first one that the scene handed over is taken.
			references.assign(1, picked.front());
			names.clear();
			names.resize(1);
		}
		else {
			// Three points: they accumulate, the way the three-point attachment is
			// picked point by point; a full list starts over.
			if (static_cast<int>(references.size()) >= wanted) {
				references.clear();
				names.clear();
			}
			for (const std::string& reference : picked) {
				if (static_cast<int>(references.size()) >= wanted) {
					break;
				}
				references.push_back(reference);
				names.resize(references.size());
			}
		}

		FeatureOps::SetBaseFeature(plane, base);
		FeatureOps::SetSubValues(plane, references);
		FeatureOps::SetReferenceNames(plane, names);
		refreshSupportList();
		updatePreview();
	}

	void DatumPlaneTask::refreshSupportList()
	{
		if (mInternal->plane == nullptr || mInternal->supportList == nullptr) {
			return;
		}
		mInternal->supportList->clear();
		const std::vector<std::string>& references = FeatureOps::SubValues(mInternal->plane);
		for (int i = 0; i < static_cast<int>(references.size()); ++i) {
			mInternal->supportList->addItem(QString("%1  %2")
				.arg(i)
				.arg(QString::fromStdString(references[i])));
		}
		if (mInternal->supportHintLabel != nullptr) {
			mInternal->supportHintLabel->setText(mInternal->supportHint());
		}
	}

	void DatumPlaneTask::updatePreview()
	{
		if (mInternal->plane == nullptr) {
			return;
		}
		previewShape();
	}
}
