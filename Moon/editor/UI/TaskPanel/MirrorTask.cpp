#include "editor/UI/TaskPanel/MirrorTask.h"
#include "core/FeatureEntity.h"
#include "core/geometry/GeometryService.h"
#include "Sketcher/SketcherObjManager.h"
#include "Sketcher/SketcherObj.h"
#include "feature/Feature.h"
#include "feature/FeatureBody.h"
#include "feature/FeatureLinks.h"
#include "feature/FeatureOps.h"
#include "TopoShape.h"
#include "core/ViewTool.h"
#include "core/log.h"
#include "Widgets/EnumProperty.h"
#include "editor/UI/TaskPanel/OriginalsList.h"
#include "editor/UI/PropertyPanel/Collapsiblegroupboxwidget.h"

#include <exception>

namespace MOON {
    class MirrorTask::Internal {
    public:
        Internal(MirrorTask* pad, TransformMode type) :self(pad), mirrorType(type) {
            auto f = self->getFeature();
            if (f) {
                feature = FeatureOps::IsType(f, "MirrorFeature") ? f : FeatureRef{};
                return;
            }

            feature = FeatureOps::Create("MirrorFeature", "Mirror", "Mirror", 0);
            FeatureOps::SetMirrorMode(feature, static_cast<int>(mirrorType));
            self->setFeature(feature);
            isCreateFeature = true;

            // The whole mode mirrors the shape of the last feature of the body, so a
            // selection is only needed to say which body that is; what is picked
            // inside it matters for the mirror plane alone.
            FeatureRef baseFeature;
            std::vector<std::string>subValues;
            ViewTool::getSelectedBasedFeature(baseFeature, subValues);
            if (baseFeature) {
                FeatureOps::SetBaseFeature(feature, baseFeature);
                FeatureOps::SetSubValues(feature, subValues);
            }
            else {
                FeatureBody::Active()->setBaseFeatureFor(feature);
            }

            // Mirroring across the plane of the sketch the body was built from is
            // the common case - it reflects the body to the other side of it.
            SketcherObjManager::instance().ApplySketchPlane(
                feature, FeatureOps::MirrorPlaneType(feature));
            // The default original is the shape below, when the panel opened in the
            // "feature" mode with nothing picked yet.
            std::vector<FeatureRef> originals = GetOriginals(feature);
            AddBaseFeatureAsDefaultOriginal(feature, FeatureOps::MirrorMode(feature), originals);
            SetOriginals(feature, originals);
        }
        ~Internal() {
        }

    private:
        /** True when the mirror takes material away rather than adding it: a pocket
         * or a fillet that cut into the shape. */
        bool isSubtractivePattern() const
        {
            if (!feature
                || FeatureOps::MirrorMode(feature) != static_cast<int>(TransformMode::Feature)) {
                return false;
            }
            for (FeatureRef original : GetOriginals(feature)) {
                if (original && FeatureOps::IsToolSubtractive(original)) {
                    return true;
                }
            }
            return false;
        }

        MirrorTask* self;
        TransformMode mirrorType;
        friend MirrorTask;
        bool isCreateFeature = false;
        FeatureRef feature;
        EnumProperty* modeProp = nullptr;
        EnumProperty* planeProp = nullptr;
    };
    MirrorTask::MirrorTask(QWidget* parent, TransformMode type, FeatureRef feature)
        : ParamTaskDialog(parent), ShapeHelper(feature), mInternal(new Internal(this, type))
    {
        setGenerateShapeName("MirrorShape");

        mPreviewOption.isTransparent = false;
        mPreviewOption.isBlend = true;
        mPreviewOption.useDomainColor = false;
        mPreviewOption.g = 0.0f;
        mPreviewOption.b = 0.0f;

        FeatureRef mirror = mInternal->feature;
        PropertyComponent* p = addGroupParam("Mirror");

        mInternal->modeProp = new EnumProperty("Mirror Type", p);
        mInternal->modeProp->setInitIndex(mirror ? FeatureOps::MirrorMode(mirror) : 0);
        addParam(mInternal->modeProp);

        mInternal->planeProp = new EnumProperty("Mirror Plane", p);
        mInternal->planeProp->setInitIndex(
            mirror ? FeatureOps::MirrorPlaneType(mirror)
                : FeatureOps::MirrorPlaneSketchNormal);
        addParam(mInternal->planeProp);

        // The features the mirror works on when it runs in its "feature" mode.
        addGroupParam("Originals");

        buildUi();
        if (mirror) {
            const auto it = groupToIndex.find("Originals");
            if (it != groupToIndex.end()) {
                auto* group = m_comps[it->second].first;
                group->setCollapsed(false);
                group->addSubWidget(new OriginalsList(
                    mirror,
                    // The list is a link in a row (RepeatData): the widget reads and
                    // writes it through the feature, which keeps that row in step.
                    [mirror]() { return MOON::GetOriginals(mirror); },
                    [mirror](const std::vector<FeatureRef>& p_originals) {
                        MOON::SetOriginals(mirror, p_originals);
                    },
                    [this]() { refreshPreview(); },
                    this));
            }
        }
        refreshPreview();
    }
    void MirrorTask::refreshPreview()
    {
        // What is mirrored can sit inside the body (a hole, a cut), so a subtractive
        // mirror is previewed the way the pocket previews itself - blended, without a
        // depth test - and cannot be hidden by the body. An additive mirror keeps the
        // transparent preview.
        const bool subtractive = mInternal->isSubtractivePattern();
        mPreviewOption.isTransparent = !subtractive;
        mPreviewOption.isBlend = true;
        previewShape();
    }
    QVariant MirrorTask::getParamValue(const QString& propertyName)
    {
        if (mInternal->feature == nullptr) {
            return QVariant();
        }
        if (propertyName == "Mirror:Mirror Type") {
            QList<QString>list = { "Whole", "Feature" };
            return QVariant::fromValue(list);
        }
        else if (propertyName == "Mirror:Mirror Plane") {
            QList<QString>list = {
                "Sketch Normal", "Sketch X", "Sketch Y", "Select Face" };
            return QVariant::fromValue(list);
        }
        return QVariant();
    }

    void MirrorTask::setParamValue(const QString& propertyName, const QVariant& value)
    {
        FeatureRef feature = mInternal->feature;
        if (feature == nullptr) {
            return;
        }

        bool updatePreView = false;
        if (propertyName == "Mirror:Mirror Type") {
            FeatureOps::SetMirrorMode(feature, value.value<int>());
            updatePreView = true;
        }
        else if (propertyName == "Mirror:Mirror Plane") {
            const int planeType = value.value<int>();
            FeatureOps::SetMirrorPlaneType(feature, planeType);
            if (planeType != FeatureOps::MirrorPlanePickedFace
                && !SketcherObjManager::instance().ApplySketchPlane(feature, planeType)) {
                CORE_WARN(
                    "[Mirror] {0}: there is no sketch below it to take the plane from, "
                    "pick a face instead",
                    FeatureOps::FeatureName(feature));
            }
            updatePreView = true;
        }

        if (updatePreView && hasInitUi) {
            refreshPreview();
        }
    }
    MirrorTask::~MirrorTask()
    {
        m_pickQuery.Cancel();
        delete mInternal;
    }
    void MirrorTask::clickOk()
    {
        generateFinalShape();
    }
    void MirrorTask::clickApply()
    {
    }
    void MirrorTask::clickCancel()
    {
        clearPreviewShape();
        if (mInternal->isCreateFeature && mInternal->feature) {
            // The feature model is owned by the backend FeatureStore; Destroy sends the
            // DestroyFeature command after detaching the scene/body rows.
            FeatureEntity::Destroy(mInternal->feature);
            mInternal->feature = nullptr;
        }
    }
    void MirrorTask::onSelectFace(const PickReference& p_face)
    {
        const FeatureRef feature = mInternal->feature;
        if (feature == nullptr
            || FeatureOps::MirrorPlaneType(feature) != FeatureOps::MirrorPlanePickedFace) {
            return;
        }
        if (!p_face.isValid() || !p_face.owner) {
            return;
        }
        const Geometry::GeometryResultHandle query
            = GeometryService::Get().MirrorApplyPlaneFromReference(
                feature.GetGeometryHandle(),
                p_face.owner.GetGeometryHandle(),
                p_face.reference);
        m_pickQuery.WhenReady(query, [this, feature](AsyncGeometryResult p_async) {
            if (!p_async.ok) {
                CORE_ERROR(
                    "[Mirror] {0}: {1}",
                    FeatureOps::FeatureName(feature), p_async.error);
                return;
            }
            if (!p_async.result.ok) {
                return;
            }
            refreshPreview();
        });
    }
}
