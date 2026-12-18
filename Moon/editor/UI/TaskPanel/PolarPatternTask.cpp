#include "editor/UI/TaskPanel/PolarPatternTask.h"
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
#include "Widgets/SliderFloatProperty.h"
#include "Widgets/SliderIntProperty.h"
#include "Widgets/EnumProperty.h"
#include "Widgets/BoolProperty.h"
#include "editor/UI/TaskPanel/OriginalsList.h"
#include "editor/UI/PropertyPanel/Collapsiblegroupboxwidget.h"

#include <Standard_Failure.hxx>
#include <gp_Ax1.hxx>
#include <gp_Dir.hxx>
#include <gp_Pnt.hxx>

#include <algorithm>
#include <exception>

namespace MOON {
    namespace
    {
        // What the panel offers for the pattern.
        constexpr int kMaxOccurrences = 48;
        constexpr float kMaxAngle = 360.0f;
    }

    class PolarPatternTask::Internal {
    public:
        Internal(PolarPatternTask* pad, TransformMode type) :self(pad), polarType(type) {
            auto f = self->getFeature();
            if (f) {
                feature = FeatureOps::IsType(f, "PolarPatternFeature") ? f : FeatureRef{};
                return;
            }

            feature = FeatureOps::Create(
                "PolarPatternFeature", "PolarPattern", "PolarPattern", 0);
            FeatureOps::SetPolarMode(feature, static_cast<int>(polarType));
            self->setFeature(feature);
            isCreateFeature = true;

            // The whole mode patterns the shape of the last feature of the body, so
            // a selection is only needed to say which body that is; what is picked
            // inside it matters for the axis alone.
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

            // A circular pattern normally turns inside the plane of the sketch the
            // body was built from, so start on the normal axis of that sketch.
            SketcherObjManager::instance().ApplySketchAxis(
                feature, FeatureOps::PolarAxisType(feature));
            // The default original is the shape below, when the panel opened in the
            // "feature" mode with nothing picked yet.
            std::vector<FeatureRef> originals = GetOriginals(feature);
            AddBaseFeatureAsDefaultOriginal(feature, FeatureOps::PolarMode(feature), originals);
            SetOriginals(feature, originals);
        }
        ~Internal() {
        }

    private:
        /** True when the pattern takes material away rather than adding it: a
         * pocket, a groove or a fillet that cut into the shape. */
        bool isSubtractivePattern() const
        {
            if (!feature
                || FeatureOps::PolarMode(feature) != static_cast<int>(TransformMode::Feature)) {
                // The whole shape mode repeats the shape below as it is, which is
                // never a cut.
                return false;
            }
            for (FeatureRef original : GetOriginals(feature)) {
                if (original && FeatureOps::IsToolSubtractive(original)) {
                    return true;
                }
            }
            return false;
        }

        PolarPatternTask* self;
        TransformMode polarType;
        friend PolarPatternTask;
        bool isCreateFeature = false;
        FeatureRef feature;
        EnumProperty* modeProp = nullptr;
        EnumProperty* axisProp = nullptr;
        SliderIntProperty* occurrencesProp = nullptr;
        SliderFloatProperty* angleProp = nullptr;
        BoolProperty* reverseProp = nullptr;
    };
    PolarPatternTask::PolarPatternTask(QWidget* parent, TransformMode type, FeatureRef feature)
        : ParamTaskDialog(parent), ShapeHelper(feature), mInternal(new Internal(this, type))
    {
        setGenerateShapeName("PolarShape");

        mPreviewOption.isTransparent = false;
        mPreviewOption.isBlend = true;
        mPreviewOption.useDomainColor = false;
        mPreviewOption.g = 0.0f;
        mPreviewOption.b = 0.0f;

        FeatureRef pattern = mInternal->feature;
        PropertyComponent* p = addGroupParam("Polar");

        mInternal->modeProp = new EnumProperty("Polar Type", p);
        mInternal->modeProp->setInitIndex(pattern ? FeatureOps::PolarMode(pattern) : 0);
        addParam(mInternal->modeProp);

        mInternal->axisProp = new EnumProperty("Axis", p);
        mInternal->axisProp->setInitIndex(
            pattern ? FeatureOps::PolarAxisType(pattern) : FeatureOps::PolarAxisSketchNormal);
        addParam(mInternal->axisProp);

        mInternal->occurrencesProp = new SliderIntProperty("Occurrences", p);
        mInternal->occurrencesProp->setMinMax(1, kMaxOccurrences);
        addParam(mInternal->occurrencesProp);

        mInternal->angleProp = new SliderFloatProperty("Angle", p);
        mInternal->angleProp->setMinMax(1.0f, kMaxAngle);
        mInternal->angleProp->setStep(1.0f);
        addParam(mInternal->angleProp);

        mInternal->reverseProp = new BoolProperty("Reverse", p);
        addParam(mInternal->reverseProp);

        // The features the pattern works on when it runs in its "feature" mode.
        addGroupParam("Originals");

        buildUi();
        if (pattern) {
            const auto it = groupToIndex.find("Originals");
            if (it != groupToIndex.end()) {
                auto* group = m_comps[it->second].first;
                group->setCollapsed(false);
                group->addSubWidget(new OriginalsList(
                    pattern,
                    // The list is a link in a row (RepeatData): the widget reads and
                    // writes it through the feature, which keeps that row in step.
                    [pattern]() { return MOON::GetOriginals(pattern); },
                    [pattern](const std::vector<FeatureRef>& p_originals) {
                        MOON::SetOriginals(pattern, p_originals);
                    },
                    [this]() { refreshPreview(); },
                    this));
            }
        }
        refreshPreview();
    }
    void PolarPatternTask::refreshPreview()
    {
        // A pattern that takes material away - a pocket, a hole - happens inside the
        // shape below it, so its preview is drawn the way the pocket draws: blended,
        // without a depth test, so the body cannot hide it. A pattern that adds
        // material keeps the transparent preview the other modeling tools use.
        const bool subtractive = mInternal->isSubtractivePattern();
        mPreviewOption.isTransparent = !subtractive;
        mPreviewOption.isBlend = true;
        previewShape();
    }
    QVariant PolarPatternTask::getParamValue(const QString& propertyName)
    {
        if (mInternal->feature == nullptr) {
            return QVariant();
        }
        if (propertyName == "Polar:Polar Type") {
            QList<QString>list = { "Whole", "Feature" };
            return QVariant::fromValue(list);
        }
        else if (propertyName == "Polar:Axis") {
            QList<QString>list = { "Sketch X", "Sketch Y", "Sketch Normal", "Select Edge" };
            return QVariant::fromValue(list);
        }
        else if (propertyName == "Polar:Occurrences") {
            return QVariant::fromValue(FeatureOps::PolarOccurrences(mInternal->feature));
        }
        else if (propertyName == "Polar:Angle") {
            return QVariant::fromValue(FeatureOps::PolarAngle(mInternal->feature));
        }
        else if (propertyName == "Polar:Reverse") {
            return QVariant::fromValue(FeatureOps::PolarReverse(mInternal->feature));
        }
        return QVariant();
    }

    void PolarPatternTask::setParamValue(const QString& propertyName, const QVariant& value)
    {
        FeatureRef feature = mInternal->feature;
        if (feature == nullptr) {
            return;
        }

        bool updatePreView = false;
        if (propertyName == "Polar:Polar Type") {
            FeatureOps::SetPolarMode(feature, value.value<int>());
            updatePreView = true;
        }
        else if (propertyName == "Polar:Axis") {
            const int axisType = value.value<int>();
            FeatureOps::SetPolarAxisType(feature, axisType);
            if (axisType != FeatureOps::PolarAxisPickedEdge
                && !SketcherObjManager::instance().ApplySketchAxis(feature, axisType)) {
                CORE_WARN(
                    "[PolarPattern] {0}: there is no sketch below it to take the axis "
                    "from, pick an edge instead",
                    FeatureOps::FeatureName(feature));
            }
            updatePreView = true;
        }
        else if (propertyName == "Polar:Occurrences") {
            FeatureOps::SetPolarOccurrences(feature, std::max(value.toInt(), 1));
            updatePreView = true;
        }
        else if (propertyName == "Polar:Angle") {
            FeatureOps::SetPolarAngle(feature, value.toFloat());
            updatePreView = true;
        }
        else if (propertyName == "Polar:Reverse") {
            FeatureOps::SetPolarReverse(feature, value.toBool());
            updatePreView = true;
        }

        if (updatePreView && hasInitUi) {
            refreshPreview();
        }
    }
    PolarPatternTask::~PolarPatternTask()
    {
        delete mInternal;
    }
    void PolarPatternTask::clickOk()
    {
        generateFinalShape();
    }
    void PolarPatternTask::clickApply()
    {
    }
    void PolarPatternTask::clickCancel()
    {
        clearPreviewShape();
        if (mInternal->isCreateFeature && mInternal->feature) {
            // The feature model is owned by the backend FeatureStore; Destroy sends the
            // DestroyFeature command after detaching the scene/body rows.
            FeatureEntity::Destroy(mInternal->feature);
            mInternal->feature = nullptr;
        }
    }
    void PolarPatternTask::onSelectEdge(const PickReference& p_edge)
    {
        const FeatureRef feature = mInternal->feature;
        if (feature == nullptr
            || FeatureOps::PolarAxisType(feature) != FeatureOps::PolarAxisPickedEdge) {
            return;
        }
        if (!p_edge.isValid() || !p_edge.owner) {
            return;
        }
        const Geometry::GeometryResultHandle query
            = GeometryService::Get().QueryFeatureReference(
                p_edge.owner.GetGeometryHandle(), p_edge.reference,
                Geometry::SubShapeQueryKind::CurveAxis);
        m_pickQuery.WhenReady(query, [this, feature](AsyncGeometryResult p_async) {
            if (!p_async.ok) {
                CORE_ERROR(
                    "[PolarPattern] {0}: {1}",
                    FeatureOps::FeatureName(feature), p_async.error);
                return;
            }
            const Geometry::GeometryResult& result = p_async.result;
            if (!result.ok) {
                return;
            }
            const gp_Pnt base(result.point.x, result.point.y, result.point.z);
            const gp_Dir direction(
                result.direction.x, result.direction.y, result.direction.z);
            FeatureOps::SetPolarAxis(feature, gp_Ax1(base, direction));
            refreshPreview();
        });
    }
}
