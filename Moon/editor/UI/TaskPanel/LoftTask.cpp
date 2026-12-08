#include "editor/UI/TaskPanel/LoftTask.h"

#include "editor/UI/PropertyPanel/Collapsiblegroupboxwidget.h"
#include "feature/Feature.h"
#include "feature/FeatureBody.h"
#include "feature/FeatureData.h"
#include "feature/FeatureLinks.h"
#include "feature/FeatureOps.h"
#include "Sketcher/SketcherObjManager.h"
#include "core/SelectionManager.h"
#include "core/ViewTool.h"
#include "Core/Global/ServiceLocator.h"
#include "core/component/CTopoShape.h"
#include "core/log.h"
#include "editor/UI/TreeViewPanel/treeViewpanel.h"
#include "Widgets/BoolProperty.h"
#include "renderer/SceneView.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QToolButton>
#include <QVBoxLayout>

#include <string>
#include <vector>
#include <algorithm>

namespace MOON
{
	namespace
	{
		/** The parameters of a loft, read and written where they live.
		 *
		 * The feature has no class of its own any more (feature/FeatureOpsLoft.cpp): its row
		 * carries the parameters, and this is what the panel uses instead of the accessors
		 * that used to be on the class. The keys and defaults are the ones the class had. */
		struct LoftParams
		{
			static bool Ruled(Feature* p_feature)
			{
				FeatureData* data = p_feature != nullptr ? p_feature->Data() : nullptr;
				return data != nullptr && data->Flag("ruled", false);
			}
			static void SetRuled(Feature* p_feature, bool p_ruled)
			{
				if (FeatureData* data = p_feature != nullptr ? p_feature->Data() : nullptr) {
					data->SetFlag("ruled", p_ruled);
				}
			}
			static bool Closed(Feature* p_feature)
			{
				FeatureData* data = p_feature != nullptr ? p_feature->Data() : nullptr;
				return data != nullptr && data->Flag("closed", false);
			}
			static void SetClosed(Feature* p_feature, bool p_closed)
			{
				if (FeatureData* data = p_feature != nullptr ? p_feature->Data() : nullptr) {
					data->SetFlag("closed", p_closed);
				}
			}
		};

		/** True when the reference names a sub-shape ("Face_3", "Edge_5", "Vertex_7")
		 * rather than a whole feature. */
		bool isSubShapeReference(const std::string& p_reference)
		{
			return p_reference.rfind("Face_", 0) == 0
				|| p_reference.rfind("Edge_", 0) == 0
				|| p_reference.rfind("Vertex_", 0) == 0;
		}

		/** The feature an actor of the selection stands for, and the sub-shape reference
		 * it was picked as. A feature picked in the tree (a sketch, say) *is* the feature
		 * - there is no reference - while a face or an edge picked in the viewport is a
		 * leaf below one, which is what ViewTool::GetEntityBasedFeature resolves. */
		Feature* featureOfSelectedActor(Core::ECS::Actor& p_actor, std::string& p_reference)
		{
			p_reference.clear();
			// By entity (feature/FeatureOps.h): a row in the tree or a picked leaf is an entity,
			// and a feature is that entity - not the actor the row happens to be drawn through.
			if (Feature* feature = FeatureOps::FeatureOfEntity(p_actor.GetEntity())) {
				return feature;
			}
			Feature* feature = nullptr;
			if (ViewTool::GetEntityBasedFeature(p_actor.GetEntity(), feature, p_reference)) {
				return feature;
			}
			return nullptr;
		}
	}

	class LoftTask::Internal
	{
	public:
		Internal(LoftTask* p_self, int p_addSubType, Feature* p_feature)
			: self(p_self)
		{
			if (p_feature != nullptr) {
				loft = FeatureOps::IsType(*p_feature, "LoftFeature") ? p_feature : nullptr;
			}
			else {
				loft = FeatureOps::Create(
					"LoftFeature", "Loft",
					p_addSubType == 0 ? "Loft" : "LoftCut", p_addSubType);
				isCreatedFeature = true;
				// The body below is what the loft is fused into (or cut from), the way
				// the other modelling panels take it.
				FeatureBody::Active()->setBaseFeatureFor(loft);
				// The profile is a sketch: the one selected, or the sketch the user built
				// last. The sections are picked in the panel.
				Feature* selectedSketch
					= FeatureOps::AsSketch(ViewTool::getSelectedFeature());
				SetProfile(
					*loft,
					selectedSketch != nullptr
						? selectedSketch
						: SketcherObjManager::instance().GetLastSketcherFeature());
				self->setFeature(loft);
			}
			if (loft == nullptr) {
				return;
			}
			backupRuled = LoftParams::Ruled(loft);
			backupClosed = LoftParams::Closed(loft);
			backupSections = GetSections(*loft);
			backupReferences = loft->getSubValues();
			backupReferenceNames = loft->getReferenceNames();
			backupProfile = GetProfile(*loft);
		}

		~Internal()
		{
		}

		QString profileText() const
		{
			Feature* profile = GetProfile(*loft);
			if (profile == nullptr) {
				return QObject::tr("none - pick the profile sketch");
			}
			return QString::fromStdString(profile->GetName());
		}

		friend LoftTask;
		LoftTask* self = nullptr;
		Feature* loft = nullptr;
		bool isCreatedFeature = false;
		QLabel* profileLabel = nullptr;
		QLabel* sectionsLabel = nullptr;
		QListWidget* sectionsList = nullptr;

		bool backupRuled = false;
		bool backupClosed = false;
		std::vector<Feature*> backupSections;
		std::vector<std::string> backupReferences;
		std::vector<std::vector<std::string>> backupReferenceNames;
		Feature* backupProfile = nullptr;
	};

	LoftTask::LoftTask(QWidget* parent, int p_addSubType, Feature* p_feature)
		: ParamTaskDialog(parent)
		, ShapeHelper(p_feature)
		, mInternal(new Internal(this, p_addSubType, p_feature))
	{
		PropertyComponent* loft = addGroupParam("Loft");
		// The two switches a loft has, and nothing else: what it is made of is picked.
		auto* ruled = new BoolProperty("Ruled", loft);
		addParam(ruled);
		auto* closed = new BoolProperty("Closed", loft);
		addParam(closed);

		buildUi();

		if (mInternal->loft == nullptr) {
			return;
		}
		// An edited loft starts on the values it holds; a new one on the defaults.
		ruled->updateWidgetValue(LoftParams::Ruled(mInternal->loft));
		closed->updateWidgetValue(LoftParams::Closed(mInternal->loft));

		// The profile and the sections, listed with the buttons that take them from the
		// selection - the shape the pipe's panel has for its profile and its path.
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

		auto* sectionRow = new QHBoxLayout();
		sectionRow->setContentsMargins(0, 0, 0, 0);
		auto* addButton = new QToolButton(references);
		addButton->setText(tr("Add Sections from Selection"));
		auto* removeButton = new QToolButton(references);
		removeButton->setText(tr("Remove"));
		sectionRow->addWidget(addButton);
		sectionRow->addWidget(removeButton);
		sectionRow->addStretch();
		referencesLayout->addLayout(sectionRow);

		mInternal->sectionsLabel = new QLabel(references);
		mInternal->sectionsLabel->setStyleSheet("color: #c8ccd0;");
		referencesLayout->addWidget(mInternal->sectionsLabel);
		mInternal->sectionsList = new QListWidget(references);
		mInternal->sectionsList->setMinimumHeight(50);
		mInternal->sectionsList->setStyleSheet(
			"QListWidget { background: transparent; border: none; outline: 0; }"
			"QListWidget::item { height: 20px; padding-left: 2px; }"
		);
		referencesLayout->addWidget(mInternal->sectionsList);
		auto* hint = new QLabel(references);
		hint->setWordWrap(true);
		hint->setStyleSheet("color: #a8a8a8;");
		hint->setText(tr(
			"The profile is the first section; add the ones the loft runs through - "
			"select the sketches in the tree (or a face of the body) and press the "
			"button. Every section needs the same amount of wires as the profile."));
		referencesLayout->addWidget(hint);

		const auto groupIndex = groupToIndex.find("Loft");
		if (groupIndex != groupToIndex.end()) {
			m_comps[groupIndex->second].first->addSubWidget(references);
		}

		connect(profileButton, &QToolButton::clicked, this, [this]() {
			applyPickedProfile();
		});
		connect(addButton, &QToolButton::clicked, this, [this]() {
			addPickedSections();
		});
		connect(removeButton, &QToolButton::clicked, this, [this]() {
			removeCurrentSection();
		});

		if (mInternal->isCreatedFeature && !ViewTool::GetLatestSelectedEntity().isNull()) {
			// A selection made before the panel was opened is the first section, so
			// opening Additive Loft right after picking the sketches needs no second
			// click.
			addPickedSections();
		}
		refreshReferenceRows();
		updatePreview();
	}

	LoftTask::~LoftTask()
	{
		delete mInternal;
	}

	QVariant LoftTask::getParamValue(const QString& propertyName)
	{
		if (mInternal->loft == nullptr) {
			return QVariant();
		}
		if (propertyName == "Loft:Ruled") {
			return QVariant::fromValue(LoftParams::Ruled(mInternal->loft));
		}
		if (propertyName == "Loft:Closed") {
			return QVariant::fromValue(LoftParams::Closed(mInternal->loft));
		}
		return QVariant();
	}

	void LoftTask::setParamValue(const QString& propertyName, const QVariant& value)
	{
		if (mInternal->loft == nullptr) {
			return;
		}
		bool changed = false;
		if (propertyName == "Loft:Ruled") {
			LoftParams::SetRuled(mInternal->loft, value.toBool());
			changed = true;
		}
		else if (propertyName == "Loft:Closed") {
			LoftParams::SetClosed(mInternal->loft, value.toBool());
			changed = true;
		}
		if (changed && hasInitUi) {
			updatePreview();
		}
	}

	void LoftTask::clickOk()
	{
		generateFinalShape();
	}

	void LoftTask::clickApply()
	{
		// Apply keeps the preview alive so the same task can be fine-tuned.
	}

	void LoftTask::clickCancel()
	{
		clearPreviewShape();
		if (mInternal->loft == nullptr) {
			return;
		}
		if (mInternal->isCreatedFeature) {
			mInternal->loft->RemoveFromScene();
			delete mInternal->loft;
			mInternal->loft = nullptr;
			setFeature(nullptr);
			return;
		}
		// An existing loft goes back to what it was when the panel opened.
		Feature& loft = *mInternal->loft;
		LoftParams::SetRuled(&loft, mInternal->backupRuled);
		LoftParams::SetClosed(&loft, mInternal->backupClosed);
		SetSections(loft, mInternal->backupSections);
		loft.setSubValues(mInternal->backupReferences);
		loft.setReferenceNames(mInternal->backupReferenceNames);
		SetProfile(loft, mInternal->backupProfile);
		FeatureOps::Execute(loft);
		FeatureOps::RefreshShapeDisplay(loft);
	}

	void LoftTask::onSelectFace(const std::vector<Part::TopoShape>& face)
	{
		// A face of the body can be a section of a loft - taken as the reference it was
		// picked as, so it is read again on every recompute.
		addPickedSections();
	}

	void LoftTask::onSelectEdge(const std::vector<Part::TopoShape>& edge)
	{
		CORE_INFO(
			"[Loft] {0}: a loft runs through sections - select a sketch, or a face of "
			"the body",
			mInternal->loft != nullptr ? mInternal->loft->GetName() : "Loft");
	}

	void LoftTask::applyPickedProfile()
	{
		if (mInternal->loft == nullptr) {
			return;
		}
		Feature* sketch
			= FeatureOps::AsSketch(ViewTool::getSelectedFeature());
		if (sketch == nullptr) {
			CORE_WARN(
				"[Loft] {0}: select the profile sketch in the tree first",
				mInternal->loft->GetName());
			return;
		}
		if (sketch == GetProfile(*mInternal->loft)) {
			return;
		}
		// The profile and the sections share the reference block: the first entry is the
		// profile's - a sketch is used whole, so it stays empty - and the ones after it
		// belong to the sections, in order.
		std::vector<std::string> references = mInternal->loft->getSubValues();
		references.insert(references.begin(), std::string());
		const std::size_t wanted = GetSections(*mInternal->loft).size() + 1;
		if (references.size() > wanted) {
			references.resize(wanted);
		}
		SetProfile(*mInternal->loft, sketch);
		mInternal->loft->setSubValues(references);
		mInternal->loft->setReferenceNames(
			std::vector<std::vector<std::string>>(references.size()));
		refreshReferenceRows();
		updatePreview();
	}

	void LoftTask::addPickedSections()
	{
		if (mInternal->loft == nullptr) {
			return;
		}
		Feature& loft = *mInternal->loft;
		Core::SceneSystem::Scene* scene = GetSceneView.GetScene();
		if (scene == nullptr) {
			return;
		}
		int added = 0;
		for (const SelectID& id : SelectionManager::instance().getSelect()) {
			Core::ECS::Actor* actor = scene->GetActor(id.entity);
			if (actor == nullptr) {
				continue;
			}
			std::string reference;
			Feature* feature = featureOfSelectedActor(*actor, reference);
			if (feature == nullptr || feature == &loft) {
				continue;
			}
			// A pick of a whole object is a section taken whole (a sketch); a pick of a
			// face keeps the reference it was picked as, so the section survives a
			// recompute of the shape below.
			const std::string sectionReference
				= isSubShapeReference(reference) ? reference : std::string();
			if (feature == GetProfile(loft) && sectionReference.empty()) {
				continue;  // the profile is already the first section
			}
			std::vector<Feature*> sections = GetSections(loft);
			sections.push_back(feature);
			std::vector<std::string> references = loft.getSubValues();
			while (references.size() < sections.size()) {
				references.push_back(std::string());
			}
			references[sections.size() - 1] = sectionReference;
			SetSections(loft, sections);
			loft.setSubValues(references);
			loft.setReferenceNames(
				std::vector<std::vector<std::string>>(references.size()));
			++added;
		}
		if (added == 0) {
			CORE_WARN(
				"[Loft] {0}: select the sections first - a sketch, or a face of the body",
				loft.GetName());
			return;
		}
		refreshReferenceRows();
		updatePreview();
	}

	void LoftTask::removeCurrentSection()
	{
		if (mInternal->loft == nullptr || mInternal->sectionsList == nullptr) {
			return;
		}
		Feature& loft = *mInternal->loft;
		const int row = mInternal->sectionsList->currentRow();
		if (row < 0 || row >= static_cast<int>(GetSections(loft).size())) {
			return;
		}
		std::vector<Feature*> sections = GetSections(loft);
		sections.erase(sections.begin() + row);
		SetSections(loft, sections);
		std::vector<std::string> references = loft.getSubValues();
		if (row < static_cast<int>(references.size())) {
			references.erase(references.begin() + row);
		}
		loft.setSubValues(references);
		loft.setReferenceNames(std::vector<std::vector<std::string>>(references.size()));
		refreshReferenceRows();
		updatePreview();
	}

	void LoftTask::refreshReferenceRows()
	{
		if (mInternal->loft == nullptr) {
			return;
		}
		const Feature& loft = *mInternal->loft;
		if (mInternal->profileLabel != nullptr) {
			mInternal->profileLabel->setText(
				tr("Profile: %1").arg(mInternal->profileText()));
		}
		if (mInternal->sectionsLabel != nullptr) {
			mInternal->sectionsLabel->setText(
				tr("Sections: %1").arg(static_cast<int>(GetSections(*mInternal->loft).size())));
		}
		if (mInternal->sectionsList != nullptr) {
			mInternal->sectionsList->clear();
			const std::vector<Feature*> sections = GetSections(*mInternal->loft);
			const std::vector<std::string>& references = loft.getSubValues();
			for (int i = 0; i < static_cast<int>(sections.size()); ++i) {
				const QString name = sections[i] != nullptr
					? QString::fromStdString(sections[i]->GetName())
					: tr("(gone)");
				const bool hasReference = i < static_cast<int>(references.size())
					&& !references[i].empty();
				mInternal->sectionsList->addItem(
					hasReference
						? tr("%1  %2").arg(name, QString::fromStdString(references[i]))
						: name);
			}
		}
	}

	void LoftTask::updatePreview()
	{
		if (mInternal->loft == nullptr) {
			return;
		}
		if (GetSections(*mInternal->loft).empty()) {
			// Nothing to loft through yet: the panel opens like this, and a preview that
			// says "a loft needs at least two sections" on the way in reads as a failure
			// rather than as the state the user still has to fill in.
			clearPreviewShape();
			return;
		}
		previewShape();
	}
}
